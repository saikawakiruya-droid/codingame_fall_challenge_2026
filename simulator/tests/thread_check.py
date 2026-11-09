"""Checks that `sim match --threads T` (T >= 2) finishes and gives the same games as `--threads 1`.
Builds and runs in WSL (tests/simlib.py).

Usage: python simulator/tests/thread_check.py [--a v1] [--b v2] [-n 200] [--seed 1] [--league 1]
                                              [--threads 8] [--timeout-sec 900]

  - runs `sim match -n N --seed S` once with --threads 1 and once with --threads T (same seeds, both seats)
  - each run must end within --timeout-sec (a hang means pipes leaked between games)
  - every game must give the same scores / winner / ending / turns (max_ms is not compared)
  - prints the time of both runs
Use deterministic bots (v1, v2, sparring bots). Bots that search until a deadline (v3 and later) may differ
between the two runs because of timing, not because of the simulator.
The CSV files go to a temporary folder that is removed at the end. Exit code 0 when everything matches.
"""
import argparse
import csv
import os
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(PROJECT, "tests"))
import simlib  # noqa: E402

KEYS = ["seed", "a_seat", "score_a", "score_b", "winner", "end", "loser", "turns", "frames"]


def run_sim(sim, a, b, n, seed, league, threads, csv_path, timeout):
    args = [sim, "match", "--a", a, "--b", b, "-n", str(n), "--seed", str(seed), "--league", str(league),
            "--threads", str(threads), "--csv", simlib.to_wsl(csv_path), "--quiet"]
    t0 = time.time()
    try:
        r = simlib.wsl_run(args, cwd=simlib.cache_dir(), timeout=timeout)
    except subprocess.TimeoutExpired:
        return None, time.time() - t0, f"did not finish in {timeout}s"
    secs = time.time() - t0
    errors = [l for l in (r.stderr or "").splitlines() if l.startswith("error:")]
    rows = []
    if os.path.exists(csv_path):
        with open(csv_path, encoding="utf-8") as f:
            rows = list(csv.DictReader(f))
    note = (r.stdout or "").strip().splitlines()
    return rows, secs, ("; ".join(errors[:3]) if errors else (note[2] if len(note) > 2 else ""))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--a", default="v1")
    ap.add_argument("--b", default="v2")
    ap.add_argument("-n", type=int, default=200, help="seeds (each played in both seats)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--league", type=int, default=1)
    ap.add_argument("--threads", type=int, default=8)
    ap.add_argument("--timeout-sec", type=int, default=900)
    args = ap.parse_args()
    simlib.utf8_stdout()
    simlib.check_wsl()

    sim = simlib.build_sim()
    a, b = simlib.resolve_bot(args.a).command(), simlib.resolve_bot(args.b).command()
    tmp = tempfile.mkdtemp(prefix="threadcheck_")
    try:
        res = {}
        for t in (1, args.threads):
            rows, secs, note = run_sim(sim, a, b, args.n, args.seed, args.league, t,
                                       os.path.join(tmp, f"t{t}.csv"), args.timeout_sec)
            res[t] = rows
            got = "-" if rows is None else len(rows)
            print(f"--threads {t}: {got} / {2 * args.n} games, {secs:.1f}s  {note}", flush=True)
        ok = True
        r1, rt = res[1], res[args.threads]
        if r1 is None or rt is None or len(r1) != 2 * args.n or len(rt) != 2 * args.n:
            ok = False
            print("FAIL: a run did not finish or games are missing")
        else:
            diff = [(x, y) for x, y in zip(r1, rt) if [x[k] for k in KEYS] != [y[k] for k in KEYS]]
            for x, y in diff[:5]:
                print("  differs:", {k: x[k] for k in KEYS}, "vs", {k: y[k] for k in KEYS})
            if diff:
                ok = False
                print(f"FAIL: {len(diff)} games differ")
            else:
                wins = sum(r["winner"] == "A" for r in r1)
                print(f"same results in all {len(r1)} games (A wins {wins})")
        print("PASS" if ok else "FAIL")
        return 0 if ok else 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
