"""One-off: save the ranking-battle logs of our submissions to logs/battle_<name>_<game_id>.log
and a list of opponents/results to logs/battles_index.json.
Usage: python tools/fetch_battles.py   (token is read from ~/.config/codingame/token, never printed)
Logs go to the main checkout's logs/ (also when run from a worktree; tests/simlib.py finds it).
"""
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

API = "https://www.codingame.com/api/v1"
CH = "fall-challenge-2026"
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tests"))
import simlib  # noqa: E402

LOGS = simlib.logs_dir()
TOKEN = open(os.path.expanduser("~/.config/codingame/token")).read().strip()
SUBS = {41619941: "v1", 41621013: "v2", 41638633: "v3", 41639047: "v4", 41644556: "v5", 41652383: "v7", 41664637: "v8", 41672613: "v10"}


def get(url):
    while True:
        req = urllib.request.Request(url, headers={"Authorization": f"Bearer {TOKEN}"})
        try:
            with urllib.request.urlopen(req, timeout=60) as r:
                remaining = None
                for part in (r.headers.get("ratelimit") or "").split(","):
                    if "requests_1m" in part and "r=" in part:
                        remaining = int(part.split("r=")[1].split(";")[0])
                body = r.read().decode("utf-8")
                if remaining is not None and remaining < 5:
                    time.sleep(10)
                return body
        except urllib.error.HTTPError as e:
            if e.code == 429:
                time.sleep(int(e.headers.get("Retry-After", "10")) + 1)
                continue
            raise


def entry_from_log(path, sub, game_id):
    """an index entry read back from a saved log (agents lines and the ranking line)"""
    me = op = None
    agents = {}
    ranking = None
    with open(path, encoding="utf-8") as f:
        for line in f:
            m = re.match(r"\s+(\d) (\S+) \((me, )?agent_id (\d+)", line)
            if m:
                agents[int(m.group(1))] = (m.group(2), int(m.group(4)), bool(m.group(3)))
            elif line.startswith("  ranking"):
                ranking = [int(x) for x in line.split(":")[1].split()]
    for i, (_, _, mine) in agents.items():
        if mine:
            me = i
        else:
            op = i
    if me is None or op is None or not ranking:
        return None
    return {"sub": sub, "game_id": game_id, "my_position": ranking.index(me), "my_index": me,
            "opp": agents[op][0], "opp_agent": agents[op][1], "ended_at": None}


def main():
    os.makedirs(LOGS, exist_ok=True)
    index = []
    for sid, name in SUBS.items():
        before = None
        while True:
            url = f"{API}/challenges/{CH}/battles?submission={sid}" + (f"&before={before}" if before else "")
            d = json.loads(get(url))
            for b in d.get("battles", []):
                if not b.get("done"):
                    continue
                me = next(p for p in b["players"] if p.get("me"))
                op = next(p for p in b["players"] if not p.get("me"))
                index.append({"sub": name, "game_id": b["game_id"], "my_position": b["my_position"],
                              "my_index": me["position"], "opp": op["nickname"], "opp_agent": op["agent_id"],
                              "ended_at": b.get("ended_at")})
                path = os.path.join(LOGS, f"battle_{name}_{b['game_id']}.log")
                if not os.path.exists(path):
                    with open(path, "w", encoding="utf-8") as f:
                        f.write(get(f"{API}/games/{b['game_id']}"))
            before = d.get("next_before")
            if not before:
                break
    # The API lists only the recent battles of an old submission: keep the entries saved before,
    # and rebuild the ones missing from the index out of the saved logs
    path = os.path.join(LOGS, "battles_index.json")
    seen = {b["game_id"] for b in index}
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            for b in json.load(f):
                if b["game_id"] not in seen:
                    index.append(b)
                    seen.add(b["game_id"])
    for fn in sorted(os.listdir(LOGS)):
        m = re.fullmatch(r"battle_(v\d+)_(\d+)\.log", fn)
        if m and int(m.group(2)) not in seen:
            b = entry_from_log(os.path.join(LOGS, fn), m.group(1), int(m.group(2)))
            if b:
                index.append(b)
                seen.add(b["game_id"])
    index.sort(key=lambda b: (b["sub"], b["game_id"]))
    with open(path, "w", encoding="utf-8") as f:
        json.dump(index, f, ensure_ascii=False, indent=1)
    print(len(index), "battles")


if __name__ == "__main__":
    main()
