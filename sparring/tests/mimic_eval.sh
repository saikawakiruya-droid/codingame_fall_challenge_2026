#!/bin/sh
# まね bot の評価をまとめて回す(WSL / Linux の g++ で使う)。
#
#   sh sparring/tests/mimic_eval.sh build                       シミュレーター・まね bot・一致率の道具・v1〜v3 をビルド
#   sh sparring/tests/mimic_eval.sh trace DIR [SEAT] [MAXTURN]  シミュレーターのログのフォルダ DIR から、まね bot(SEAT 側。既定 B)の
#                                                              ターンごとの平均(ユニット数・取得・SPAWN など)と、ターン 6〜15 の取得の中身
#   sh sparring/tests/mimic_eval.sh real [MAXTURN]              本物の Silver 上位と v3 のテストゲーム 55 本の、同じ平均
#   sh sparring/tests/mimic_eval.sh compare STYLE [ARGS...]      一致率: Silver 上位と v3 のテストゲーム 55 本(ターン 1-5 / 6-15 / 16-)。
#                                                              ARGS はまね bot に渡す(--set wPred0=30 など)
#   sh sparring/tests/mimic_eval.sh compare_bronze STYLE         一致率: Bronze 上位との v1・v2 戦(前の版と同じ物差し、ATTACK なし)
#   sh sparring/tests/mimic_eval.sh compare_battle STYLE         一致率: v2 のランキング戦(Silver のいろいろな順位帯)
#   sh sparring/tests/mimic_eval.sh real_gold [MAXTURN]          v4 の Gold のランキング戦(agent_id 6849502)の、real と同じ平均
#   sh sparring/tests/mimic_eval.sh compare_gold STYLE [ARGS...] 一致率: v4 の Gold のランキング戦(ターン 1-5 / 6-15 / 16-)
#                                                              環境変数 GOLD_RESULT=win で「相手が v4 に勝った試合」だけ(loss は負けた試合)
#
# 環境変数 MIMIC で、まね bot の実行ファイル名を変えられる(既定 mimic。前の版と比べる時は mimic_prev など)。
# STYLE は mimic.cpp の --style(mimic_spawner など)。
# 対戦(勝率)はこのスクリプトでなく tests/evaluate.py で回す(sim の --threads 2 以上は Linux で試合が止まることがあるため、
# seed を分けて並列にする tests/simlib.py を使う)。例:
#   python tests/evaluate.py v3 --versions none --add mimic_silver --add mimic_silver_noattack --add mimic_silver_banker --save-logs
#   (v3 から見た表なので、まね bot の勝率は「v3 の負け」。--save-logs のログは logs/eval/<実行名>/<相手>/ で、まね bot は B 側)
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
GOLD_AGENT=6849502       # v4 の Gold での agent_id(ランキング戦のログ battle_v4_*)
GOLD_FILTER="--prefix battle_v4_ --agent $GOLD_AGENT --league 3${GOLD_RESULT:+ --result $GOLD_RESULT}"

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
trace)
    DIR=$2; SEAT=${3:-B}; MAXT=${4:-30}
    "$B/mimic_compare" --trace-avg --top-name "$SEAT" --max-turn "$MAXT" "$DIR"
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
real_gold)
    MAXT=${2:-30}
    "$B/mimic_compare" --trace-avg $GOLD_FILTER --max-turn "$MAXT" "$LOGS"
    ;;
compare_gold)
    STYLE=$2; shift 2
    "$B/mimic_compare" --bot "$B/$MIMIC --style $STYLE $*" $GOLD_FILTER --split 5,15 "$LOGS"
    ;;
*)
    sed -n 2,24p "$0"
    exit 2
    ;;
esac
