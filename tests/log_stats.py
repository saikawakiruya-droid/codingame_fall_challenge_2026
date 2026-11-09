"""ログの分析: ゲームのログをシミュレーターのエンジンで再生し(tests/log_replay.cpp)、各ターンの盤面から
1人のプレイヤーの動きの数字を出す。E-21 の調査(reports/2026-11-03_E21_top_bots_study.md)で使った指標。

使い方(どのフォルダからでもよい。log_replay は WSL でビルドして WSL の中で動かす):
    python tests/log_stats.py                                 # 既定: メインの作業フォルダの logs/ 全部、相手(自分でない側)を名前ごと
    python tests/log_stats.py <ログ or フォルダ> ... [--player top|me|0|1|<名前の一部>] [--group]
    python tests/log_stats.py logs/eval/<実行名>/mimic_spawner --player A        # sim match のログ(A / B)
    python tests/log_stats.py --glob "test_*_v2.log" --player me                 # logs/ の中をファイル名で絞る
    python tests/log_stats.py <ログ> --player me --shadow current                # 同じ盤面で bot の応答時間も測る
    python tests/log_stats.py ... --csv out.csv                                  # 1ターン1行の数字を保存

--player:
    top(既定)   CodinGame のログで「(me」が付いていない側(相手)。シミュレーターのログでは player 1
    me           自分の側
    0 / 1        座席の番号
    名前の一部   agents 行の名前(sim match のログでは A / B、sim play ではコマンド)に含まれる文字列
--agent N: CodinGame のログのうち、自分の agent_id が N のものだけ(提出したリーグごとに agent_id が変わる。Gold の v4 は 6849502)
--result win|loss: 選んだプレイヤーの勝ち / 負けの試合だけ(負けた試合の特徴を見る時)
--group: 選んだプレイヤーの名前ごとにまとめる(既定は --player top / me の時 on)

出す数字(1試合平均。「Tn」はターン n):
    勝率               選んだ側の勝ち(最終スコア)
    取得 T3/T5/T8/T10   ターン n までに取った三角形の累計(summary の captured。取り直しを含む)
    SPAWN T10 / 全体   ターン10までと試合全体の SPAWN コマンドの数
    MOVE T1/T4/T8/T12  そのターンの MOVE コマンドの数(そのターンまで続いた試合の平均)
    1体 MOVE           1回の MOVE で動かす数が 1 の割合
    ユニット T6/T12、三角形 T12   ターン開始時のユニット数、持っている三角形の数
    取得時の角 3 / 2 / 0-1        新しく持った三角形の、次のターン開始時に自分のユニットがいる角の数の割合
    家/ユニット        ユニットのいる家の数 ÷ ユニット数(ターン5以降。1 に近いほど 1体ずつ散らしている)
    失った / 倒した    囲まれて消えた自分のユニット / 囲んで消した相手のユニット(summary の surrounded)
    ATTACK(回/倒した体数)、ADD_PATH、REMOVE_PATH   各コマンドの数(1試合平均)。ATTACK は倒した相手のユニット数も
    エラー             summary の「$N: ...」行の数(Command not available などの却下、時間切れ、終了の理由を含む)
    表の後に「コマンドを1回以上使った試合」の数と、勝ち・負け別の終わり方(負けた側の理由)・終わったターンの分布を出す
    応答 ms            --shadow の bot の 1ターンの応答時間(平均 / 最大)
"""

import argparse
import csv
import fnmatch
import io
import os
import re
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402

CAP = (3, 5, 8, 10)
MOVE_T = (1, 4, 8, 12)


