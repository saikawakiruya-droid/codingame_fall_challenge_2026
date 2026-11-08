"""囲みで失ったユニットの診断(v10): 自分のユニットが囲まれて消えた手番を、予測で見えていたかどうかで分ける。

ログ(CodinGame のランキング戦・テストゲーム、シミュレーターのログ)を tests/surround_diag.cpp で再生し、
自分のユニットが囲まれて消えた家ごとに、そのターンの盤面で bot の予測を作り直して(CodinGame と同じ深さ 2、
既定は CodinGame 相当の計算量 TIME_SCALE 12)、次の 4 つに分ける。

    c   逃げ道なし: その家に来たどのユニットにも、実際の相手の手に対して生き残る 1 歩(出発した家かその隣、
        SPAWN なら別の角)が無い
    a1  予測で見えていた: 予測の盤面(深さ 0・1 の相手、重み 30 ずつ)か相手が動かない盤面で、その家が囲まれる
        (W_LOSS が付いていた)のに、入った・残った
    a2  W_SUR だけが数えていた: 予測では囲まれないが、相手がこのターンに実際に囲める(ホールの条件、1 点 / 体)
    b   見えていなかった: どれにも出ていない(相手の予測の外の手)。補足: attack = 相手の ATTACK が無ければ
        囲まれない、spawn = 相手の SPAWN が無ければ囲まれない、move = 相手の動きだけで囲んだ

使い方(どのフォルダからでもよい):
    python tests/surround_study.py --glob "battle_v8_*.log"
    python tests/surround_study.py --glob "battle_v7_*.log" --bot v7 --examples 8
    python tests/surround_study.py logs/eval/<実行名>/v8 --player 0 --glob "*.log"      # sim のログ(自分 = 席 0)
    python tests/surround_study.py --glob "battle_v8_*.log" --csv logs/surround/v8.csv

--bot: 予測を作り直す bot(v8、current、path.cpp。既定 v8)。bot のソースは変更せずに #include する
"""

import argparse
import csv
import io
import os
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402
from log_stats import expand  # noqa: E402

CLS = (("c", "逃げ道なし"), ("a1", "予測で見えていた(W_LOSS)"), ("a2", "W_SUR だけ"), ("b", "見えていなかった"))
PHASES = ((1, 10), (11, 20), (21, 200))


def build(bot_spec):
    bot = simlib.resolve_bot(bot_spec)
    src = os.path.abspath(bot.src)
    tag = simlib._hash([src])
    inc = f"{simlib.cache_dir()}/tmp/diagbot_{tag}"
    simlib.wsl_run(["mkdir", "-p", inc], check=True)
    simlib.wsl_run(["cp", simlib.to_wsl(src), f"{inc}/fc_bot.cpp"], check=True)
    cpp = os.path.join(simlib.TESTS, "surround_diag.cpp")
    return simlib.build("surround_diag", cpp, simlib.sim_sources() + [src],
                        flags=("-O2", "-std=c++17", "-pthread", f"-I{inc}"), compile_extra=False)


def run(exe, paths, player, scale, features=False):
    rows = []
    for i in range(0, len(paths), 40):
        args = [exe, "--scale", str(scale)] + (["--features"] if features else [])
        if player is not None:
            args += ["--player", str(player)]
        r = simlib.wsl_run(args + [simlib.to_wsl(p) for p in paths[i:i + 40]])
        for line in (r.stderr or "").splitlines():
            print("  " + line.replace(simlib.to_wsl(simlib.main_folder()), "<main>"), file=sys.stderr)
        if r.returncode != 0:
            sys.exit("surround_diag が失敗した")
        rows += list(csv.DictReader(io.StringIO(r.stdout)))
    return rows


