"""Test bot: plays random commands of every kind (MOVE, SPAWN, ATTACK, ADD_PATH, REMOVE_PATH,
debug drawing, MSG, WAIT) plus a few invalid ones, to run every code path of the engine.
Usage: python random_bot.py [seed]
"""
import random
import sys


def main():
    rng = random.Random(int(sys.argv[1]) if len(sys.argv) > 1 else 0)
    rd = sys.stdin.readline
    n = int(rd())
    for _ in range(n):
        rd()
    while True:
        line = rd()
        if not line:
            return
        units = []
        for _ in range(n):
            _, me, op = map(int, rd().split())
            units.append((me, op))
        adj = [[] for _ in range(n)]
        for _ in range(int(rd())):
            a, b = map(int, rd().split())
            adj[a].append(b)
            adj[b].append(a)
        tris = [tuple(map(int, rd().split())) for _ in range(int(rd()))]
        links = [tuple(map(int, rd().split())) for _ in range(int(rd()))]

        cmds = []
        mine = [i for i in range(n) if units[i][0] > 0]
        for h in mine:
            if rng.random() < 0.6:
                cmds.append(f"MOVE {h} {rng.randrange(n)} {rng.randint(1, units[h][0])}")
        own = [t for t in tris if t[3] == 0]
        for t in own:
            c = list(t[:3])
            rng.shuffle(c)
            r = rng.random()
            near = sorted({v for x in c for v in adj[x]} - set(c))
            if r < 0.4:
                cmds.append(f"SPAWN {c[0]} {c[1]} {c[2]}")
            elif r < 0.6 and near:
                cmds.append(f"ATTACK {c[0]} {c[1]} {c[2]} {rng.choice(near)}")
            elif r < 0.75 and links:
                a, b = rng.choice(links)
                cmds.append(f"ADD_PATH {c[0]} {c[1]} {c[2]} {rng.choice([a, b])}")
            elif r < 0.9:
                outs = [v for v in adj[c[0]] if v not in c]
                if outs:
                    cmds.append(f"REMOVE_PATH {c[0]} {c[1]} {c[2]} {rng.choice(outs)}")
        r = rng.random()
        if r < 0.05:
            cmds.append(f"MOVE {rng.randrange(n)} {n + 3} 1")  # invalid node
        elif r < 0.08:
            cmds.append("SPAWN 0 1 2")  # usually not a triangle
        elif r < 0.10:
            cmds.append("move 0 1 -2")  # lower case, non-positive amount
        elif r < 0.12:
            cmds.append("LINE 0 0 100 100;CIRCLE 5 5 -3;TEXT 10 10 hello world")
        if rng.random() < 0.1:
            cmds.append("MSG random")
        rng.shuffle(cmds)
        print(";".join(cmds) if cmds else "WAIT", flush=True)


main()
