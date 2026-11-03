"""Run test games of bot.cpp (or bot.py) on CodinGame and print the result.

Usage: python run_test.py [count] [opponent] [cpp|py] [seed]
  (default: 1 game, "default" opponent, cpp)
The API token is read from ~/.config/codingame/token (never stored here).
Logs are saved in logs/ (git-ignored).
"""
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

API = "https://www.codingame.com/api/v1"
CHALLENGE = "fall-challenge-2026"
HERE = os.path.dirname(os.path.abspath(__file__))
TOKEN = open(os.path.expanduser("~/.config/codingame/token")).read().strip()


def call(method, url, body=None):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(url, data=data, method=method, headers={
        "Authorization": f"Bearer {TOKEN}", "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            return json.loads(r.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        return json.loads(e.read().decode("utf-8"))


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    opponent = sys.argv[2] if len(sys.argv) > 2 else "default"
    lang = sys.argv[3] if len(sys.argv) > 3 else "cpp"
    seed = sys.argv[4] if len(sys.argv) > 4 else None
    language, filename = {"cpp": ("C++", "bot.cpp"), "py": ("Python3", "bot.py")}[lang]
    code = open(os.path.join(HERE, filename), encoding="utf-8").read()
    os.makedirs(os.path.join(HERE, "logs"), exist_ok=True)
    wins = 0
    for i in range(count):
        d = call("POST", f"{API}/challenges/{CHALLENGE}/test-games?wait=30",
                 dict({"language": language, "code": code, "opponents": [opponent]},
                      **({"game_options": f"seed={seed}"} if seed else {})))
        while d.get("status") not in ("done", "failed") and d.get("test_game_id"):
            d = call("GET", f"{API}/test-games/{d['test_game_id']}?wait=30&format=json")
        if d.get("status") != "done":
            print("failed:", d.get("hint") or d)
            time.sleep(d.get("retry_after_seconds", 0))
            continue
        log = d.get("log", "")
        gid = d.get("test_game_id")
        with open(os.path.join(HERE, "logs", f"test_{gid}_{lang}.log"), "w", encoding="utf-8") as f:
            f.write(log)
        scores = re.search(r"scores: (.*)", log)
        errors = sorted({l.strip() for l in log.splitlines()
                         if re.search(r"error|Unknown command|can't be applied|not available|timeout", l, re.I)})
        won = re.search(r"ranking \(agent indexes, winner first\): 0", log) is not None
        wins += won
        print(f"game {gid}: {'WIN ' if won else 'LOSS'} {scores.group(1) if scores else '?'}")
        for e in errors[:5]:
            print("   ", e)
        left = d.get("limits", {}).get("test_games", {})
        if left:
            print(f"    test games left: {left.get('remaining')} ({left.get('name')})")
    print(f"{wins}/{count} wins")


if __name__ == "__main__":
    main()
