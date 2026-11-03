import sys
from collections import deque


def log(*a):
    print(*a, file=sys.stderr, flush=True)


n = int(input())
for _ in range(n):
    input()

turn = 0
while True:
    turn += 1
    my_score, op_score = map(int, input().split())
    mu = [0] * n
    ou = [0] * n
    for _ in range(n):
        h, a, b = map(int, input().split())
        mu[h] = a
        ou[h] = b
    adj = [[] for _ in range(n)]
    for _ in range(int(input())):
        a, b = map(int, input().split())
        adj[a].append(b)
        adj[b].append(a)
    tris = []
    for _ in range(int(input())):
        a, b, c, o, mc, oc = map(int, input().split())
        tris.append(((a, b, c), o, mc, oc))
    for _ in range(int(input())):
        input()

    # all-pairs BFS distances
    INF = 10 ** 9
    dist = []
    for s in range(n):
        d = [INF] * n
        d[s] = 0
        q = deque([s])
        while q:
            u = q.popleft()
            for v in adj[u]:
                if d[v] == INF:
                    d[v] = d[u] + 1
                    q.append(v)
        dist.append(d)

    def owner(h):
        if adj[h] and all(mu[v] > ou[v] for v in adj[h]):
            return 0
        if adj[h] and all(ou[v] > mu[v] for v in adj[h]):
            return 1
        if mu[h] > ou[h]:
            return 0
        if ou[h] > mu[h]:
            return 1
        return -1

    def threat(h):
        return max([ou[h]] + [ou[v] for v in adj[h]])

    # 1. keep units on corners of owned triangles
    keep = [0] * n
    for corners, o, mc, oc in tris:
        if o == 0:
            for c in corners:
                keep[c] = max(keep[c], min(mu[c], max(1, threat(c) + 1)))

    pool = {h: mu[h] - keep[h] for h in range(n) if mu[h] - keep[h] > 0}
    have = keep[:]  # units committed to stay or arrive at each house
    moves = []

    def need(c):
        return max(1, ou[c] + 1, threat(c))

    # 2. capture triangles, cheapest first
    def tri_cost(corners):
        cost = 0
        for c in corners:
            deficit = need(c) - have[c]
            if deficit <= 0:
                continue
            best = min((dist[h][c] for h in pool), default=INF)
            if best >= INF:
                return INF
            cost += deficit * (best + 1)
        return cost

    targets = [t for t in tris if t[1] != 0 and t[2] == 1]
    while pool and targets:
        targets.sort(key=lambda t: tri_cost(t[0]))
        corners = targets.pop(0)[0]
        if tri_cost(corners) >= INF:
            break
        for c in corners:
            while have[c] < need(c) and pool:
                h = min(pool, key=lambda x: dist[x][c])
                if dist[h][c] >= INF:
                    break
                pool[h] -= 1
                if pool[h] == 0:
                    del pool[h]
                have[c] += 1
                if h != c:
                    moves.append((h, c))

    # 3. leftover units: go to the nearest house not owned by me
    for h, k in list(pool.items()):
        cand = [x for x in range(n) if owner(x) != 0 and dist[h][x] < INF and x != h]
        if cand:
            x = min(cand, key=lambda x: (dist[h][x], ou[x]))
            for _ in range(k):
                moves.append((h, x))

    cmds = []
    agg = {}
    for h, c in moves:
        agg[(h, c)] = agg.get((h, c), 0) + 1
    for (h, c), k in agg.items():
        cmds.append(f"MOVE {h} {c} {k}")

    # 4. spawn early with owned triangles, on the corner nearest to unowned houses
    if turn <= 40:
        for corners, o, mc, oc in tris:
            if o == 0:
                c = min(corners, key=lambda x: min((dist[x][y] for y in range(n) if owner(y) != 0), default=INF))
                others = [x for x in corners if x != c]
                cmds.append(f"SPAWN {c} {others[0]} {others[1]}")
                break

    print(";".join(cmds) if cmds else "WAIT", flush=True)
