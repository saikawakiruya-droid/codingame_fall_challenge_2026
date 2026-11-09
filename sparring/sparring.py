"""練習相手の bot の起動口。

使い方:
    python sparring/sparring.py --style spawn_spam
    python sparring/sparring.py --style random --seed 42
    python sparring/sparring.py --list      # 種類の一覧を表示

標準入出力で審判(やシミュレーター)とやりとりする。デバッグ表示は標準エラーへ。
"""

import argparse
import os
import random
import sys

# このファイルのあるフォルダから common / styles を読む(どこから起動しても動くように)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from common import run  # noqa: E402
from styles import STYLES  # noqa: E402


def main():
    p = argparse.ArgumentParser(description="偏った行動をとる練習相手の bot")
    p.add_argument("--style", default="wait", help="bot の種類(--list で一覧)")
    p.add_argument("--seed", type=int, default=0, help="random 用の乱数の種")
    p.add_argument("--list", action="store_true", help="種類の一覧を表示して終わる")
    args = p.parse_args()

    if args.list:
        for name, (_, desc) in STYLES.items():
            print(f"{name:12s} {desc}")
        return
    if args.style not in STYLES:
        print(f"unknown style: {args.style} (choices: {', '.join(STYLES)})", file=sys.stderr)
        sys.exit(2)

    func, _ = STYLES[args.style]
    ctx = {"rng": random.Random(args.seed), "seed": args.seed}
    run(func, ctx)


if __name__ == "__main__":
    main()
