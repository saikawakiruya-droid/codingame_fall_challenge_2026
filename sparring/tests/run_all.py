"""全種類の練習相手を、全部のテスト用マップで mini_referee にかける。

使い方(ゲームのフォルダから):
    python sparring/tests/run_all.py                 # 相手は v1(versions/v1/bot.py)
    python sparring/tests/run_all.py --opponent "python bot.py" --league 3

確かめること: 落ちない / 審判に却下されるコマンドを出さない(リーグ外のコマンドは数えるだけ)/
応答時間。1つでも問題があれば終了コード 1。
"""

import argparse
import glob
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from mini_referee import play  # noqa: E402

SPARRING = os.path.join(os.path.dirname(HERE), "sparring.py")
STYLES = ["no_spawn", "no_move", "wait", "spawn_spam", "rush", "surround", "defend",
          "scatter", "random", "attack_spam", "remove_path", "add_path"]


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")  # Windows でも日本語を化けさせない
    ap = argparse.ArgumentParser()
    ap.add_argument("--opponent", default=f'"{sys.executable}" versions/v1/bot.py')
    ap.add_argument("--league", type=int, default=1)
    ap.add_argument("--turns", type=int, default=200)
    ap.add_argument("--styles", default=",".join(STYLES))
    ap.add_argument("--maps", default=os.path.join(HERE, "maps", "*.txt"))
    args = ap.parse_args()

    problems = 0
    maps = sorted(glob.glob(args.maps))
    print(f"league={args.league} opponent={args.opponent}")
    print(f"{'style':12s} {'map':22s} {'side':4s} {'score':>11s} {'end':28s} {'rej':>3s} {'n/a':>4s} {'ms':>6s}  accepted")
    for style in args.styles.split(","):
        for i, m in enumerate(maps):
            me = f'"{sys.executable}" "{SPARRING}" --style {style} --seed {i}'
            # 左右(プレイヤー0/1)を交互に入れ替える
            side = i % 2
            cmds = [me, args.opponent] if side == 0 else [args.opponent, me]
            r = play(m, cmds, args.league, args.turns)
            rej = len(r["errors"][side])
            crash = r["crash"][side]
            score = f"{r['score'][side]}-{r['score'][1 - side]}"
            print(f"{style:12s} {os.path.basename(m):22s} p{side:<3d} {score:>11s} {r['end'][:28]:28s} "
                  f"{rej:3d} {r['not_available'][side]:4d} {r['max_ms'][side]:6.1f}  {r['cmd_count'][side]}")
            serr = r["strategy_errors"][side]
            if serr:
                print(f"     strategy error x{serr}:", r["stderr"][side][-2:])
            if rej or crash or serr:
                problems += 1
                for e in r["errors"][side][:3]:
                    print("    ", e)
                if crash:
                    print("     crash:", crash, r["stderr"][side])
    print("problems:", problems)
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
