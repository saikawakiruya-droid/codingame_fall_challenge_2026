"""シミュレーターで、C++ 版の練習相手と相手 bot を対戦させ、練習相手が却下されるコマンドを出さないか確かめる。

シミュレーターと bot は WSL(Ubuntu の g++)でビルドし、WSL の中で動かす(tests/simlib.py。ビルドは自動)。
使い方(どのフォルダからでもよい):
    python sparring/tests/sim_check.py                         # 全種類 × v1(C++)、各3マップ×座席入れ替え
    python sparring/tests/sim_check.py --styles add_path,remove_path --league 3 -n 5
    python sparring/tests/sim_check.py --opponent current      # 相手: v2 / current / path.cpp / mimic_spawner など

各試合のログ(メインの作業フォルダの logs/sparring_check/L<リーグ>_<style>/)から、練習相手の側のエラーを数える:
- 却下: Invalid / Task can't be applied / Unknown command / timeout など。0 でなければ問題
- リーグ外: Command not available in your league(10〜12 をリーグ 1〜2 で使った時は当然出る)
シミュレーターのコードには触れない。
"""

import argparse
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), "tests"))
import simlib  # noqa: E402

STYLES = simlib.SPARRING
# 負けの理由として出るもの(コマンドの誤りではない)
LOSS = ("no units or triangles left", "can't score any more points", "is dominated")


def count_errors(log_path, player):
    rejected, not_available = [], 0
    last = None
    pat = re.compile(r"^\s*summary: \$(\d): (.*)$")
    with open(log_path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = pat.match(line)
            if not m or int(m.group(1)) != player:
                continue
            msg = m.group(2)
            if any(x in msg for x in LOSS):
                continue
            if "more errors of that type" in msg:
                # 同じ種類が4つ以上の時の「n more errors」は、直前のエラーと同じ種類
                k = int(msg.split()[0]) if msg.split()[0].isdigit() else 1
                if last == "na":
                    not_available += k
                else:
                    rejected.append(msg)
            elif "not available in your league" in msg:
                not_available += 1
                last = "na"
            else:
                rejected.append(msg)
                last = "rej"
    return rejected, not_available


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser()
    ap.add_argument("--opponent", default="v1", help="v1 / current / path.cpp / mimic_spawner など")
    ap.add_argument("--styles", default=",".join(STYLES))
    ap.add_argument("--league", type=int, default=1)
    ap.add_argument("-n", type=int, default=3, help="マップ(seed)の数。座席を入れ替えて2試合ずつ")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out", default="")
    args = ap.parse_args()
    args.out = args.out or simlib.logs_dir("sparring_check")
    simlib.check_wsl()
    sim = simlib.build_sim()
    opp = simlib.resolve_bot(args.opponent).command()
    sparring = simlib.resolve_bot("wait").command().split()[0]

    problems = 0
    print(f"league={args.league} opponent={args.opponent}")
    for style in args.styles.split(","):
        log_dir = os.path.join(args.out, f"L{args.league}_{style}")
        os.makedirs(log_dir, exist_ok=True)
        for old in glob.glob(os.path.join(log_dir, "*.log")):
            os.remove(old)
        me = f"{sparring} --style {style} --seed {args.seed}"
        cmd = [sim, "match", "--a", me, "--b", opp, "-n", str(args.n), "--quiet", "--threads", "1",  # 2以上は Linux で止まることがある(simlib.run_match)
               "--seed", str(args.seed), "--league", str(args.league), "--log-dir", simlib.to_wsl(log_dir)]
        res = simlib.wsl_run(cmd, cwd=simlib.cache_dir())
        out = res.stdout
        wins = re.search(r"A wins (\d+) \(([\d.]+)%\)\s+B wins (\d+)", out)
        maxms = re.search(r"max response ms: A (\d+)", out)
        turns = re.search(r"avg turns: ([\d.]+)", out)
        rejected, na, games = [], 0, 0
        for path in sorted(glob.glob(os.path.join(log_dir, "*.log"))):
            games += 1
            player = 0 if path.endswith("_AB.log") else 1  # AB は A(練習相手)が player 0
            r, n = count_errors(path, player)
            rejected += [f"{os.path.basename(path)}: {x}" for x in r]
            na += n
        w = f"{wins.group(1)}勝{wins.group(3)}敗" if wins else "?"
        print(f"{style:12s} 試合 {games:2d}  相手に {w:8s} 平均ターン {turns.group(1) if turns else '?':>6s}  "
              f"最大応答 {maxms.group(1) if maxms else '?':>4s}ms  却下 {len(rejected)}  リーグ外 {na}")
        if res.returncode != 0 or not wins or games == 0:
            print("    sim の出力:", out[-500:], res.stderr[-500:])
            problems += 1
        if rejected:
            problems += 1
            for x in rejected[:5]:
                print("    ", x)
    print("problems:", problems)
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
