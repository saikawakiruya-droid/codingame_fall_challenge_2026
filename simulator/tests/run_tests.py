"""Checks the local simulator (see README.md in this folder). Builds and runs in WSL (tests/simlib.py).

Usage (from any folder): python simulator/tests/run_tests.py [--logs DIR] [--games N] [--python-random]

  1. engine unit tests (the referee's BoardTest, ported)
  2. replay every CodinGame log in --logs (default: logs/ of the main working folder):
     summary per frame and final scores must match exactly
  3. map generation: the seed of every log must give the same nodes / edges / units
  4. v1 against v2 (both C++): games finish, and replaying our own log gives the same game
  5. league 3 sparring bots that use ATTACK / ADD_PATH / REMOVE_PATH (C++): games finish and replay
     --python-random adds the old random_bot.py games (every command, also wrong ones). Off by default:
     the match tests use C++ bots only
Exit code 0 when everything passes. Temporary logs go to a temporary folder that is removed at the end.
"""
import argparse
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SIM_DIR = os.path.dirname(HERE)
PROJECT = os.path.dirname(SIM_DIR)
sys.path.insert(0, os.path.join(PROJECT, "tests"))
import simlib  # noqa: E402


def run(cmd, show=True, cwd=None):
    r = simlib.wsl_run(cmd, cwd=cwd)
    out = (r.stdout or "") + (r.stderr or "")
    if show:
        print(out.rstrip())
    return r.returncode, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--logs", default="")
    ap.add_argument("--games", type=int, default=3, help="seeds per bot test (each played in both seats)")
    ap.add_argument("--python-random", action="store_true")
    args = ap.parse_args()
    simlib.utf8_stdout()
    simlib.check_wsl()
    logs = args.logs or simlib.logs_dir()
    results = []

    def step(name, ok, note=""):
        results.append((name, ok, note))
        print(f"==> {'PASS' if ok else 'FAIL'} {name} {note}\n")

    sim = simlib.build_sim()
    src = os.path.join(SIM_DIR, "src")
    tests_exe = simlib.build("engine_tests", os.path.join(HERE, "engine_tests.cpp"),
                             [os.path.join(src, f) for f in ("engine.cpp", "engine.hpp", "java_random.hpp")])

    # 1
    code, _ = run([tests_exe])
    step("engine unit tests", code == 0)

    # 2, 3
    if os.path.isdir(logs) and any(f.endswith(".log") for f in os.listdir(logs)):
        code, out = run([sim, "replay", simlib.to_wsl(logs)], show=False)
        print("\n".join(l for l in out.splitlines() if not l.startswith("OK ")))
        # JSON files that are not game logs (e.g. a battle index) are reported as ERROR and skipped
        bad = [l for l in out.splitlines() if l.startswith("FAIL")]
        skipped = [l for l in out.splitlines() if l.startswith("ERROR") and l.rstrip().endswith(".json")
                   or "no nodes/units" in l]
        step("replay of CodinGame logs", not bad and "OK " in out,
             out.strip().splitlines()[-1] + (f" ({len(skipped)} non-log JSON skipped)" if skipped else ""))
        code, out = run([sim, "findseed", simlib.to_wsl(logs)], show=False)
        print("\n".join(l for l in out.splitlines() if not l.startswith("OK ")))
        step("map generation from seed", code == 0, out.strip().splitlines()[-1])
    else:
        step("replay of CodinGame logs", False, f"(no logs in {logs})")

    tmp = tempfile.mkdtemp(prefix="simtest_")
    try:
        def play_and_replay(p0, p1, seed, league, name):
            log = os.path.join(tmp, name + ".log")
            code, out = run([sim, "play", "--p0", p0, "--p1", p1, "--seed", str(seed), "--league", str(league),
                             "--log", simlib.to_wsl(log)], cwd=simlib.cache_dir())
            ok = code == 0 and "timeout" not in out and "cannot start" not in out
            code, out = run([sim, "replay", "--league", str(league), simlib.to_wsl(log)], show=False)
            if code:
                print(out)
            return ok and code == 0, log

        # 4
        v1, v2 = simlib.resolve_bot("v1").command(), simlib.resolve_bot("v2").command()
        ok = True
        for i in range(args.games):
            for seat, (p0, p1) in enumerate([(v1, v2), (v2, v1)]):
                ok &= play_and_replay(p0, p1, 1000 + i, 1, f"v1v2_{i}_{seat}")[0]
        step("v1 vs v2 (C++)", ok)

        # 5
        ok = True
        styles = ["attack_spam", "remove_path", "add_path", "random"]
        for i in range(args.games):
            a = simlib.resolve_bot(styles[i % len(styles)]).command() + f" --seed {i}"
            b = simlib.resolve_bot(styles[(i + 1) % len(styles)]).command() + f" --seed {i + 100}"
            good, log = play_and_replay(a, b, 2000 + i, 3, f"l3_{i}")
            ok &= good
            text = open(log, encoding="utf-8").read() if os.path.exists(log) else ""
            print("   " + ", ".join(f"{w}: {text.count(w)}" for w in ("attacked", "added", "removed")))
        step("league 3 sparring bots (C++)", ok)

        if args.python_random:
            rnd = simlib.to_wsl(os.path.join(HERE, "random_bot.py"))
            ok = True
            for i in range(args.games):
                ok &= play_and_replay(f"python3 {rnd} {i}", f"python3 {rnd} {i + 100}", 3000 + i, 3, f"rnd_{i}")[0]
            step("league 3 random bots (Python)", ok)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print("summary:")
    for name, ok, note in results:
        print(f"  {'PASS' if ok else 'FAIL'}  {name} {note}")
    return 0 if all(ok for _, ok, _ in results) else 1


if __name__ == "__main__":
    sys.exit(main())