def summarize(rows, games, label):
    n = max(1, games)
    out = [f"\n### {label}({games} 試合、囲まれて消えた家 {len(rows)} 件・{sum(int(r['lost']) for r in rows)} 体)\n",
           "| 分類 | 件 | 体 | 1 試合あたりの体 | T1-10 / 11-20 / 21- の体 | うち選び直しでも失う(件) |",
           "|---|---|---|---|---|---|"]
    tot = sum(int(r["lost"]) for r in rows) or 1
    for c, name in CLS:
        rs = [r for r in rows if r["cls"] == c]
        u = sum(int(r["lost"]) for r in rs)
        ph = "/".join(str(sum(int(r["lost"]) for r in rs if a <= int(r["turn"]) <= b)) for a, b in PHASES)
        rep = sum(1 for r in rs if int(r["replay_lost"]) > 0)
        out.append(f"| {c}: {name} | {len(rs)} | {u}({100 * u / tot:.0f}%) | {u / n:.1f} | {ph} | {rep} |")
    for c in ("a2", "b"):
        rs = [r for r in rows if r["cls"] == c]
        if rs:
            sub = defaultdict(int)
            for r in rs:
                sub[r["sub"]] += int(r["lost"])
            out.append(f"\n- {c} の補足(体): " + "、".join(f"{k} {v}" for k, v in sorted(sub.items(), key=lambda x: -x[1])))
    a1 = [r for r in rows if r["cls"] == "a1"]
    if a1:
        w = defaultdict(int)
        for r in a1:
            w[(int(r["pred_w"]), int(r["stays"]))] += int(r["lost"])
        out.append("- a1 の内訳(体、予測の重みの合計 / 動かない盤面でも): " +
                   "、".join(f"重み {k[0]}{'+動かない' if k[1] else ''} {v}" for k, v in sorted(w.items())))
        out.append(f"- a1 のうち W_SUR も数えていた: {sum(int(r['lost']) for r in a1 if r['sur'] == '1')} 体")
    return "\n".join(out)


def bucket(x, edges):
    for lo, hi, name in edges:
        if lo <= x <= hi:
            return name
    return "?"


FEATS = (
    ("units", "家の自分のユニット", ((1, 1, "1"), (2, 2, "2"), (3, 3, "3"), (4, 5, "4-5"), (6, 999, "6+"))),
    ("slack", "ホールの余り(SPAWN 込み)", ((0, 0, "0"), (1, 1, "1"), (2, 3, "2-3"), (4, 999, "4+"))),
    ("slack_ns", "ホールの余り(SPAWN 無し)", ((-999, -1, "SPAWN が要る"), (0, 0, "0"), (1, 2, "1-2"), (3, 999, "3+"))),
    ("missing", "まだ相手が上回っていない隣", ((0, 0, "0"), (1, 1, "1"), (2, 2, "2"), (3, 999, "3+"))),
    ("k", "隣の数", ((1, 2, "1-2"), (3, 3, "3"), (4, 4, "4"), (5, 999, "5+"))),
    ("turn", "ターン", ((1, 10, "1-10"), (11, 20, "11-20"), (21, 30, "21-30"), (31, 999, "31-"))),
)


