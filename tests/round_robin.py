"""全 bot の総当たり対戦(sim match を呼ぶだけ。シミュレーターや bot のコードは変えない)。

シミュレーターと bot は WSL(Ubuntu の g++)でビルドし、WSL の中で動かす(tests/simlib.py)。
どのフォルダから実行してもよい。ビルドは自動(ソースが変わらなければ作り直さない)。

使い方:
    python tests/round_robin.py                      # 既定: リーグ1、seed 1〜20、全 17 bot(v1・v2・まね bot 3・練習相手 12)
    python tests/round_robin.py --league 2 -n 10 --seed 1
    python tests/round_robin.py --only v1,v2,mimic_spawner     # 一部だけ
    python tests/round_robin.py --add v3                       # bot を足す(v3 / current / path.cpp / 名前=path.cpp)
    python tests/round_robin.py --summarize-only               # 既存の CSV から表だけ作り直す

出力(--out、既定: メインの作業フォルダの logs/round_robin/L<リーグ>_s<seed>n<数>/):
    <A>__<B>.csv   1組ぶんの 1試合1行の CSV(既に有れば飛ばす。--force で作り直し)
    summary.md     勝率の表・順位表・終わり方の内訳(標準出力にも出す)
座席は sim match が入れ替える(seed ごとに 2試合)ので、1組 = 2N 試合。
"""

import argparse
import csv
import itertools
import os
import sys
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402

# ---- 設定: bot の一覧(名前 -> simlib.resolve_bot に渡す指定) ----
SPAR = simlib.SPARRING
MIMIC = simlib.MIMIC
BOTS = {"v1": "v1", "v2": "v2"}
BOTS.update({m: m for m in MIMIC})
BOTS.update({s: s for s in SPAR})
# リーグ1では却下されて同じ動きになる bot(表に注記する)
SAME_IN_L1 = ["attack_spam", "remove_path", "add_path"]


def run_pair(a, b, args, outdir):
    path = os.path.join(outdir, f"{a}__{b}.csv")
    if os.path.exists(path) and not args.force:
        return path
    simlib.run_match(args.sim, args.bots[a].command(), args.bots[b].command(), args.n, args.seed, args.league,
                     path, args.threads, None, "cg" if args.cg_time else None)
    return path


def load(outdir, names):
    """(a, b) -> 行のリスト。winner は a 側が 'A'、b 側が 'B'。"""
    res = {}
    for a, b in itertools.combinations(names, 2):
        p = os.path.join(outdir, f"{a}__{b}.csv")
        if os.path.exists(p):
            with open(p, encoding="utf-8") as f:
                res[(a, b)] = list(csv.DictReader(f))
    return res


def end_kind(end):
    e = end.lower()
    if "dominated" in e:
        return "80%支配"
    if "no units or triangles" in e:
        return "全滅"
    if "score any more" in e:
        return "得点不能"
    if "turn limit" in e:
        return "200ターン"
    return "その他(" + end + ")"


