"""負けの診断: CodinGame のログ(ランキング戦・テストゲーム)を再生し、自分の負けがいつ・何で決まったかを数える(v9 の診断)。

tests/log_replay.cpp(log_stats.py と同じ再生)の 1 ターン 1 行の数字から、1 試合ごとに次を出し、
勝ち・負け別、相手の順位の帯別、相手が ADD_PATH を使ったか別にまとめる。

使い方(どのフォルダからでもよい):
    python tests/loss_study.py --glob "battle_v7_*.log"
    python tests/loss_study.py --glob "battle_v7_*.log" --games      # 負けた試合を 1 行ずつも出す

出す数字(自分から見て。1 試合平均):
    ユニット差 Tn        ターン n の開始時の 自分 - 相手 のユニット数(そのターンまで続いた試合の平均)
    三角形差 Tn          同じく、持っている三角形の差
    取得差 T10           ターン 10 までに取った三角形の累計の差
    囲まれて失った       相手に囲まれて消えた自分のユニット(区間: T1〜10 / T11〜20 / T21〜)
    ATTACK で失った      相手の ATTACK で消えた自分のユニット(同じ区間)
    倒した               囲んで + ATTACK で消した相手のユニット
    負けの型             T10 の時点でユニット差が -3 以下なら「序盤で離された」、そうでなければ「後で崩れた」
    差が開いたターン     ユニット差が初めて -5 以下になったターン

--boards(盤面から。log_replay --dump を使う。ターン開始時の盤面、自分と相手それぞれ):
    構え         持っている三角形のうち、3 つの角すべてに自分のユニットがいるもの(次の手で ATTACK できる形)の数
    機会         構えの三角形の角の隣に、相手のユニットが ATTACK_MIN(4)体以上いる家がある(ATTACK で 4 体以上倒せる)ターンの割合
    撃った       そのターンに ATTACK した割合(相手の ATTACK で倒されたユニットの数から)
    3 角の割合   持っている三角形のうち、3 つの角すべてにユニットがいるものの割合
"""

import argparse
import os
import re
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402
from log_stats import end_reason, expand, run_replay  # noqa: E402

TS = (5, 8, 10, 12, 15, 20)
PHASES = ((1, 10), (11, 20), (21, 200))


def seat_of(path, name):
    """(v10)シミュレーターのログ(agents 行が「0 A」「1 B」)で、名前が name の席。無ければ None。"""
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"\s+(\d) (\S+)\s*$", line)
            if m and m.group(2) == name:
                return int(m.group(1))
            if line.startswith("frame"):
                break
    return None


def ranks(path, me_name=None):
    """ログの agents 行から (自分の席, {席: 順位})。me_name(v10): シミュレーターのログで自分の名前(A / B)。"""
    if me_name:
        return seat_of(path, me_name), {}
    me, rk = None, {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"\s+(\d) (\S+) \((me, )?agent_id -?\d+(?:, rank (\d+))?", line)
            if m:
                p = int(m.group(1))
                if m.group(3):
                    me = p
                if m.group(4):
                    rk[p] = int(m.group(4))
            if line.startswith("frame"):
                break
    return me, rk


def game(rows_me, rows_op, path):
    rows_me.sort(key=lambda r: int(r["turn"]))
    rows_op = {int(r["turn"]): r for r in rows_op}
    g = {"win": rows_me[0]["result"] == "win", "turns": int(rows_me[0]["end_turn"]), "opp": rows_me[0]["opp_name"],
         "file": os.path.basename(path)}
    _, why = end_reason(path)
    g["why"] = why
    g["udiff"], g["tdiff"] = {}, {}
    g["lost"] = [0] * len(PHASES)
    g["atk_lost"] = [0] * len(PHASES)
    g["killed"] = 0
    cap_me = cap_op = 0
    g["gap_turn"] = None
    g["opp_add"] = g["opp_rem"] = 0
    g["opp_add_first"] = None
    g["my_atk"] = 0
    for r in rows_me:
        t = int(r["turn"])
        o = rows_op.get(t)
        ud = int(r["units"]) - int(r["opp_units"])
        if t in TS:
            g["udiff"][t] = ud
            g["tdiff"][t] = int(r["owned"]) - int(r["opp_owned"])
        if ud <= -5 and g["gap_turn"] is None:
            g["gap_turn"] = t
        ph = next(i for i, (a, b) in enumerate(PHASES) if a <= t <= b)
        g["lost"][ph] += int(r["lost"])
        g["killed"] += int(r["killed"]) + int(r["attacked_units"])
        g["my_atk"] += int(r["attacks"])
        if t <= 10:
            cap_me += int(r["captured"])
        if o:
            g["atk_lost"][ph] += int(o["attacked_units"])
            if t <= 10:
                cap_op += int(o["captured"])
            a = int(o["add_paths"])
            g["opp_add"] += a
            g["opp_rem"] += int(o["remove_paths"])
            if a and g["opp_add_first"] is None:
                g["opp_add_first"] = t
    g["capdiff10"] = cap_me - cap_op
    u10 = g["udiff"].get(10)
    g["early"] = u10 is not None and u10 <= -3
    return g


