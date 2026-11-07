"""実際の試合のログの盤面で、bot の 1ターンの応答時間を測る(時間切れの調査・時間を減らす段階の確認用)。

ログ(CodinGame のランキング戦・テストゲーム、シミュレーターのログ)を log_replay で最初から再生し、
自分の側(ログの「me」。無ければ座席 0)と同じ入力を、測る bot にも渡して、1ターンの時間を測る(bot の手は盤面に反映しない)。
bot には TIME_LOG=1 を引数で渡す(bot.cpp は書き換えない)ので、bot 自身が測った時間・評価の回数も並べる。

使い方(どのフォルダからでもよい。WSL でビルドして WSL の中で動かす):
    python tests/timing.py v7 --glob "battle_v7_917588851.log" --glob "battle_v7_917591058.log"
    python tests/timing.py current --glob "battle_v7_*.log" --limit 60 --cg-build
    python tests/timing.py v8 --glob "battle_v7_*.log" --cg-build --args "SEARCH_MS=30"

  --glob       メインの作業フォルダの logs/ の中のファイル名のパターン(複数可。既定 battle_v7_*.log)
  --limit N    ログを N 本まで(大きい順 = ターンの多い・ファイルの大きいものから)
  --cg-build   CodinGame と同じく最適化のフラグなしでビルドする(simlib.CG_FLAGS。手元の CPU は CodinGame より速いので、
               計算の量は合わないが、締め切りを守れているか(締め切りの後にどれだけ延びるか)を見るのに使う)
  --args       bot に渡す引数(例: "SEARCH_MS=30 TIME_SCALE=100")
  --jobs N     同時に再生するログの数(既定 4。多いと CPU が混んで時間が延びる)

結果: メインの作業フォルダの logs/timing/<bot>_<日時>.md と .csv(1ターン1行: ログ、ターン、外から測った ms、
bot が測った ms、ユニット、評価の回数)。表: ターンの数、外から測った ms の最大・99%点・平均、45ms / 50ms を超えたターンの数、
1ターン目の最大、遅いターンの上位。
"""

import argparse
import re
import csv
import datetime
import fnmatch
import io
import os
import sys
import time
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402


