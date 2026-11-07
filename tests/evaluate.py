"""標準の評価: 1つの bot を、決まった相手・seed・試合数・リーグで対戦させ、表にして保存する。

使い方(どのフォルダからでもよい。シミュレーターと bot は WSL でビルドして WSL の中で動かす):
    python tests/evaluate.py v3                      # versions/v3/bot.cpp
    python tests/evaluate.py current                 # 作業中の bot.cpp
    python tests/evaluate.py path/to/bot.cpp --name v4_try1
    python tests/evaluate.py v3 --league 1 -n 20     # リーグ・seed の数を変える
    python tests/evaluate.py v3 --extra all          # 練習相手 12 種類も足す(--extra rush,surround でも可)
    python tests/evaluate.py v5 --league 3 --cg-compute --gold   # Gold の条件: Gold 型まね bot 3種類を足し、CodinGame 相当の計算量
    python tests/evaluate.py v3 --versions prev      # 前のバージョンは直前の1つだけ(既定 all、none で無し)

標準の条件(STANDARD。変えると「同じ条件の過去の結果」と比べられなくなるので、変える時は README に書く):
    相手     まね bot 3種類(mimic_spawner / mimic_banker / mimic_full_corner)、spawn_spam、versions/ の全バージョン(自分を除く)
    リーグ   2(Silver: MOVE・SPAWN・ATTACK)
    seed     1 から 50 個。座席を入れ替えて 1相手 100 試合
    制限時間 sim の既定(1ターン目 5000ms、以降 1000ms)。--cg-time で CodinGame と同じ 1000 / 50ms

結果(メインの作業フォルダの reports/eval/。worktree から実行しても消えない):
    <bot>_L<リーグ>_s<seed>n<数>_<日時>.md    表(勝率、平均スコア差、終わり方の内訳、負けた seed)
    <bot>_L<リーグ>_s<seed>n<数>_<日時>.csv   1試合1行(相手、seed、座席、スコア、終わり方、ターン、応答時間)
    history.csv                                 全実行の相手ごとの1行(同じ条件の過去の結果と比べる元)
--save-logs で全試合のログを logs/eval/<実行名>/<相手>/ に残す。
--time-log で、評価する bot に引数 TIME_LOG=1 を渡し(bot.cpp は書き換えない)、ログと標準エラーを残して、
1ターンの時間(bot が測った ms・締め切りを過ぎた時間 over_us)をレポートの最後にまとめる。
"""

import argparse
import csv
import glob
import re
import datetime
import os
import sys
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402

STANDARD = {"league": 2, "seed": 1, "n": 50, "opponents": simlib.MIMIC + ["spawn_spam"]}
HISTORY_FIELDS = ["date", "bot", "bot_sha", "condition", "league", "seed", "n", "time_limit", "opponent",
                  "opponent_sha", "games", "wins", "losses", "draws", "win_rate", "avg_diff", "avg_turns",
                  "max_ms", "report"]


def opponents(args, me):
    if args.only:  # 試作の途中の確認用(標準の条件ではない)
        return [simlib.resolve_bot(x) for x in args.only.split(",") if x]
    names = list(STANDARD["opponents"])
    vs = simlib.versions()
    if me.name in vs:
        prev = [v for v in vs if int(v[1:]) < int(me.name[1:])]
    else:
        prev = vs
    if args.versions == "all":
        names += [v for v in prev if v != me.name]
    elif args.versions == "prev" and prev:
        names.append(prev[-1])
    if args.gold:
        names += [x for x in simlib.MIMIC_GOLD if x not in names]
    if args.extra:
        extra = simlib.SPARRING if args.extra == "all" else [x for x in args.extra.split(",") if x]
        names += [x for x in extra if x not in names]
    names += [x for x in args.add if x not in names]
    return [simlib.resolve_bot(x) for x in names]


def summarize(name, rows):
    g = len(rows)
    w = sum(r["winner"] == "A" for r in rows)
    l = sum(r["winner"] == "B" for r in rows)
    diff = sum(int(r["score_a"]) - int(r["score_b"]) for r in rows) / g
    turns = sum(int(r["turns"]) for r in rows) / g
    ends = Counter(simlib.end_kind(r) for r in rows)
    lost = sorted({int(r["seed"]) for r in rows if r["winner"] != "A"})
    seat = [sum(r["winner"] == "A" for r in rows if r["a_seat"] == s) for s in ("0", "1")]
    return {"opponent": name, "games": g, "wins": w, "losses": l, "draws": g - w - l, "win_rate": w / g,
            "avg_diff": diff, "avg_turns": turns, "max_ms": max(int(r["max_ms_a"]) for r in rows),
            "ends": ends, "lost_seeds": lost, "seat": seat}


