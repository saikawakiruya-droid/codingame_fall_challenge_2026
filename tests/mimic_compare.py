"""まね bot の一致率: 上位プレイヤーとの実際のログを再生し、上位の番でまね bot にも同じ入力を渡して、出した手を比べる。
中身は sparring/tests/mimic_compare.cpp(WSL でビルドして WSL の中で動かす)。

使い方(どのフォルダからでもよい):
    python tests/mimic_compare.py mimic_spawner                                 # 既定: メインの作業フォルダの logs/ 全部
    python tests/mimic_compare.py mimic_banker --players Shymohn,orangebird --max-turn 20
    python tests/mimic_compare.py mimic_full_corner <ログ or フォルダ> ... [--dump out.csv]
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("style", help="mimic_spawner / mimic_banker / mimic_full_corner(ほかの bot の指定も可)")
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--players", default="")
    ap.add_argument("--max-turn", type=int, default=0)
    ap.add_argument("--dump", default="", help="持っている三角形ごとの CSV")
    args = ap.parse_args()
    simlib.check_wsl()
    exe = simlib.build_tool("mimic_compare", os.path.join(simlib.REPO, "sparring", "tests", "mimic_compare.cpp"))
    cmd = [exe, "--bot", simlib.resolve_bot(args.style).command()]
    if args.players:
        cmd += ["--players", args.players]
    if args.max_turn:
        cmd += ["--max-turn", str(args.max_turn)]
    if args.dump:
        cmd += ["--dump", simlib.to_wsl(args.dump)]
    cmd += [simlib.to_wsl(p) for p in (args.paths or [simlib.logs_dir()])]
    r = simlib.wsl_run(cmd)
    print(r.stdout.replace(simlib.cache_dir() + "/bin/", ""))
    if r.returncode:
        print(r.stderr[-2000:], file=sys.stderr)
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