def run_replay(paths, league=0, shadow=None, shadow_player=None, boards=False):
    exe = simlib.build_tool("log_replay", os.path.join(simlib.TESTS, "log_replay.cpp"))
    args = [exe]
    if boards:
        args += ["--boards"]
    if league:
        args += ["--league", str(league)]
    if shadow:
        args += ["--shadow", shadow]
        if shadow_player is not None:
            args += ["--shadow-player", str(shadow_player)]
    args += [simlib.to_wsl(p) for p in paths]
    r = simlib.wsl_run(args)
    for line in (r.stderr or "").splitlines():
        if not line.startswith("log_replay:"):
            print("  " + line.replace(simlib.to_wsl(simlib.main_folder()), "<main>"), file=sys.stderr)
    if r.returncode != 0:
        sys.exit("log_replay が失敗した")
    return list(csv.DictReader(io.StringIO(r.stdout)))


def select(rows, want):
    """(file, player) の組のうち、want に合うもの。"""
    by_file = defaultdict(dict)
    for r in rows:
        by_file[r["file"]][int(r["player"])] = r
    keep = set()
    for f, ps in by_file.items():
        if want in ("0", "1"):
            p = int(want)
        elif want in ("top", "me"):
            me = [p for p, r in ps.items() if r["me"] == "1"]
            if want == "me":
                p = me[0] if me else None
            else:
                p = (1 - me[0]) if me else 1
        else:
            cand = [p for p, r in ps.items() if want in r["name"]]
            p = cand[0] if cand else None
        if p is not None:
            keep.add((f, p))
    return keep


def display_name(r):
    return "自分" if r["me"] == "1" else r["name"]


def game_stats(turns):
    """1試合・1プレイヤーの、ターン順の行から数字を出す。"""
    g = {"win": turns[0]["result"] == "win", "turns": int(turns[0]["end_turn"])}
    cum = 0
    caps = {}
    sp10 = sp = 0
    moves_at, units_at, owned_at = {}, {}, {}
    mv = mv1 = 0
    c3 = c2 = c01 = 0
    houses = units = 0
    lost = killed = attacks = adds = removes = errors = atk_units = 0
    ms = []
    for r in turns:
        t = int(r["turn"])
        cum += int(r["captured"])
        for m in CAP:
            if t <= m:
                caps[m] = cum
        s = int(r["spawns"])
        sp += s
        if t <= 10:
            sp10 += s
        if t in MOVE_T:
            moves_at[t] = int(r["moves"])
        if t in (6, 12):
            units_at[t] = int(r["units"])
        if t == 12:
            owned_at[t] = int(r["owned"])
        mv += int(r["moves"])
        mv1 += int(r["move1"])
        c3 += int(r["new_corner3"])
        c2 += int(r["new_corner2"])
        c01 += int(r["new_corner01"])
        if t >= 5:
            houses += int(r["houses"])
            units += int(r["units"])
        lost += int(r["lost"])
        killed += int(r["killed"])
        attacks += int(r["attacks"])
        atk_units += int(r["attacked_units"])
        adds += int(r["add_paths"])
        removes += int(r["remove_paths"])
        errors += int(r["errors"])
        if r.get("shadow_ms"):
            ms.append(float(r["shadow_ms"]))
    for m in CAP:
        caps.setdefault(m, cum)
    g.update(caps=caps, sp10=sp10, sp=sp, moves_at=moves_at, units_at=units_at, owned_at=owned_at, mv=mv, mv1=mv1,
             corners=(c3, c2, c01), houses=houses, units=units, lost=lost, killed=killed, attacks=attacks, adds=adds, removes=removes, atk_units=atk_units,
             errors=errors, ms=ms)
    return g


def avg_at(gs, key, t):
    xs = [g[key][t] for g in gs if t in g[key]]
    return f"{sum(xs) / len(xs):.1f}" if xs else "-"


