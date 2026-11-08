"""時間切れの調べ: ランキング戦のログから、自分が時間切れした試合をすべて探し、そのターンの様子
(ターン、座席、ユニット数、直前のターンの SPAWN、時間切れのフレームに残った出力の長さ)を並べ、
同じログの全ターンの分布(基準)と比べる。v10t(2026-11-08)で、v7・v8 の時間切れに共通点があるかを見るために作った。

使い方(どのフォルダからでもよい。log_replay は WSL でビルドして WSL の中で動かす):
    python tests/timeout_study.py                                   # 既定: battle_v7_*.log と battle_v8_*.log
    python tests/timeout_study.py --glob "battle_v8_*.log"

自分の時間切れ = ログの最後の tooltips の「frame N: $k timeout!」で、k が自分の座席のもの。
時間切れのターン = そのフレームまでに自分の出力が入ったフレームの数 + 1(ログの frame は 1ターンに 2〜4 個ある)。
基準: 同じログの、自分の 2 ターン目以降の全ターン(盤面は log_replay の再生から)。
"""

import argparse
import fnmatch
import os
import re
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402
from log_stats import run_replay  # noqa: E402


def read_log(path):
    """(自分の座席, 相手の名前, 時間切れした座席 or None, 時間切れのフレーム, 自分のターン, そのフレームに残った出力)"""
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    me = None
    opp = ""
    for m in re.finditer(r"^  ([01]) (\S+) \((me)?", text, re.M):
        if m.group(3):
            me = int(m.group(1))
        else:
            opp = m.group(2)
    tm = re.search(r"frame (\d+): \$(\d) timeout!", text)
    if me is None or not tm:
        return me, opp, None, None, None, ""
    frame, who = int(tm.group(1)), int(tm.group(2))
    # 自分の出力が入ったフレーム(「frame N agent k」の後の stdout)を、時間切れのフレームより前で数える
    turns = 0
    for fm in re.finditer(r"^frame (\d+) agent (\d)\n((?:  .*\n|      .*\n)*)", text, re.M):
        fno, ag, body = int(fm.group(1)), int(fm.group(2)), fm.group(3)
        if fno >= frame:
            break
        if ag == who and "stdout:" in body:
            turns += 1
    # 時間切れのフレームに残った出力(座席 1 は同じフレーム、座席 0 は 1 つ前のフレームに出る)
    left = ""
    for fm in re.finditer(r"^frame (\d+) agent (\d)\n((?:  .*\n|      .*\n)*)", text, re.M):
        fno, ag, body = int(fm.group(1)), int(fm.group(2)), fm.group(3)
        if fno in (frame - 1, frame) and ag == who:
            s = re.search(r"stdout: (.*)", body)
            if s:
                left = s.group(1)
    return me, opp, who, frame, turns + 1, left


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--glob", action="append", default=[], help="logs/ の中のファイル名のパターン(複数可)")
    args = ap.parse_args()
    simlib.check_wsl()
    pats = args.glob or ["battle_v7_*.log", "battle_v8_*.log"]
    logs = simlib.logs_dir()
    paths = sorted(os.path.join(logs, f) for f in os.listdir(logs) if any(fnmatch.fnmatch(f, p) for p in pats))
    info = {os.path.basename(p): read_log(p) for p in paths}
    mine = [f for f, v in info.items() if v[2] is not None and v[2] == v[0]]
    theirs = [f for f, v in info.items() if v[2] is not None and v[2] != v[0]]
    print(f"ログ {len(paths)} 本。自分の時間切れ {len(mine)}、相手の時間切れ {len(theirs)}")
    seats = defaultdict(int)
    for f, v in info.items():
        if v[0] is not None:
            seats[v[0]] += 1
    print(f"自分の座席: 0 が {seats[0]} 試合、1 が {seats[1]} 試合")

    rows = []
    for i in range(0, len(paths), 40):  # コマンドラインの長さの制限(Windows)のため 40 本ずつ
        rows += run_replay(paths[i:i + 40])
    by = defaultdict(dict)  # (file, player) -> turn -> row
    for r in rows:
        by[(os.path.basename(r["file"]), int(r["player"]))][int(r["turn"])] = r

    def prev_spawns(f, p, t):
        r = by[(f, p)].get(t - 1)
        return int(r["spawns"]) if r else 0

    print()
    print("| ログ | 版 | 相手 | 座席 | フレーム | ターン | ユニット 自分 / 相手 | 直前の SPAWN 自分 / 相手 | 直前に失った | 残った出力の長さ |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for f in mine:
        me, opp, who, frame, turn, left = info[f]
        r = by[(f, me)].get(turn, {})
        lost = by[(f, me)].get(turn - 1, {}).get("lost", "-")
        ver = f.split("_")[1]
        print(f"| {f} | {ver} | {opp} | {me} | {frame} | {turn} | {r.get('units', '-')} / {r.get('opp_units', '-')} | "
              f"{prev_spawns(f, me, turn)} / {prev_spawns(f, 1 - me, turn)} | {lost} | {len(left)} |")

    # 基準: 自分の 2 ターン目以降の全ターン
    base = []
    for f, v in info.items():
        me = v[0]
        if me is None:
            continue
        for t, r in by[(f, me)].items():
            if t >= 2:
                base.append((t, int(r["units"]), int(r["opp_units"]), prev_spawns(f, me, t), prev_spawns(f, 1 - me, t)))
    if base:
        n = len(base)
        early = [b for b in base if 2 <= b[0] <= 12]
        both = sum(1 for b in early if b[3] > 0 and b[4] > 0)
        print()
        print(f"基準(自分の 2 ターン目以降、{n} ターン): ターン 2〜12 は {len(early)} ターン({len(early) / n:.0%})")
        if early:
            print(f"  ターン 2〜12 のうち、直前のターンに両方が SPAWN したもの {both / len(early):.0%}、"
                  f"ユニット(自分)の中央値 {sorted(b[1] for b in early)[len(early) // 2]}、"
                  f"(自分 + 相手)の中央値 {sorted(b[1] + b[2] for b in early)[len(early) // 2]}")
        print(f"  全ターンのユニット(自分 + 相手)の中央値 {sorted(b[1] + b[2] for b in base)[n // 2]}、"
              f"90% 点 {sorted(b[1] + b[2] for b in base)[int(n * 0.9)]}")


if __name__ == "__main__":
    main()