def feature_tables(rows):
    """--features: 相手が囲める家(ホールの条件)の、特徴ごとの「実際に囲まれた割合」。"""
    out = [f"\n{len(rows)} 件(ターンの終わりに自分のユニットがいて、相手がそのターンに囲める家)。"
           f"実際に囲まれた {sum(int(r['died']) for r in rows)} 件"
           f"({100 * sum(int(r['died']) for r in rows) / max(1, len(rows)):.1f}%)。割合はユニットの数で重み付け: "
           f"{100 * sum(int(r['died']) * int(r['units']) for r in rows) / max(1, sum(int(r['units']) for r in rows)):.1f}%"]
    for col, name, edges in FEATS:
        out += [f"\n#### {name}\n", "| 値 | 件 | 囲まれた | 割合 |", "|---|---|---|---|"]
        acc = defaultdict(lambda: [0, 0])
        for r in rows:
            b = bucket(int(r[col]), edges)
            acc[b][0] += 1
            acc[b][1] += int(r["died"])
        for _, _, b in edges:
            if acc[b][0]:
                out.append(f"| {b} | {acc[b][0]} | {acc[b][1]} | {100 * acc[b][1] / acc[b][0]:.1f}% |")
    # 2 つの組み合わせ: 余り(SPAWN 無し)× まだ上回っていない隣
    out += ["\n#### ホールの余り(SPAWN 無し)× まだ相手が上回っていない隣(割合、件)\n"]
    e1, e2 = FEATS[2][2], FEATS[3][2]
    out.append("| 余り \\ 隣 | " + " | ".join(b for _, _, b in e2) + " |")
    out.append("|---|" + "---|" * len(e2))
    for _, _, b1 in e1:
        cells = []
        for _, _, b2 in e2:
            rs = [r for r in rows if bucket(int(r["slack_ns"]), e1) == b1 and bucket(int(r["missing"]), e2) == b2]
            cells.append(f"{100 * sum(int(r['died']) for r in rs) / len(rs):.0f}%({len(rs)})" if rs else "-")
        out.append(f"| {b1} | " + " | ".join(cells) + " |")
    return "\n".join(out)


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--glob", default="battle_v8_*.log")
    ap.add_argument("--bot", default="v8", help="予測を作り直す bot(既定 v8)")
    ap.add_argument("--player", type=int, default=None, help="自分の席(既定: ログの me)")
    ap.add_argument("--scale", type=int, default=12, help="予測を作る時の TIME_SCALE(既定 12 = CodinGame 相当)")
    ap.add_argument("--examples", type=int, default=5, help="分類ごとに出す例の数(失った数の多い順)")
    ap.add_argument("--csv", default="", help="1 件 1 行の結果を保存するファイル")
    ap.add_argument("--me-name", default="", help="シミュレーターのログで自分の名前(tests/evaluate.py の自分は A)。席はログごとに決める")
    ap.add_argument("--features", action="store_true",
                    help="相手が囲める家すべての特徴と、実際に囲まれた割合(相手のモデルの材料)")
    args = ap.parse_args()
    simlib.check_wsl()
    paths = expand(args.paths or [simlib.logs_dir()], args.glob)
    if not paths:
        sys.exit("ログが無い")
    exe = build(args.bot)
    if args.me_name:  # シミュレーターのログ: 自分の名前の席ごとに分けて回す
        from loss_study import seat_of
        by = {0: [], 1: []}
        for p in paths:
            s = seat_of(p, args.me_name)
            if s is not None:
                by[s].append(p)
        rows = []
        for seat, ps in by.items():
            if ps:
                rows += run(exe, ps, seat, args.scale, args.features)
    else:
        rows = run(exe, paths, args.player, args.scale, args.features)
    if args.csv:
        os.makedirs(os.path.dirname(os.path.abspath(args.csv)), exist_ok=True)
        with open(args.csv, "w", newline="", encoding="utf-8") as f:
            if rows:
                w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
                w.writeheader()
                w.writerows(rows)
    ng = len(paths)
    if args.features:
        print(f"{ng} 試合を再生")
        for label, rs in (("全体", rows), ("負けた試合", [r for r in rows if r["result"] == "loss"]),
                          ("勝った試合", [r for r in rows if r["result"] == "win"])):
            print(f"\n### {label}")
            print(feature_tables(rs))
        return 0
    wins = [r for r in rows if r["result"] == "win"]
    loss = [r for r in rows if r["result"] == "loss"]
    gw = len({r["file"] for r in wins})
    gl = len({r["file"] for r in loss})
    print(f"{ng} 試合を再生(予測を作り直す bot: {args.bot}、TIME_SCALE {args.scale})。囲まれた手番のある試合: 勝ち {gw}・負け {gl}")
    print(summarize(rows, ng, "全体"))
    print(summarize(loss, gl, "負けた試合(囲まれた手番のある試合で割った)"))
    print(summarize(wins, gw, "勝った試合(同)"))
    print("\n### 例(失った数の多い順)\n")
    print("| 分類 | file | ターン | 家 | 失った | 予測の重み | 動かない | W_SUR | 補足 | 選び直しでも失う | 結果 |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for c, _ in CLS:
        rs = sorted([r for r in rows if r["cls"] == c], key=lambda r: -int(r["lost"]))[:args.examples]
        for r in rs:
            print(f"| {c} | {r['file']} | {r['turn']} | {r['house']} | {r['lost']} | {r['pred_w']} | {r['stays']} | "
                  f"{r['sur']} | {r['sub']} | {r['replay_lost']} | {r['result']} |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