def table(groups):
    head = ("| group | 試合 | 勝率 | 取得 T3/T5/T8/T10 | SPAWN T10 / 全体 | MOVE T1/T4/T8/T12 | 1体 MOVE | "
            "ユニット T6/T12 | 三角形 T12 | 取得時の角 3/2/0-1 | 家/ユニット | 失った / 倒した | ATTACK(回/倒した体数) | ADD_PATH | REMOVE_PATH | エラー | ターン | 応答 ms |")
    out = [head, "|" + "---|" * (head.count("|") - 1)]
    for name, gs in sorted(groups.items()):
        n = len(gs)
        caps = "/".join(f"{sum(g['caps'][m] for g in gs) / n:.1f}" for m in CAP)
        mv = "/".join(avg_at(gs, "moves_at", t) for t in MOVE_T)
        mvs = sum(g["mv"] for g in gs)
        one = f"{100 * sum(g['mv1'] for g in gs) / mvs:.0f}%" if mvs else "-"
        c = [sum(g["corners"][k] for g in gs) for k in range(3)]
        ct = sum(c)
        corners = "/".join(f"{100 * x / ct:.0f}" for x in c) + "%" if ct else "-"
        u = sum(g["units"] for g in gs)
        hu = f"{sum(g['houses'] for g in gs) / u:.2f}" if u else "-"
        ms = [x for g in gs for x in g["ms"]]
        msx = f"{sum(ms) / len(ms):.0f} / {max(ms):.0f}" if ms else "-"
        out.append(f"| {name} | {n} | {100 * sum(g['win'] for g in gs) / n:.0f}% | {caps} | "
                   f"{sum(g['sp10'] for g in gs) / n:.1f} / {sum(g['sp'] for g in gs) / n:.1f} | {mv} | {one} | "
                   f"{avg_at(gs, 'units_at', 6)}/{avg_at(gs, 'units_at', 12)} | {avg_at(gs, 'owned_at', 12)} | "
                   f"{corners} | {hu} | {sum(g['lost'] for g in gs) / n:.1f} / {sum(g['killed'] for g in gs) / n:.1f} | "
                   f"{sum(g['attacks'] for g in gs) / n:.1f}/{sum(g['atk_units'] for g in gs) / n:.1f} | {sum(g['adds'] for g in gs) / n:.1f} | "
                   f"{sum(g['removes'] for g in gs) / n:.1f} | {sum(g['errors'] for g in gs) / n:.1f} | "
                   f"{sum(g['turns'] for g in gs) / n:.1f} | {msx} |")
    return "\n".join(out)


def me_agent(path):
    """CodinGame のログの「(me, agent_id N」の N(提出ごとにリーグが変わると別の値)。無ければ None。"""
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.search(r"\(me, agent_id (\d+)", line)
            if m:
                return int(m.group(1))
            if line.startswith("frame"):
                break
    return None


END_REASONS = (("is dominated", "80%支配された"), ("can't score any more points", "得点不能"),
               ("no units or triangles left", "全滅"), ("timeout", "時間切れ"))


def end_reason(path):
    """ログの最後から (負けた席 or None, 終わり方)。200ターンまで続いて点数で決まったら (None, '200ターン')。"""
    with open(path, encoding="utf-8", errors="replace") as f:
        tail = f.read()[-3000:]
    for m in re.finditer(r"\$(\d)(?::| )\s*([^\n]*)", tail):
        for key, jp in END_REASONS:
            if key in m.group(2):
                return int(m.group(1)), jp
    return None, "200ターン"


def reason_table(per, paths_by_name):
    """選んだプレイヤーの勝ち・負けごとの、終わり方(負けた側の理由)と、終わったターンの分布。"""
    cnt = defaultdict(lambda: defaultdict(int))
    ends = defaultdict(list)
    for (f, p), turns in per.items():
        win = turns[0]["result"] == "win"
        loser, why = end_reason(paths_by_name[f])
        k = "勝ち" if win else "負け"
        cnt[k][why] += 1
        ends[k].append(int(turns[0]["end_turn"]))
    out = []
    for k in ("勝ち", "負け"):
        if cnt[k]:
            e = sorted(ends[k])
            q = lambda x: e[min(len(e) - 1, int(x * len(e)))]
            out.append(f"- {k} {sum(cnt[k].values())}(負けた側の理由): "
                       + "、".join(f"{w} {n}" for w, n in sorted(cnt[k].items(), key=lambda x: -x[1]))
                       + f"。終わったターン 平均 {sum(e) / len(e):.0f}、四分位 {q(0.25)}/{q(0.5)}/{q(0.75)}、最大 {e[-1]}")
    return "\n".join(out)


