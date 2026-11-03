"""ゲームのログ(CodinGame のテストゲーム、またはシミュレーターの --log / --log-dir)から、
1人のプレイヤーの序盤の数字を数える。まね bot を E-21 の調査(reports/2026-11-03_E21_top_bots_study.md)の数字と比べるため。

使い方(ゲームのフォルダから):
    python sparring/tests/mimic_stats.py <ログ or フォルダ> ... [--player top|0|1|<名前の一部>]

--player:
    top(既定)   CodinGame のログで「(me」が付いていない側(上位プレイヤー)
    0 / 1        座席の番号
    名前の一部   agents 行の名前(シミュレーターでは起動コマンド)に含まれる文字列。例: mimic_spawner

出す数字(1試合平均):
    取得 T3/T5/T8/T10   ターン3/5/8/10 までに取った三角形の累計(summary の captured。取り直しを含む)
    SPAWN T10 / 全体    ターン10までと試合全体の SPAWN の数
    MOVE T1/T4/T8/T12   そのターンの MOVE コマンドの数
    1体 MOVE            1回の MOVE で動かす数が 1 の割合
    失った              相手に囲まれて消えたユニットの数(summary の surrounded)
"""

import argparse
import glob
import os
import re
import sys

TURN_MARKS = (1, 4, 8, 12)
CAPTURE_MARKS = (3, 5, 8, 10)


def read_log(path):
    agents, frames = {}, []
    cur = None
    in_agents = False
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\n")
            if line.startswith("agents:"):
                in_agents = True
                continue
            m = re.match(r"^frame (\d+)(?: agent (\d+))?", line)
            if m:
                in_agents = False
                cur = {"agent": int(m.group(2)) if m.group(2) else -1, "stdout": None, "summary": []}
                frames.append(cur)
                continue
            if in_agents:
                m = re.match(r"^\s+(\d+) (.*)$", line)
                if m:
                    agents[int(m.group(1))] = m.group(2)
                continue
            if cur is None:
                continue
            s = line.strip()
            if s.startswith("stdout:"):
                cur["stdout"] = s[len("stdout:"):].strip()
            elif s.startswith("summary:"):
                cur["summary"].append(s[len("summary:"):].strip())
            elif cur["summary"] and s.startswith("$"):
                cur["summary"].append(s)
    return agents, frames


def pick_player(agents, want):
    if want in ("0", "1"):
        return int(want)
    if want == "top":
        for k, v in agents.items():
            if "(me" not in v:
                return k
        return None
    for k, v in agents.items():
        if want in v:
            return k
    return None


def game_stats(frames, p):
    turn = 0
    seen = {0: 0, 1: 0}
    caps = {}
    spawns_t10 = spawns = 0
    moves_at = {}
    move_units = []
    lost = 0
    for fr in frames:
        a = fr["agent"]
        if a in (0, 1) and fr["stdout"] is not None:
            seen[a] += 1
            turn = max(seen.values())
            if a == p:
                cmds = [c.strip() for c in fr["stdout"].split(";") if c.strip()]
                mv = [c for c in cmds if c.upper().startswith("MOVE ")]
                sp = [c for c in cmds if c.upper().startswith("SPAWN ")]
                spawns += len(sp)
                if turn <= 10:
                    spawns_t10 += len(sp)
                if turn in TURN_MARKS:
                    moves_at[turn] = len(mv)
                for c in mv:
                    parts = c.split()
                    if len(parts) >= 4 and parts[3].lstrip("-").isdigit():
                        move_units.append(int(parts[3]))
        for s in fr["summary"]:
            m = re.match(r"^\$(\d) captured (\d+) triangle", s)
            if m and int(m.group(1)) == p:
                caps[turn] = caps.get(turn, 0) + int(m.group(2))
            m = re.match(r"^\$(\d) surrounded (\d+) unit", s)
            if m and int(m.group(1)) != p:
                lost += int(m.group(2))
    cum = {}
    for mark in CAPTURE_MARKS:
        cum[mark] = sum(v for t, v in caps.items() if t <= mark)
    return {"caps": cum, "spawns_t10": spawns_t10, "spawns": spawns, "moves_at": moves_at,
            "move_units": move_units, "lost": lost, "turns": turn}


def expand(paths):
    out = []
    for p in paths:
        if os.path.isdir(p):
            out += sorted(glob.glob(os.path.join(p, "*.log")))
        else:
            out.append(p)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("paths", nargs="+")
    ap.add_argument("--player", default="top")
    ap.add_argument("--group", action="store_true", help="相手の名前ごとにまとめる(CodinGame のログ用)")
    args = ap.parse_args()
    groups = {}
    for path in expand(args.paths):
        agents, frames = read_log(path)
        p = pick_player(agents, args.player)
        if p is None:
            continue
        name = agents.get(p, "?").split(" (")[0] if args.group else "all"
        groups.setdefault(name, []).append(game_stats(frames, p))
    if not groups:
        print("no games")
        return 1
    print("group | games | 取得 T3/T5/T8/T10 | SPAWN T10 / 全体 | MOVE T1/T4/T8/T12 | 1体 MOVE | 失った | ターン")
    for name, gs in sorted(groups.items()):
        n = len(gs)
        caps = "/".join(f"{sum(g['caps'][m] for g in gs) / n:.1f}" for m in CAPTURE_MARKS)
        mv = []
        for t in TURN_MARKS:
            xs = [g["moves_at"][t] for g in gs if t in g["moves_at"]]
            mv.append(f"{sum(xs) / len(xs):.1f}" if xs else "-")
        units = [u for g in gs for u in g["move_units"]]
        one = sum(1 for u in units if u == 1) / len(units) if units else 0
        print(f"{name} | {n} | {caps} | {sum(g['spawns_t10'] for g in gs) / n:.1f} / "
              f"{sum(g['spawns'] for g in gs) / n:.1f} | {'/'.join(mv)} | {one:.0%} | "
              f"{sum(g['lost'] for g in gs) / n:.1f} | {sum(g['turns'] for g in gs) / n:.1f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
