"""One-off: save the ranking-battle logs of our submissions to logs/battle_<name>_<game_id>.log
and a list of opponents/results to logs/battles_index.json.
Usage: python tools/fetch_battles.py   (token is read from ~/.config/codingame/token, never printed)
"""
import json
import os
import sys
import time
import urllib.error
import urllib.request

API = "https://www.codingame.com/api/v1"
CH = "fall-challenge-2026"
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOKEN = open(os.path.expanduser("~/.config/codingame/token")).read().strip()
SUBS = {41619941: "v1", 41621013: "v2"}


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


def main():
    os.makedirs(os.path.join(HERE, "logs"), exist_ok=True)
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
                path = os.path.join(HERE, "logs", f"battle_{name}_{b['game_id']}.log")
                if not os.path.exists(path):
                    with open(path, "w", encoding="utf-8") as f:
                        f.write(get(f"{API}/games/{b['game_id']}"))
            before = d.get("next_before")
            if not before:
                break
    with open(os.path.join(HERE, "logs", "battles_index.json"), "w", encoding="utf-8") as f:
        json.dump(index, f, ensure_ascii=False, indent=1)
    print(len(index), "battles")


if __name__ == "__main__":
    main()
