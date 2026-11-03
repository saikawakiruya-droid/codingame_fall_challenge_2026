"""Checks the local simulator (see README.md in this folder).

Usage: python run_tests.py [--sim PATH] [--logs DIR] [--bot-cpp EXE] [--bot-py FILE] [--games N]

  1. engine unit tests (the referee's BoardTest, ported)      build/engine_tests(.exe)
  2. replay every CodinGame log in --logs: summary per frame and final scores must match exactly
  3. map generation: the seed of every log must give the same nodes / edges / units
  4. v1 C++ against v1 Python: games finish, and replaying our own log gives the same game
  5. league 3 random bots (ATTACK / ADD_PATH / REMOVE_PATH / errors): games finish and replay
Exit code 0 when everything passes. Nothing outside the build folder and a temporary folder is written.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SIM_DIR = os.path.dirname(HERE)
PROJECT = os.path.dirname(SIM_DIR)
EXE = ".exe" if os.name == "nt" else ""


def run(cmd, show=True):
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    out = p.stdout + p.stderr
    if show:
        print(out.rstrip())
    return p.returncode, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sim", default=os.path.join(SIM_DIR, "build", "sim" + EXE))
    ap.add_argument("--tests-exe", default=os.path.join(SIM_DIR, "build", "engine_tests" + EXE))
    ap.add_argument("--logs", default=os.path.join(PROJECT, "logs"))
    ap.add_argument("--bot-cpp", default=os.path.join(SIM_DIR, "build", "bot_v1" + EXE))
    ap.add_argument("--bot-py", default=os.path.join(PROJECT, "versions", "v1", "bot.py"))
    ap.add_argument("--games", type=int, default=3, help="seeds per bot test (each played in both seats)")
    args = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    py = f'"{sys.executable}"' if " " in sys.executable else sys.executable
    results = []

    def step(name, ok, note=""):
        results.append((name, ok, note))
        print(f"==> {'PASS' if ok else 'FAIL'} {name} {note}\n")

    if not os.path.exists(args.sim):
        print(f"simulator not found: {args.sim} (build it first, see ../README.md)")
        return 2

    # 1
    if os.path.exists(args.tests_exe):
        code, _ = run([args.tests_exe])
        step("engine unit tests", code == 0)
    else:
        step("engine unit tests", False, f"(not built: {args.tests_exe})")

    # 2, 3
    if os.path.isdir(args.logs) and os.listdir(args.logs):
        code, out = run([args.sim, "replay", args.logs], show=False)
        print("\n".join(l for l in out.splitlines() if not l.startswith("OK ")))
        step("replay of CodinGame logs", code == 0, out.strip().splitlines()[-1])
        code, out = run([args.sim, "findseed", args.logs], show=False)
        print("\n".join(l for l in out.splitlines() if not l.startswith("OK ")))
        step("map generation from seed", code == 0, out.strip().splitlines()[-1])
    else:
        step("replay of CodinGame logs", False, f"(no logs in {args.logs})")

    tmp = tempfile.mkdtemp(prefix="simtest_")
    try:
        # 4
        if os.path.exists(args.bot_cpp):
            bot_py = f'{py} "{args.bot_py}"'
            ok = True
            for i in range(args.games):
                for seat, (p0, p1) in enumerate([(args.bot_cpp, bot_py), (bot_py, args.bot_cpp)]):
                    log = os.path.join(tmp, f"v1_{i}_{seat}.log")
                    code, out = run([args.sim, "play", "--p0", p0, "--p1", p1, "--seed", str(1000 + i), "--log", log])
                    ok &= code == 0 and "error" not in out.lower() and "timeout" not in out
                    code, out = run([args.sim, "replay", log], show=False)
                    ok &= code == 0
                    if code:
                        print(out)
            step("v1 C++ vs v1 Python", ok)
        else:
            step("v1 C++ vs v1 Python", False, f"(bot not built: {args.bot_cpp})")

        # 5
        rnd = os.path.join(HERE, "random_bot.py")
        ok = True
        for i in range(args.games):
            log = os.path.join(tmp, f"random_{i}.log")
            code, out = run([args.sim, "play", "--league", "3", "--seed", str(2000 + i), "--log", log,
                             "--p0", f'{py} "{rnd}" {i}', "--p1", f'{py} "{rnd}" {i + 100}'])
            ok &= code == 0 and "timeout" not in out
            code, out = run([args.sim, "replay", "--league", "3", log], show=False)
            ok &= code == 0
            text = open(log, encoding="utf-8").read()
            for word in ("attacked", "added", "removed"):
                print(f"   {word}: {text.count(word)}")
            if code:
                print(out)
        step("league 3 random bots", ok)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print("summary:")
    for name, ok, note in results:
        print(f"  {'PASS' if ok else 'FAIL'}  {name} {note}")
    return 0 if all(ok for _, ok, _ in results) else 1


if __name__ == "__main__":
    sys.exit(main())
