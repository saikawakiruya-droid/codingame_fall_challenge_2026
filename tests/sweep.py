"""重みの比べ方: 1つの bot の設定(引数)をいくつか、同じ相手・seed・試合数で順番に対戦させ、1つの表にする。

使い方(どのフォルダからでもよい。シミュレーターと bot は WSL でビルドして WSL の中で動かす):
    python tests/sweep.py current --cfg base= --cfg "sur4=W_SUR=4" --cfg "sur10=W_SUR=10 W_RISK=0" \
        --only v5,v4,mimic_silver,mimic_silver_banker --name v7_r1
    python tests/sweep.py current --cfg base= --cfg "am3=ATTACK_MIN=3" --league 3 -n 30

- `--cfg 名前=引数`: 引数は bot の main が読む `NAME=VALUE`(空なら既定のまま)。何個でも並べる
- 設定は 1つずつ順番に回す(同時に回すと 1 つの bot に使える計算が減り、持ち時間で動く bot の強さが変わるため)。
  1 つの設定の中では、evaluate.py と同じく 3 相手を同時に回す
- 始める時に bot のソースを結果のフォルダに写し、それをビルドする(回している間に bot.cpp を直しても混ざらない)
- `--cg-compute` は evaluate.py と同じ(自分と相手を CodinGame 相当の計算量にする)
- 標準評価(evaluate.py)の代わりではない。試作の途中で重みを比べるためのもの。結果は reports/ ではなく
  メインの作業フォルダの logs/sweep/<名前>_<日時>/(summary.md と、設定・相手ごとの CSV)
"""

import argparse
import datetime
import os
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bot", help="v7 / current / path/to/bot.cpp")
    ap.add_argument("--cfg", action="append", required=True, help="名前=引数(例: sur4=W_SUR=4)")
    ap.add_argument("--only", required=True, help="相手(コンマ区切り)")
    ap.add_argument("--league", type=int, default=2)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("-n", type=int, default=50, help="seed の数(1相手 2n 試合)")
    ap.add_argument("--cg-compute", action="store_true")
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--threads", type=int, default=0)
    ap.add_argument("--name", default="sweep")
    args = ap.parse_args()

    simlib.check_wsl()
    base = simlib.resolve_bot(args.bot)
    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    run = f"{args.name}_L{args.league}_s{args.seed}n{args.n}" + ("_cgc" if args.cg_compute else "") + f"_{stamp}"
    work = simlib.logs_dir("sweep", run)
    src = os.path.join(work, "bot.cpp")
    shutil.copyfile(base.src, src)
    opps = [simlib.resolve_bot(x) for x in args.only.split(",") if x]
    if args.cg_compute:
        opps = [simlib.cg_compute(o) for o in opps]
    threads = args.threads or max(1, (os.cpu_count() or 4) // args.jobs)
    sim = simlib.build_sim()
    for o in opps:
        o.command()

    cfgs = []
    for c in args.cfg:
        name, _, extra = c.partition("=")
        cfgs.append((name, extra.strip()))
    print(f"sweep: {os.path.relpath(base.src, simlib.REPO)}  設定 {len(cfgs)}  相手 {len(opps)}  "
          f"L{args.league} seed {args.seed}〜{args.seed + args.n - 1}" + (" cg-compute" if args.cg_compute else ""))

    table = []  # (cfg, [(wins, games, diff)])
    t0 = time.time()
    for name, extra in cfgs:
        me = simlib.Bot(name, src, extra)
        if args.cg_compute:
            me = simlib.cg_compute(me)
        me_cmd = me.command()

        def one(o):
            rows = simlib.run_match(sim, me_cmd, o.command(), args.n, args.seed, args.league,
                                    os.path.join(work, f"{name}__{o.name}.csv"), threads)
            w = sum(r["winner"] == "A" for r in rows)
            d = sum(int(r["score_a"]) - int(r["score_b"]) for r in rows) / len(rows)
            return w, len(rows), d

        with ThreadPoolExecutor(args.jobs) as ex:
            res = list(ex.map(one, opps))
        table.append((name, extra, res))
        cells = "  ".join(f"{o.name} {100 * w / g:.0f}%" for o, (w, g, _) in zip(opps, res))
        tw, tg = sum(r[0] for r in res), sum(r[1] for r in res)
        print(f"  {name}: {cells}  計 {100 * tw / tg:.1f}% ({time.time() - t0:.0f}s)", flush=True)

    md = [f"# sweep: {args.name}", "",
          f"- 日時: {datetime.datetime.now():%Y-%m-%d %H:%M} / 所要 {time.time() - t0:.0f} 秒",
          f"- bot: `{os.path.relpath(base.src, simlib.REPO).replace(os.sep, '/')}`(写し: `bot.cpp`、ハッシュ {base.sha()})",
          f"- 条件: リーグ {args.league}、seed {args.seed}〜{args.seed + args.n - 1}、1相手 {2 * args.n} 試合"
          + ("、CodinGame 相当の計算量" if args.cg_compute else "、全計算量"), "",
          "| 設定 | 引数 | " + " | ".join(o.name for o in opps) + " | 合計 |",
          "|---|---|" + "---|" * len(opps) + "---|"]
    for name, extra, res in table:
        tw, tg = sum(r[0] for r in res), sum(r[1] for r in res)
        md.append(f"| {name} | `{extra or '-'}` | " +
                  " | ".join(f"{100 * w / g:.0f}% ({d:+.0f})" for w, g, d in res) + f" | {100 * tw / tg:.1f}% |")
    md += ["", "各欄は勝率(平均スコア差)。"]
    path = os.path.join(work, "summary.md")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(md) + "\n")
    print("\n".join(md))
    print(f"\n保存: {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