def replay(exe, shadow_cmd, paths, err_path):
    args = [exe, "--shadow", shadow_cmd, "--shadow-stderr", simlib.to_wsl(err_path)] + [simlib.to_wsl(p) for p in paths]
    r = simlib.wsl_run(args, timeout=7200)
    if r.returncode != 0:
        raise RuntimeError(f"log_replay が失敗した: {(r.stderr or '')[-1000:]}")
    rows = list(csv.DictReader(io.StringIO(r.stdout)))
    errs = defaultdict(list)  # (file, turn) -> 行
    if os.path.exists(err_path):
        with open(err_path, encoding="utf-8", errors="replace") as f:
            for line in f:
                parts = line.rstrip("\n").split("\t", 2)
                if len(parts) == 3:
                    errs[parts[0]].append(parts[2])
        os.remove(err_path)
    return rows, errs


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bot", help="v7 / current / path/to/bot.cpp")
    ap.add_argument("--name", default="")
    ap.add_argument("--glob", action="append", default=[])
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--cg-build", action="store_true")
    ap.add_argument("--args", default="")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--top", type=int, default=15)
    args = ap.parse_args()

    simlib.check_wsl()
    bot = simlib.resolve_bot(args.bot, args.name or None)
    if args.args:
        bot = simlib.Bot(bot.name, bot.src, (bot.args + " " + args.args).strip())
    if args.cg_build:
        bot = simlib.cg_build(bot)
    bot = simlib.time_log(bot)
    logs = simlib.logs_dir()
    pats = args.glob or ["battle_v7_*.log"]
    files = sorted({os.path.join(logs, f) for f in os.listdir(logs) for p in pats if fnmatch.fnmatch(f, p)})
    if not files:
        sys.exit(f"ログが無い: {pats}")
    files.sort(key=lambda p: -os.path.getsize(p))
    if args.limit:
        files = files[:args.limit]
    exe = simlib.build_tool("log_replay", os.path.join(simlib.TESTS, "log_replay.cpp"))
    cmd = bot.command()
    out_dir = simlib.logs_dir("timing")
    os.makedirs(out_dir, exist_ok=True)
    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    label = f"{bot.name}{'_cgb' if args.cg_build else ''}"
    print(f"timing: {label} 引数「{bot.args}」 ログ {len(files)} 本、同時 {args.jobs}")
    t0 = time.time()
    chunks = [files[i::args.jobs] for i in range(args.jobs) if files[i::args.jobs]]

    def one(i):
        return replay(exe, cmd, chunks[i], os.path.join(out_dir, f".err_{stamp}_{i}.tsv"))

    rows, errs = [], defaultdict(list)
    with ThreadPoolExecutor(len(chunks)) as ex:
        for r, e in ex.map(one, range(len(chunks))):
            rows += r
            for k, v in e.items():
                errs[k] += v

    # bot が測った時間(TIME_LOG)。出力の後に書くので、ターンの番号は行の中の「turn N」を使う
    own = {}
    for fname, lines in errs.items():
        for turn, ms, units, evals, line in simlib.parse_time_log("\n".join(lines)):
            own[(fname, turn)] = (ms, units, evals, line)
    turns = []
    for r in rows:
        if not r.get("shadow_ms"):
            continue
        fname = os.path.basename(r["file"])
        t = int(r["turn"])
        o = own.get((fname, t), (None, None, None, ""))
        m = re.search(r"over_us (-?\d+)", o[3])  # v8 以降: 締め切りからどれだけ過ぎて出力したか
        turns.append({"file": fname, "turn": t, "ms": float(r["shadow_ms"]), "own_ms": o[0],
                      "over_us": int(m.group(1)) if m else None, "units": r["units"],
                      "opp_units": r["opp_units"], "evals": o[2], "line": o[3]})
    if not turns:
        sys.exit("測れたターンが無い")
    later = sorted(x["ms"] for x in turns if x["turn"] > 1)
    first = [x["ms"] for x in turns if x["turn"] == 1]
    own_later = [x["own_ms"] for x in turns if x["turn"] > 1 and x["own_ms"] is not None]
    over = [x["over_us"] for x in turns if x["over_us"] is not None]

    def pct(v, p):
        return v[min(len(v) - 1, int(len(v) * p))] if v else 0

    csv_path = os.path.join(out_dir, f"{label}_{stamp}.csv")
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, ["file", "turn", "ms", "own_ms", "over_us", "units", "opp_units", "evals", "line"])
        w.writeheader()
        w.writerows(turns)
    md = [f"# 応答時間: {label}", "",
          f"- 日時: {datetime.datetime.now():%Y-%m-%d %H:%M} / 所要 {time.time() - t0:.0f} 秒 / ログ {len(files)} 本(同時 {args.jobs})",
          f"- bot: `{os.path.relpath(bot.src, simlib.REPO).replace(os.sep, '/')}` 引数「{bot.args}」"
          f" ビルド {'CodinGame と同じ(最適化のフラグなし)' if args.cg_build else '-O2'}",
          f"- ログ: {', '.join(pats)}", "",
          "| | 値 |", "|---|---|",
          f"| 2 ターン目以降のターン数 | {len(later)} |",
          f"| 外から測った ms: 最大 / 99.9% / 99% / 平均 | {later[-1]:.1f} / {pct(later, 0.999):.1f} / "
          f"{pct(later, 0.99):.1f} / {sum(later) / len(later):.1f} |" if later else "| - | - |",
          f"| 45ms を超えたターン / 50ms を超えたターン | {sum(x > 45 for x in later)} / {sum(x > 50 for x in later)} |",
          f"| 1 ターン目の最大 ms(制限 1000) | {max(first):.1f} |" if first else "| 1 ターン目 | - |",
          f"| bot が測った ms の最大(2 ターン目以降) | {max(own_later) if own_later else '-'} |",
          f"| 締め切りを過ぎた時間の最大(over_us、v8 以降) | {max(over) if over else '-'} µs |",
          f"| 外から測った ms - bot が測った ms の最大(bot の外の遅れ) | "
          f"{max((x['ms'] - x['own_ms'] for x in turns if x['turn'] > 1 and x['own_ms'] is not None), default=0):.1f} |",
          "", f"## 遅いターン(2 ターン目以降の上位 {args.top}。外から測った ms)", "",
          "| ログ | ターン | ms | bot が測った ms | ユニット 自分 / 相手 | 評価の回数 |", "|---|---|---|---|---|---|"]
    for x in sorted((x for x in turns if x["turn"] > 1), key=lambda x: -x["ms"])[:args.top]:
        md.append(f"| {x['file']} | {x['turn']} | {x['ms']:.1f} | {x['own_ms'] if x['own_ms'] is not None else '-'} | "
                  f"{x['units']} / {x['opp_units']} | {x['evals'] or '-'} |")
    md_path = os.path.join(out_dir, f"{label}_{stamp}.md")
    with open(md_path, "w", encoding="utf-8") as f:
        f.write("\n".join(md) + "\n")
    print("\n".join(md))
    print(f"\n保存: {md_path}\n      {csv_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