def avg(xs):
    xs = [x for x in xs if x is not None]
    return f"{sum(xs) / len(xs):+.1f}" if xs else "-"


def avgp(xs):
    xs = [x for x in xs if x is not None]
    return f"{sum(xs) / len(xs):.1f}" if xs else "-"


def table(groups):
    head = ("| group | 試合 | 勝率 | ユニット差 " + "/".join(f"T{t}" for t in TS) + " | 三角形差 T10/T15/T20 | 取得差 T10 | "
            "囲まれて失った T1-10/11-20/21- | ATTACK で失った 同 | 倒した | 自分の ATTACK | 相手 ADD_PATH 使用 | ターン |")
    out = [head, "|" + "---|" * (head.count("|") - 1)]
    for name, gs in groups:
        if not gs:
            continue
        n = len(gs)
        ud = "/".join(avg([g["udiff"].get(t) for g in gs]) for t in TS)
        td = "/".join(avg([g["tdiff"].get(t) for g in gs]) for t in (10, 15, 20))
        lost = "/".join(avgp([g["lost"][i] for g in gs]) for i in range(len(PHASES)))
        al = "/".join(avgp([g["atk_lost"][i] for g in gs]) for i in range(len(PHASES)))
        add = sum(1 for g in gs if g["opp_add"] > 0)
        out.append(f"| {name} | {n} | {100 * sum(g['win'] for g in gs) / n:.0f}% | {ud} | {td} | "
                   f"{avg([g['capdiff10'] for g in gs])} | {lost} | {al} | {avgp([g['killed'] for g in gs])} | "
                   f"{avgp([g['my_atk'] for g in gs])} | {add}({100 * add / n:.0f}%) | {avgp([g['turns'] for g in gs])} |")
    return "\n".join(out)


BBUCKETS = ((1, 10), (11, 20), (21, 30), (31, 200))


