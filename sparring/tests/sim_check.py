"""シミュレーター(simulator/build/sim.exe)で、C++ 版の練習相手と相手 bot を対戦させて確かめる。

使い方(ゲームのフォルダから。先に sim.exe・sparring.exe・bot_v1.exe をビルドしておく。sparring/README.md 参照):
    python sparring/tests/sim_check.py                         # 全種類 × v1(C++)、各3マップ×座席入れ替え
    python sparring/tests/sim_check.py --styles add_path,remove_path --league 3 -n 5
    python sparring/tests/sim_check.py --opponent simulator/build/bot.exe

各試合のログ(simulator/out/sparring/<style>/)から、練習相手の側のエラーを数える:
- 却下: Invalid / Task can't be applied / Unknown command / timeout など。0 でなければ問題
- リーグ外: Command not available in your league(10〜12 をリーグ 1〜2 で使った時は当然出る)
シミュレーターのコードには触れない。
"""

import argparse
import glob
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.dirname(os.path.dirname(HERE))
BUILD = os.path.join(GAME, "simulator", "build")
STYLES = ["no_spawn", "no_move", "wait", "spawn_spam", "rush", "surround", "defend",
          "scatter", "random", "attack_spam", "remove_path", "add_path"]
# 負けの理由として出るもの(コマンドの誤りではない)
LOSS = ("no units or triangles left", "can't score any more points", "is dominated")


def fix_cmd(cmd):
    """コマンドの先頭(実行ファイル)を Windows の区切り文字に直す。
    sim は先頭が "simulator/build/x.exe" のような / 区切りだと起動できないため。"""
    cmd = cmd.strip()
    if cmd.startswith('"'):
        end = cmd.index('"', 1)
        exe, rest = cmd[1:end], cmd[end + 1:]
    elif os.path.isfile(cmd):
        exe, rest = cmd, ""  # 空白を含むパスそのもの
    else:
        exe, _, rest = cmd.partition(" ")
        rest = " " + rest if rest else ""
    return f'"{os.path.normpath(exe)}"{rest}'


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
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("--sim", default=os.path.join(GAME, "simulator", "build", "sim.exe"))
    ap.add_argument("--bot", default=os.path.join(BUILD, "sparring.exe"), help="C++ 版の練習相手")
    ap.add_argument("--opponent", default=os.path.join(BUILD, "bot_v1.exe"))
    ap.add_argument("--styles", default=",".join(STYLES))
    ap.add_argument("--league", type=int, default=1)
    ap.add_argument("-n", type=int, default=3, help="マップ(seed)の数。座席を入れ替えて2試合ずつ")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out", default=os.path.join(GAME, "simulator", "out", "sparring"))
    args = ap.parse_args()

    problems = 0
    print(f"league={args.league} opponent={args.opponent}")
    for style in args.styles.split(","):
        log_dir = os.path.join(args.out, f"L{args.league}_{style}")
        os.makedirs(log_dir, exist_ok=True)
        for old in glob.glob(os.path.join(log_dir, "*.log")):
            os.remove(old)
        me = f'{fix_cmd(args.bot)} --style {style} --seed {args.seed}'
        cmd = [args.sim, "match", "--a", me, "--b", fix_cmd(args.opponent), "-n", str(args.n),
               "--seed", str(args.seed), "--league", str(args.league), "--log-dir", log_dir]
        res = subprocess.run(cmd, cwd=GAME, capture_output=True, text=True, encoding="utf-8", errors="replace")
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