def read_history(path):
    if not os.path.exists(path):
        return []
    with open(path, encoding="utf-8") as f:
        return list(csv.DictReader(f))


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bot", help="v3 / current / path/to/bot.cpp")
    ap.add_argument("--name", help="表に出す名前(既定: バージョン名かファイル名)")
    ap.add_argument("--league", type=int, default=STANDARD["league"])
    ap.add_argument("--seed", type=int, default=STANDARD["seed"])
    ap.add_argument("-n", type=int, default=STANDARD["n"], help="seed の数(1相手 2n 試合)")
    ap.add_argument("--versions", choices=["all", "prev", "none"], default="all")
    ap.add_argument("--gold", action="store_true",
                    help="Gold 型のまね bot 3種類(simlib.MIMIC_GOLD)を足す。--league 3 --cg-compute と一緒に使う")
    ap.add_argument("--extra", default="", help="練習相手を足す: all か コンマ区切りの種類")
    ap.add_argument("--only", default="", help="相手をこれだけにする(コンマ区切り。標準の条件ではない。試作の確認用)")
    ap.add_argument("--add", action="append", default=[], help="相手を足す(v1 / path.cpp / 名前=path.cpp)")
    ap.add_argument("--cg-time", action="store_true", help="CodinGame と同じ制限時間(1000 / 50ms)")
    ap.add_argument("--cg-compute", action="store_true",
                    help="自分と相手の bot を CodinGame 相当の計算量にする(simlib.cg_compute。手元は CodinGame の約 8〜17 倍速い)")
    ap.add_argument("--jobs", type=int, default=3, help="同時に回す相手の数")
    ap.add_argument("--threads", type=int, default=0, help="1相手の sim match のスレッド数(既定: コア数 / jobs)")
    ap.add_argument("--save-logs", action="store_true")
    ap.add_argument("--stderr", action="store_true", help="--save-logs のログに bot の標準エラーも入れる")
    ap.add_argument("--out", default="", help="結果の置き場所(既定: メインの作業フォルダの reports/eval)")
    ap.add_argument("--time-log", action="store_true",
                    help="評価する bot に TIME_LOG=1 を渡し(ファイルは変えない)、1ターンの時間をレポートにまとめる")
    args = ap.parse_args()
    if args.time_log:
        args.save_logs = args.stderr = True

    simlib.check_wsl()
    me = simlib.resolve_bot(args.bot, args.name)
    opps = opponents(args, me)
    if not opps:
        sys.exit("相手がいない")
    if args.time_log:
        me = simlib.time_log(me)
    if args.cg_compute:
        me = simlib.cg_compute(me)
        opps = [simlib.cg_compute(o) for o in opps]
    threads = args.threads or max(1, (os.cpu_count() or 4) // args.jobs)
    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    cond = f"L{args.league}_s{args.seed}n{args.n}" + ("_cg" if args.cg_time else "") + ("_cgc" if args.cg_compute else "")
    run = f"{me.name}_{cond}_{stamp}"
    out = args.out or simlib.reports_dir("eval")
    os.makedirs(out, exist_ok=True)
    work = simlib.logs_dir("eval", run)
    standard = (args.league, args.seed, args.n) == (STANDARD["league"], STANDARD["seed"], STANDARD["n"]) \
        and not args.cg_time and not args.only and not args.cg_compute

    t0 = time.time()
    print(f"評価: {me.name}({os.path.relpath(me.src, simlib.REPO)})  条件 {cond}  相手 {len(opps)}")
    sim = simlib.build_sim()
    me_cmd = me.command()
    for o in opps:
        o.command()

    def one(o):
        logd = os.path.join(work, o.name) if args.save_logs else None
        rows = simlib.run_match(sim, me_cmd, o.command(), args.n, args.seed, args.league,
                                os.path.join(work, f"{o.name}.csv"), threads, logd, "cg" if args.cg_time else None,
                                with_stderr=args.stderr)
        print(f"  {o.name}: {sum(r['winner'] == 'A' for r in rows)}勝 / {len(rows)}試合 ({time.time() - t0:.0f}s)",
              flush=True)
        return o, rows

    results = []
    with ThreadPoolExecutor(args.jobs) as ex:
        for o, rows in ex.map(one, opps):
            results.append((o, rows))
    secs = time.time() - t0

    # 1試合1行の CSV
    csv_path = os.path.join(out, run + ".csv")
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        wr = csv.writer(f)
        wr.writerow(["bot", "opponent"] + simlib.CSV_FIELDS)
        for o, rows in results:
            for r in rows:
                wr.writerow([me.name, o.name] + [r[k] for k in simlib.CSV_FIELDS])

    sums = [summarize(o.name, rows) for o, rows in results]
    hist_path = os.path.join(out, "history.csv")
    past = [h for h in read_history(hist_path) if h["condition"] == cond]
    tl = "cg 1000/50ms" if args.cg_time else "sim 既定 5000/1000ms"

    md = [f"# 標準評価: {me.name}", "",
          f"- 日時: {datetime.datetime.now():%Y-%m-%d %H:%M} / 所要 {secs:.0f} 秒(WSL、{args.jobs} 相手同時 × {threads} スレッド)",
          f"- bot: `{os.path.relpath(me.src, simlib.REPO).replace(os.sep, '/')}`(ソースのハッシュ {me.sha()})",
          f"- 条件: `{cond}` = リーグ {args.league}、seed {args.seed}〜{args.seed + args.n - 1}、座席入れ替えで 1相手 {2 * args.n} 試合、"
          f"制限時間 {tl}" + ("(標準の条件)" if standard else "(標準と違う条件)"),
          f"- 1試合1行: `{os.path.basename(csv_path)}`", "",
          "| 相手 | 勝 | 敗 | 分 | 勝率 | 座席0 / 1 の勝ち | 平均スコア差 | 平均ターン | 最大応答 ms | 終わり方 | 負け・引き分けの seed |",
          "|---|---|---|---|---|---|---|---|---|---|---|"]
    tot = Counter()
    for s in sums:
        ends = "、".join(f"{k} {v}" for k, v in s["ends"].most_common())
        seeds = ", ".join(map(str, s["lost_seeds"][:12])) + (" …" if len(s["lost_seeds"]) > 12 else "")
        md.append(f"| {s['opponent']} | {s['wins']} | {s['losses']} | {s['draws']} | {100 * s['win_rate']:.1f}% | "
                  f"{s['seat'][0]} / {s['seat'][1]} | {s['avg_diff']:.1f} | {s['avg_turns']:.1f} | {s['max_ms']} | "
                  f"{ends} | {seeds or '-'} |")
        tot.update({"g": s["games"], "w": s["wins"], "l": s["losses"]})
    md.append(f"| **合計** | {tot['w']} | {tot['l']} | {tot['g'] - tot['w'] - tot['l']} | "
              f"{100 * tot['w'] / tot['g']:.1f}% | | | | | | |")
    md += ["", "平均スコア差は「自分 - 相手」(負けて消えた側は -1 点)。最大応答 ms は評価した bot のもの(並列実行での実時間)。", ""]

    md += ["## 同じ条件の過去の結果", ""]
    if past:
        md += ["| 日時 | bot | 相手 | 勝率 | 平均スコア差 | 平均ターン |", "|---|---|---|---|---|---|"]
        for h in past[-60:]:
            md.append(f"| {h['date']} | {h['bot']} | {h['opponent']} | {100 * float(h['win_rate']):.1f}% | "
                      f"{float(h['avg_diff']):.1f} | {float(h['avg_turns']):.1f} |")
    else:
        md.append("(まだ無い)")
    if args.time_log:
        md += ["", "## 1ターンの時間(TIME_LOG。bot が測った値)", "",
               "| 相手 | ターン数 | 1ターン目の最大 ms | 2ターン目以降の最大 ms | 締め切りを過ぎた最大 µs(v8 以降) | 遅いターン |",
               "|---|---|---|---|---|---|"]
        for o, _ in results:
            tlog = []  # (tl は上の制限時間の文字列なので別の名前)
            for p in glob.glob(os.path.join(work, o.name, "*.log")):
                with open(p, encoding="utf-8", errors="replace") as f:
                    tlog += [(os.path.basename(p),) + x for x in simlib.parse_time_log(f.read())]
            later = [x for x in tlog if x[1] > 1]
            first = [x[2] for x in tlog if x[1] == 1]
            over = [int(m.group(1)) for x in later for m in [re.search(r"over_us (-?\d+)", x[5])] if m]
            w = max(later, key=lambda x: x[2]) if later else None
            md.append(f"| {o.name} | {len(tlog)} | {max(first) if first else '-'} | {w[2] if w else '-'} | "
                      f"{max(over) if over else '-'} | {f'{w[0]} ターン {w[1]}' if w else '-'} |")
    md_path = os.path.join(out, run + ".md")
    with open(md_path, "w", encoding="utf-8") as f:
        f.write("\n".join(md) + "\n")

    new = not os.path.exists(hist_path)
    with open(hist_path, "a", encoding="utf-8", newline="") as f:
        wr = csv.DictWriter(f, HISTORY_FIELDS)
        if new:
            wr.writeheader()
        for (o, _), s in zip(results, sums):
            wr.writerow({"date": f"{datetime.datetime.now():%Y-%m-%d %H:%M}", "bot": me.name, "bot_sha": me.sha(),
                         "condition": cond, "league": args.league, "seed": args.seed, "n": args.n, "time_limit": tl,
                         "opponent": s["opponent"], "opponent_sha": o.sha(), "games": s["games"], "wins": s["wins"],
                         "losses": s["losses"], "draws": s["draws"], "win_rate": f"{s['win_rate']:.4f}",
                         "avg_diff": f"{s['avg_diff']:.2f}", "avg_turns": f"{s['avg_turns']:.1f}",
                         "max_ms": s["max_ms"], "report": os.path.basename(md_path)})
    print("\n".join(md[:len(sums) + 10]))
    print(f"\n保存: {md_path}\n      {csv_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