def board_section(paths, rows, games):
    """ターン開始時の盤面から、自分・相手の ATTACK の構え・機会・撃った割合(勝ち・負け別)。"""
    import json
    exe = simlib.build_tool("log_replay", os.path.join(simlib.TESTS, "log_replay.cpp"))
    dump = os.path.join(simlib.logs_dir("board_study"), "loss_study_dump.jsonl")
    ev = {(r["file"], int(r["turn"]), int(r["player"])): int(r["attacks"]) for r in rows}
    acc = defaultdict(lambda: [0] * 6)  # (結果, 側, 区間) -> [ターン, 構えの数, 機会, 機会で撃った, 3角, 持っている三角形]
    for i in range(0, len(paths), 60):
        r = simlib.wsl_run([exe, "--dump", simlib.to_wsl(dump)] + [simlib.to_wsl(p) for p in paths[i:i + 60]])
        if r.returncode != 0:
            sys.exit("log_replay が失敗した")
        with open(dump, encoding="utf-8") as f:
            for line in f:
                b = json.loads(line)
                g = games.get(b["file"])
                if g is None:
                    continue
                me = b["me"]
                nb = b["nb"]
                t = b["turn"]
                bk = next(k for k, (lo, hi) in enumerate(BBUCKETS) if lo <= t <= hi)
                for side, p in (("自分", me), ("相手", 1 - me)):
                    q = 1 - p
                    armed = 0
                    opp = False
                    full = held = 0
                    for tr in b["tri"]:
                        if tr[3] != p:
                            continue
                        held += 1
                        c = tr[:3]
                        if all(b["units"][x][p] >= 1 for x in c):
                            full += 1
                            armed += 1
                            if any(b["units"][v][q] >= 4 for x in c for v in nb[x]):
                                opp = True
                    a = acc[(g["win"], side, bk)]
                    a[0] += 1
                    a[1] += armed
                    a[4] += full
                    a[5] += held
                    if opp:
                        a[2] += 1
                        if ev.get((b["file"], t, p), 0) > 0:
                            a[3] += 1
    print("\n### ATTACK の構えと機会(ターン開始時の盤面。--boards)\n")
    print("| 試合 | 側 | 区間 | ターン数 | 構え / ターン | 機会のあるターン | 機会で撃った | 3 角の割合 |")
    print("|---|---|---|---|---|---|---|---|")
    for win in (True, False):
        for side in ("自分", "相手"):
            for k, (lo, hi) in enumerate(BBUCKETS):
                a = acc.get((win, side, k))
                if not a or not a[0]:
                    continue
                print(f"| {'勝ち' if win else '負け'} | {side} | T{lo}〜{hi if hi < 200 else ''} | {a[0]} | {a[1] / a[0]:.2f} | "
                      f"{100 * a[2] / a[0]:.0f}% | {100 * a[3] / a[2] if a[2] else 0:.0f}% | {100 * a[4] / a[5] if a[5] else 0:.0f}% |")


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--glob", default="battle_v7_*.log")
    ap.add_argument("--games", action="store_true", help="負けた試合を 1 行ずつも出す")
    ap.add_argument("--boards", action="store_true", help="盤面から ATTACK の構え・機会も数える(log_replay --dump)")
    ap.add_argument("--me-name", default="", help="(v10)シミュレーターのログで自分の名前(tests/evaluate.py の自分は A)")
    args = ap.parse_args()
    simlib.check_wsl()
    paths = expand(args.paths or [simlib.logs_dir()], args.glob)
    if not paths:
        sys.exit("ログが無い")
    rows = run_replay(paths)
    by = defaultdict(lambda: defaultdict(list))
    for r in rows:
        by[r["file"]][int(r["player"])].append(r)
    path_of = {os.path.basename(p): p for p in paths}
    gs = []
    for f, ps in by.items():
        path = path_of.get(f, f)
        me, rk = ranks(path, args.me_name)
        if me is None or me not in ps or (1 - me) not in ps:
            continue
        g = game(ps[me], ps[1 - me], path)
        g["opp_rank"] = rk.get(1 - me)
        g["my_rank"] = rk.get(me)
        gs.append(g)
    print(f"{len(gs)} 試合(自分から見た数字)\n")
    win = [g for g in gs if g["win"]]
    loss = [g for g in gs if not g["win"]]
    groups = [("全体", gs), ("勝ち", win), ("負け", loss),
              ("負け: 序盤で離された(T10 のユニット差 ≤ -3)", [g for g in loss if g["early"]]),
              ("負け: 後で崩れた", [g for g in loss if not g["early"]])]
    print(table(groups))
    print("\n### 相手の順位の帯別\n")
    bands = [("相手 1〜100 位", lambda r: r is not None and r <= 100), ("相手 101〜180 位", lambda r: r is not None and 100 < r <= 180),
             ("相手 181〜230 位", lambda r: r is not None and 180 < r <= 230), ("相手 231 位〜", lambda r: r is not None and r > 230)]
    print(table([(name, [g for g in gs if f(g["opp_rank"])]) for name, f in bands]))
    print("\n### 相手が ADD_PATH を使ったか\n")
    print(table([("相手が ADD_PATH を使った", [g for g in gs if g["opp_add"] > 0]),
                 ("使わなかった", [g for g in gs if g["opp_add"] == 0])]))
    used = [g for g in gs if g["opp_add"] > 0]
    if used:
        firsts = sorted(g["opp_add_first"] for g in used)
        print(f"\n- 相手の最初の ADD_PATH のターン: 平均 {sum(firsts) / len(firsts):.0f}、中央値 {firsts[len(firsts) // 2]}、"
              f"最小 {firsts[0]}、最大 {firsts[-1]}。1 試合の回数 平均 {sum(g['opp_add'] for g in used) / len(used):.1f}")
        before = [g for g in used if not g["win"] and g["gap_turn"] is not None and g["gap_turn"] < g["opp_add_first"]]
        print(f"- 負けた {sum(1 for g in used if not g['win'])} 試合のうち、ユニット差が -5 以下になったのが最初の ADD_PATH より前: {len(before)}")
    print("\n### 負けの終わり方とユニット差が開いたターン\n")
    why = defaultdict(int)
    for g in loss:
        why[g["why"]] += 1
    print("- 終わり方: " + "、".join(f"{k} {v}" for k, v in sorted(why.items(), key=lambda x: -x[1])))
    gt = sorted(g["gap_turn"] for g in loss if g["gap_turn"] is not None)
    if gt:
        print(f"- ユニット差が初めて -5 以下になったターン({len(gt)} / {len(loss)} 試合): 四分位 "
              f"{gt[len(gt) // 4]}/{gt[len(gt) // 2]}/{gt[3 * len(gt) // 4]}")
    if args.boards:
        board_section(paths, rows, {g["file"]: g for g in gs})
    if args.games:
        print("\n| file | 相手(順位) | 型 | 終わり方 | ユニット差 T10/T15/T20 | 囲まれて失った | ATTACK で失った | 相手 ADD_PATH(最初) | ターン |")
        print("|---|---|---|---|---|---|---|---|---|")
        for g in sorted(loss, key=lambda g: g["file"]):
            print(f"| {g['file']} | {g['opp']}({g['opp_rank']}) | {'序盤' if g['early'] else '後'} | {g['why']} | "
                  + "/".join(str(g['udiff'].get(t, '-')) for t in (10, 15, 20))
                  + f" | {sum(g['lost'])} | {sum(g['atk_lost'])} | {g['opp_add']}({g['opp_add_first']}) | {g['turns']} |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