def summarize(res, names, args):
    w = {}  # (x, y) -> [x の勝ち, y の勝ち, 引き分け]
    for (a, b), rows in res.items():
        wa = sum(r["winner"] == "A" for r in rows)
        wb = sum(r["winner"] == "B" for r in rows)
        d = len(rows) - wa - wb
        w[(a, b)] = [wa, wb, d]
        w[(b, a)] = [wb, wa, d]
    out = []
    games = 2 * args.n
    out.append(f"リーグ {args.league}、seed {args.seed}〜{args.seed + args.n - 1}、1組 {games} 試合(座席入れ替え込み)\n")
    out.append("### 勝率表(行 = bot、列 = 相手。行の bot の勝率 %。引き分けは勝ちに数えない)\n")
    out.append("| bot | " + " | ".join(names) + " |")
    out.append("|---|" + "---|" * len(names))
    for x in names:
        cells = []
        for y in names:
            if x == y:
                cells.append("-")
            elif (x, y) in w:
                cells.append(f"{100 * w[(x, y)][0] / games:.0f}")
            else:
                cells.append("?")
        out.append(f"| {x} | " + " | ".join(cells) + " |")
    draws = [(x, y, w[(x, y)][2]) for (x, y) in w if x < y and w[(x, y)][2]]
    out.append("\n引き分け: " + (", ".join(f"{x}-{y} {d}試合" for x, y, d in draws) if draws else "なし") + "\n")
    stat = []
    for x in names:
        tw = tl = td = beat = 0
        for y in names:
            if x != y and (x, y) in w:
                tw += w[(x, y)][0]
                tl += w[(x, y)][1]
                td += w[(x, y)][2]
                if w[(x, y)][0] > w[(x, y)][1]:
                    beat += 1
        tot = tw + tl + td
        stat.append((tw / tot if tot else 0, x, tw, tl, td, beat))
    stat.sort(reverse=True)
    out.append("### 順位表(総勝率の高い順)\n")
    out.append(f"| 順位 | bot | 勝 | 敗 | 分 | 総勝率 | 勝ち越した相手(全{len(names) - 1}中) |")
    out.append("|---|---|---|---|---|---|---|")
    for i, (r, x, tw, tl, td, beat) in enumerate(stat, 1):
        out.append(f"| {i} | {x} | {tw} | {tl} | {td} | {100 * r:.1f}% | {beat} |")
    ends = Counter()
    turns = []
    for rows in res.values():
        for r in rows:
            ends[end_kind(r["end"])] += 1
            turns.append(int(r["turns"]))
    tot = sum(ends.values())
    out.append("\n### 終わり方の内訳(全試合)\n")
    out.append("| 終わり方 | 試合数 | 割合 |")
    out.append("|---|---|---|")
    for k, v in ends.most_common():
        out.append(f"| {k} | {v} | {100 * v / tot:.1f}% |")
    if turns:
        mx = max(max(int(r["max_ms_a"]), int(r["max_ms_b"])) for rows in res.values() for r in rows)
        out.append(f"\n平均ターン数 {sum(turns) / len(turns):.1f}、最大応答時間 {mx} ms")
    if args.league == 1:
        out.append("\n注: リーグ1では " + "・".join(SAME_IN_L1) + " は ATTACK/ADD_PATH/REMOVE_PATH が却下され、同じ動きになる。")
    return "\n".join(out)


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser()
    ap.add_argument("--league", type=int, default=1)
    ap.add_argument("-n", type=int, default=20, help="seed の数(1組 2n 試合)")
    ap.add_argument("--seed", type=int, default=1, help="最初の seed")
    ap.add_argument("--only", default="", help="bot 名をコンマ区切りで絞る")
    ap.add_argument("--add", action="append", default=[], help="v3 / current / path.cpp / 名前=path.cpp(複数可)")
    ap.add_argument("--cg-time", action="store_true", help="CodinGame と同じ制限時間(1000 / 50ms)")
    ap.add_argument("--jobs", type=int, default=4, help="同時に回す組の数")
    ap.add_argument("--threads", type=int, default=4, help="sim match の --threads")
    ap.add_argument("--out", default="")
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--summarize-only", action="store_true")
    args = ap.parse_args()
    specs = dict(BOTS)
    for a in args.add:
        bot = simlib.resolve_bot(a)
        specs[bot.name] = a
    names = [x for x in args.only.split(",") if x] or list(specs)
    for x in names:
        if x not in specs:
            sys.exit(f"unknown bot: {x}")
    cond = f"L{args.league}_s{args.seed}n{args.n}" + ("_cg" if args.cg_time else "")
    outdir = args.out or simlib.logs_dir("round_robin", cond)
    os.makedirs(outdir, exist_ok=True)
    pairs = list(itertools.combinations(names, 2))
    t0 = time.time()
    if not args.summarize_only:
        simlib.check_wsl()
        args.sim = simlib.build_sim()
        args.bots = {x: simlib.resolve_bot(specs[x], x) for x in names}
        for x in names:
            args.bots[x].command()  # 先にビルドしておく
        print(f"ビルド済み ({time.time() - t0:.0f}s)。{len(pairs)} 組 × {2 * args.n} 試合", flush=True)
        with ThreadPoolExecutor(args.jobs) as ex:
            futs = [ex.submit(run_pair, a, b, args, outdir) for a, b in pairs]
            for i, f in enumerate(futs, 1):
                f.result()
                print(f"[{i}/{len(pairs)}] {pairs[i - 1][0]} vs {pairs[i - 1][1]} ({time.time() - t0:.0f}s)", flush=True)
        print(f"所要時間 {time.time() - t0:.0f} 秒")
    text = summarize(load(outdir, names), names, args)
    with open(os.path.join(outdir, "summary.md"), "w", encoding="utf-8") as f:
        f.write(text + "\n")
    print(text)


if __name__ == "__main__":
    main()
