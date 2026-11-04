#!/bin/sh
# まね bot の評価をまとめて回す(WSL / Linux の g++ で使う)。
#
#   sh sparring/tests/mimic_eval.sh build                       シミュレーター・まね bot・一致率の道具・v1〜v3 をビルド
#   sh sparring/tests/mimic_eval.sh vs STYLE OPP [N] [LEAGUE]   まね bot と OPP(v1 / v2 / v3)を seed 1〜N(既定 100)、
#                                                              座席入れ替えで 2N 試合(既定リーグ 2)。ログはメインの作業フォルダの logs/mimic_eval/
#   sh sparring/tests/mimic_eval.sh quick STYLE OPP N [ARGS...] ログを残さない短い対戦(調整用。ARGS は --set wPred=60 など)
#   sh sparring/tests/mimic_eval.sh trace STYLE OPP [MAXTURN]   上の vs のログから、ターンごとの平均(ユニット数・取得・SPAWN など)
#   sh sparring/tests/mimic_eval.sh real [MAXTURN]              本物の Silver 上位と v3 のテストゲーム(40 本)の、同じ平均
#   sh sparring/tests/mimic_eval.sh compare STYLE [ARGS...]      一致率: Silver 上位と v3 のテストゲーム 55 本(ターン 1-5 / 6-15 / 16-)。
#                                                              ARGS はまね bot に渡す(--set wPred0=30 など)
#   sh sparring/tests/mimic_eval.sh compare_bronze STYLE         一致率: Bronze 上位との v1・v2 戦(前の版と同じ物差し、ATTACK なし)
#   sh sparring/tests/mimic_eval.sh compare_battle STYLE         一致率: v2 のランキング戦(Silver のいろいろな順位帯)
#
# 環境変数 MIMIC で、まね bot の実行ファイル名を変えられる(既定 mimic。前の版と比べる時は mimic_prev など)。
# STYLE は mimic.cpp の --style(mimic_spawner など)。OPP は v1 / v2 / v3、または build/ の実行ファイル名。
# ログ(logs/)は git に入れないので、worktree の外(メインの作業フォルダ)に置く。
set -e
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
# メインの作業フォルダ。worktree では .git がファイルで、中の gitdir(Windows のパスのこともある)から求める
if [ -d "$ROOT/.git" ]; then
    MAIN="$ROOT"
else
    GITDIR=$(sed -n 's/^gitdir: //p' "$ROOT/.git")
    case "$GITDIR" in
    [A-Za-z]:*) command -v wslpath >/dev/null && GITDIR=$(wslpath -u "$GITDIR") ;;
    esac
    MAIN=${GITDIR%%/.git/*}
fi
LOGS=${MIMIC_LOGS:-"$MAIN/logs"}  # MIMIC_LOGS で変えられる
B=simulator/build  # 相対パス(sim はコマンドを空白で区切るので、空白を含む絶対パスは使えない)
MIMIC=${MIMIC:-mimic}
SILVER_SINCE=915901612   # v3 の Silver テストゲーム 55 本の範囲(E-22 の調査)
SILVER_UNTIL=916364609

mimic_cmd() {
    if [ "$LEAGUE" = "1" ]; then echo "$B/mimic --style $1 --no-attack"; else echo "$B/mimic --style $1"; fi
}

case "$1" in
build)
    mkdir -p "$B"
    sh simulator/build.sh
    g++ -O2 -std=c++17 -o "$B/mimic" sparring/mimic.cpp
    g++ -O2 -std=c++17 -pthread -o "$B/mimic_compare" sparring/tests/mimic_compare.cpp
    g++ -O2 -std=c++17 -o "$B/v3" versions/v3/bot.cpp
    g++ -O2 -std=c++17 -o "$B/v2" versions/v2/bot.cpp
    g++ -O2 -std=c++17 -o "$B/v1" versions/v1/bot.cpp
    echo "built into $B"
    ;;
vs)
    STYLE=$2; OPP=$3; N=${4:-100}; LEAGUE=${5:-2}
    OUT="$LOGS/mimic_eval/${STYLE}_vs_${OPP}_L${LEAGUE}"
    rm -rf "$OUT"; mkdir -p "$OUT"
    OPPCMD="$B/$OPP"
    # v1 / v2 はリーグ 2 でも ATTACK を出さない。v3 はリーグ 1 では ATTACK を止める指定がないため、リーグ 2 を使う
    "$B/sim" match --a "$(mimic_cmd "$STYLE")" --b "$OPPCMD" -n "$N" --seed 1 --league "$LEAGUE" \
        --log-dir "$OUT" --csv "$OUT/result.csv" | tee "$OUT/summary.txt"
    ;;
quick)
    # ログを残さない短い対戦(調整用): quick STYLE OPP N [まね bot への追加の引数 ...]。リーグ 2
    STYLE=$2; OPP=$3; N=$4; shift 4
    "$B/sim" match --a "$B/mimic --style $STYLE $*" --b "$B/$OPP" -n "$N" --seed 1 --league 2 2>/dev/null | sed -n 3,7p
    ;;
trace)
    STYLE=$2; OPP=$3; MAXT=${4:-30}; LEAGUE=${5:-2}
    "$B/mimic_compare" --trace-avg --top-name A --max-turn "$MAXT" "$LOGS/mimic_eval/${STYLE}_vs_${OPP}_L${LEAGUE}"
    ;;
real)
    MAXT=${2:-30}
    "$B/mimic_compare" --trace-avg --prefix test_ --since $SILVER_SINCE --until $SILVER_UNTIL --max-turn "$MAXT" "$LOGS"
    ;;
compare)
    STYLE=$2; shift 2
    "$B/mimic_compare" --bot "$B/$MIMIC --style $STYLE $*" --prefix test_ --since $SILVER_SINCE --until $SILVER_UNTIL \
        --split 5,15 "$LOGS"
    ;;
compare_bronze)
    STYLE=$2; shift 2
    # 前の版の表と同じ 49 本(Bronze 上位との v1・v2 戦)。リーグ 1 なので ATTACK は出さない
    "$B/mimic_compare" --bot "$B/$MIMIC --style $STYLE --no-attack $*" --prefix test_ --until 915827066 "$LOGS"
    ;;
compare_battle)
    STYLE=$2; shift 2
    "$B/mimic_compare" --bot "$B/$MIMIC --style $STYLE $*" --prefix battle_v2_ --split 5,15 "$LOGS"
    ;;
*)
    sed -n 2,16p "$0"
    exit 2
    ;;
esac