def expand(paths, pattern):
    out = []
    for p in paths:
        if os.path.isdir(p):
            out += [os.path.join(p, f) for f in sorted(os.listdir(p))
                    if f.endswith(".log") and fnmatch.fnmatch(f, pattern)]
        else:
            out.append(p)
    return out


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--player", default="top")
    ap.add_argument("--group", action="store_true", help="名前ごとにまとめる")
    ap.add_argument("--glob", default="*", help="フォルダの中のファイル名で絞る(例: test_*_v2.log)")
    ap.add_argument("--league", type=int, default=0, help="リーグを指定(既定: ログから推定)")
    ap.add_argument("--shadow", default="", help="同じ盤面で応答時間を測る bot(v3 / current / path.cpp)")
    ap.add_argument("--result", choices=("win", "loss"), default="", help="選んだプレイヤーの勝ち / 負けの試合だけ")
    ap.add_argument("--agent", type=int, default=0, help="CodinGame のログのうち、自分の agent_id がこれのものだけ(Gold は 6849502)")
    ap.add_argument("--csv", default="", help="1ターン1行の数字を保存するファイル")
    ap.add_argument("--boards", action="store_true", help="各ターン開始時の盤面と両者の手も出す(標準エラー)")
    args = ap.parse_args()
    simlib.check_wsl()
    paths = expand(args.paths or [simlib.logs_dir()], args.glob)
    if args.agent:
        paths = [p for p in paths if me_agent(p) == args.agent]
    if not paths:
        sys.exit("ログが無い")
    shadow = simlib.resolve_bot(args.shadow).command() if args.shadow else None
    shadow_player = int(args.player) if args.player in ("0", "1") else None
    rows = run_replay(paths, args.league, shadow, shadow_player, args.boards)
    if args.csv:
        with open(args.csv, "w", encoding="utf-8", newline="") as f:
            wr = csv.DictWriter(f, list(rows[0].keys()) if rows else ["file"])
            wr.writeheader()
            wr.writerows(rows)
    keep = select(rows, args.player)
    per = defaultdict(list)
    for r in rows:
        if (r["file"], int(r["player"])) in keep:
            per[(r["file"], int(r["player"]))].append(r)
    if args.result:
        per = {k: v for k, v in per.items() if (v[0]["result"] == "win") == (args.result == "win")}
    group = args.group or args.player in ("top", "me")
    groups = defaultdict(list)
    for (f, p), turns in per.items():
        turns.sort(key=lambda r: int(r["turn"]))
        name = display_name(turns[0]) if group else "all"
        groups[name].append(game_stats(turns))
    if not groups:
        print("no games")
        return 1
    if len(groups) > 1:
        groups["(全体)"] = [g for gs in list(groups.values()) for g in gs]
    print(f"{len(paths)} ログ、選んだプレイヤー: {args.player}")
    print(table(groups))
    allg = groups.get("(全体)") or [g for gs in groups.values() for g in gs]
    n = len(allg)
    print("\nコマンドを1回以上使った試合(選んだプレイヤー): " + "、".join(
        f"{k} {sum(1 for g in allg if g[key] > 0)}/{n}(計 {sum(g[key] for g in allg)} 回)"
        for k, key in (("ATTACK", "attacks"), ("ADD_PATH", "adds"), ("REMOVE_PATH", "removes"))))
    by_name = {os.path.basename(p): p for p in paths}
    rt = reason_table(per, by_name)
    if rt:
        print("\n終わり方(選んだプレイヤーの勝ち・負け別)")
        print(rt)
    return 0


if __name__ == "__main__":
    sys.exit(main())
