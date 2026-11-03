"""まね bot(Python 版、読む用)。Bronze 上位プレイヤーの動きをまねた練習相手。提出用ではない。

対戦テストには C++ 版(mimic.cpp)を使う。この Python 版は同じロジック・同じ手順の番号で書いた読む用で、
実行して C++ 版と一致するかは確かめていない。もとにした調査: reports/2026-11-03_E21_top_bots_study.md

使い方:
    python sparring/mimic.py --style mimic_spawner       GlobeMaster17・Arnaud.Net 型: 持っている三角形をほぼ全部 SPAWN
    python sparring/mimic.py --style mimic_banker        Shymohn・orangebird 型: 序盤は SPAWN、8個以上で点を貯める
    python sparring/mimic.py --style mimic_full_corner   metwesse 型: 角にユニットがいる三角形だけ SPAWN、ユニットは固めて置く

1ターンの手順(C++ 版と同じ番号):
    手順1  入力を読む
    手順2  三角形を分ける(自分の / 取れる / 使ったあと取り直し待ち / 相手の)
    手順3  SPAWN する三角形を style ごとに選ぶ
    手順4  「動かすもの」を作る: 動かせるユニット1体ずつ(その場 / 隣の家)と、SPAWN 1つずつ(出す角)
    手順4b 三角形を取る計画: 安い三角形から、必要な家(3つの角、または2つの角 + 3つ目の角の隣の家すべて)に
           近いユニットを割り当てる。割り当てた家が、そのユニットの行き先
    手順5  盤面の評価 + ユニットごとの点(行き先までの距離)が上がる限り、1つずつ選び直す(山登り)
    手順6  MOVE(隣の家へ1歩)と SPAWN を出す
"""

import sys
from collections import deque

INF = 10 ** 9

# ---------------------------------------------------------------------------
# style ごとの設定: (SPAWN の規則, 散らばり, 1軒の目安, 3つの角の点, 「十分」の倍数)
# ---------------------------------------------------------------------------
STYLES = {
    "mimic_spawner": dict(rule="all", w_spread=2.0, cap=2, w_full=0.0, enough=0.0),
    "mimic_banker": dict(rule="bank", w_spread=2.0, cap=2, w_full=0.0, enough=2.0),
    "mimic_full_corner": dict(rule="full", w_spread=0.5, cap=4, w_full=12.0, enough=0.0),
}

# 評価の重み(全 style 共通。意味は mimic.cpp と同じ)
W_CAPTURE = 100
W_CAPTURE_OPP = 30
W_PART = 2
W_VACATE = 40
W_VACATE_PART = 5
W_BLOCK_UNIT = 3
W_LOSE = 60
W_LOSE_PART = 8
W_DIE = 50
W_RISK = 8
W_KILL = 25
W_OWN = 3
W_OPP_OWN = 2
W_CROWD = 6
W_DIST = 1.5
W_PLAN = 20
PLAN_MAX_COST = 80
BANK_LIMIT = 8
FULL_MIN = 2
BANK_ALL = 3
SPAWNER_LATE_TURN = 20
CLOSE_OUT = 0.6


# ---------------------------------------------------------------------------
# 手順1: 入力
# ---------------------------------------------------------------------------
class State:
    def __init__(self, n, turn, mu, ou, adj, tris):
        self.n, self.turn, self.mu, self.ou, self.adj, self.tris = n, turn, mu, ou, adj, tris
        self.dist = []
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
            self.dist.append(d)


def read_turn(n, turn):
    input()  # 得点
    mu, ou = [0] * n, [0] * n
    for _ in range(n):
        h, a, b = map(int, input().split())
        mu[h], ou[h] = a, b
    adj = [[] for _ in range(n)]
    for _ in range(int(input())):
        a, b = map(int, input().split())
        adj[a].append(b)
        adj[b].append(a)
    for v in adj:
        v.sort()
    tris = []
    for _ in range(int(input())):
        a, b, c, owner, mc, oc = map(int, input().split())
        tris.append({"c": (a, b, c), "owner": owner, "me_can": mc == 1})
    for _ in range(int(input())):
        input()
    return State(n, turn, mu, ou, adj, tris)


def owner_of(st, m, o, h):
    """家の持ち主(ルールブック4章)"""
    nb = st.adj[h]
    if nb and all(m[v] > o[v] for v in nb):
        return 0
    if nb and all(o[v] > m[v] for v in nb):
        return 1
    if m[h] > o[h]:
        return 0
    if o[h] > m[h]:
        return 1
    return -1


# ---------------------------------------------------------------------------
# 手順2: 三角形を分ける
# ---------------------------------------------------------------------------
def kind_of(t):
    if t["owner"] == 0:
        return "mine"        # 自分の(このターン使える)
    if t["me_can"]:
        return "capturable"  # 取れる
    if t["owner"] == -1:
        return "blocked"     # 自分が使ったあと、まだ角に自分のユニットがいる
    return "other"


# ---------------------------------------------------------------------------
# 手順3: SPAWN する三角形
# ---------------------------------------------------------------------------
def choose_spawns(st, style):
    mine = [i for i, t in enumerate(st.tris) if t["owner"] == 0]
    total = len(st.tris)
    # 3-1 全三角形の 60% 以上を持ったら、SPAWN をやめて 80% 支配を狙う
    if total > 0 and len(mine) >= CLOSE_OUT * total:
        return []
    owners = [owner_of(st, st.mu, st.ou, h) for h in range(st.n)]

    def threatened(i):  # 2つ以上の角が相手のもの
        return sum(owners[c] == 1 for c in st.tris[i]["c"]) >= 2

    my_units, op_units = sum(st.mu), sum(st.ou)
    # 3-1b ユニットが十分なら、取られそうな三角形だけ使う
    if style["enough"] > 0 and my_units >= style["enough"] * op_units and my_units >= st.n:
        return [i for i in mine if threatened(i)]
    if style["rule"] == "all":
        # 3-2 spawner: 全部。ターン20以降は4つに3つ
        return [i for k, i in enumerate(mine) if st.turn < SPAWNER_LATE_TURN or k % 4 != 3]
    if style["rule"] == "bank":
        # 3-3 banker: 3個以下なら全部、4〜7個(または相手のユニットの方が多い)なら相手に近い半分、
        #     8個以上なら取られそうな三角形だけ
        k = len(mine)
        if k <= BANK_ALL:
            return mine
        if k < BANK_LIMIT or my_units < op_units:
            enemy = [h for h in range(st.n) if st.ou[h] > 0]
            by_dist = sorted((min([st.dist[c][h] for c in st.tris[i]["c"] for h in enemy] or [INF]), i) for i in mine)
            return [i for _, i in by_dist[:(k + 1) // 2]]
        return [i for i in mine if threatened(i)]
    # 3-4 full_corner: 角に自分のユニットがいる数が FULL_MIN 以上
    return [i for i in mine if sum(st.mu[c] > 0 for c in st.tris[i]["c"]) >= FULL_MIN]


# ---------------------------------------------------------------------------
# 手順5: 盤面の評価
# ---------------------------------------------------------------------------
class Evaluator:
    def __init__(self, st, style, spawns):
        self.st, self.style = st, style
        self.spawned = [False] * len(st.tris)
        for i in spawns:
            self.spawned[i] = True
        goal = [owner_of(st, st.mu, st.ou, h) != 0 for h in range(st.n)]
        self.goal_dist = []
        for h in range(st.n):
            d = min([st.dist[h][g] for g in range(st.n) if goal[g]] or [INF])
            self.goal_dist.append(0 if d >= INF else d)

    def __call__(self, m):
        """m = 動かしたあとの自分のユニット数(SPAWN で出るユニットを含む)"""
        st, o, style = self.st, self.st.ou, self.style
        m = list(m)
        e = 0.0
        # (a) 囲まれて死ぬ
        for h in range(st.n):
            if m[h] == 0 or not st.adj[h]:
                continue
            dead = all(o[v] > m[v] for v in st.adj[h])
            risky = all(o[v] + sum(o[w] for w in st.adj[v] if w != h) > m[v] for v in st.adj[h])
            if dead:
                e -= W_DIE * m[h]
                m[h] = 0
            elif risky:
                e -= W_RISK * m[h]
        # (b) 家の持ち主
        own = [owner_of(st, m, o, h) for h in range(st.n)]
        e += W_OWN * own.count(0) - W_OPP_OWN * own.count(1)
        # (c) 三角形
        for i, t in enumerate(st.tris):
            c = t["c"]
            k = sum(own[x] == 0 for x in c)
            k_opp = sum(own[x] == 1 for x in c)
            empty = sum(m[x] == 0 for x in c)
            kind = "blocked" if self.spawned[i] else kind_of(t)
            if kind == "capturable":
                e += W_CAPTURE + (W_CAPTURE_OPP if t["owner"] == 1 else 0) if k == 3 else W_PART * k * k
            elif kind == "blocked":
                if empty == 3:
                    e += W_VACATE
                else:
                    e += W_VACATE_PART * empty - W_BLOCK_UNIT * sum(m[x] for x in c)
            elif kind == "mine":
                e -= W_LOSE if k_opp == 3 else W_LOSE_PART * k_opp
            if kind in ("mine", "capturable") and empty == 0:
                e += style["w_full"]
        # (d) 囲んで倒せる相手
        for h in range(st.n):
            if o[h] > 0 and st.adj[h] and all(m[v] > o[v] for v in st.adj[h]):
                e += W_KILL * o[h]
        # (e) 散らばり・置きすぎ
        for h in range(st.n):
            if m[h] > 0:
                e += style["w_spread"] - W_CROWD * max(0, m[h] - style["cap"])
        return e


# ---------------------------------------------------------------------------
# 手順4〜6
# ---------------------------------------------------------------------------
class Piece:
    def __init__(self, is_spawn, frm, options):
        self.is_spawn = is_spawn  # False: ユニット1体、True: SPAWN 1つ
        self.frm = frm            # ユニットのいる家 / SPAWN する三角形の番号
        self.options = options    # 行き先(ユニット: その場と隣の家、SPAWN: 出す角)
        self.choice = 0
        self.target = -1          # 手順4b で割り当てた行き先の家


def assign_req(st, pieces, pool, have, req, blocked_corner):
    """必要な家の組 req に pool のユニットを割り当てる。先にその家にいるユニットをそのまま使い、
    足りない分は近いユニットから。(手間, 割り当て [(pieces の番号, 家)]) を返す"""
    pool, have = list(pool), list(have)
    out, cost = [], 0.0
    for h in req:  # その家にいるユニットはそのまま
        for p in [p for p in pool if pieces[p].frm == h]:
            if have[h] >= st.ou[h] + 1:
                break
            out.append((p, h))
            pool.remove(p)
            have[h] += 1
            cost += 1
    for h in req:  # 足りない分は近いユニットから
        while have[h] < st.ou[h] + 1:
            if not pool:
                return INF, []
            p = min(pool, key=lambda q: st.dist[pieces[q].frm][h])
            if st.dist[pieces[p].frm][h] >= INF:
                return INF, []
            cost += st.dist[pieces[p].frm][h] + 1 + (3 if blocked_corner[h] else 0)
            out.append((p, h))
            pool.remove(p)
            have[h] += 1
    return cost, out


def plan_captures(st, pieces, blocked_corner):
    """手順4b: 取れる三角形を安い順に選び、必要な家にユニットを割り当てる"""
    pool = [i for i, p in enumerate(pieces) if not p.is_spawn]
    have = [0] * st.n
    done = [False] * len(st.tris)
    while pool:
        best_cost, best_tri, best_assign = INF, -1, []
        for ti, t in enumerate(st.tris):
            if done[ti] or kind_of(t) != "capturable":
                continue
            c = t["c"]
            options = [list(c)]  # 3つの角すべて
            for f in range(3):   # 2つの角 + 3つ目の角の隣の家すべて
                req = [x for x in c if x != c[f]]
                req += [v for v in st.adj[c[f]] if v not in req]
                options.append(req)
            for req in options:
                cost, assign = assign_req(st, pieces, pool, have, req, blocked_corner)
                if cost >= INF:
                    continue
                if t["owner"] == 1:
                    cost -= 2  # 相手の三角形は少し優先
                if cost < best_cost:
                    best_cost, best_tri, best_assign = cost, ti, assign
        if best_tri < 0 or best_cost > PLAN_MAX_COST:
            break
        done[best_tri] = True
        for p, h in best_assign:
            pieces[p].target = h
            pool.remove(p)
            have[h] += 1


def piece_term(st, ev, p, choice):
    """ユニットごとの点: 計画の行き先までの距離、なければまだ自分のものでない家までの距離(減点)"""
    if p.is_spawn:
        return 0.0
    at = p.options[choice]
    if p.target >= 0:
        return -W_PLAN * st.dist[at][p.target]
    return -W_DIST * ev.goal_dist[at]


def decide(st, style):
    # 手順3
    spawns = choose_spawns(st, style)
    # 手順4
    pieces = []
    for h in range(st.n):
        for _ in range(st.mu[h]):
            pieces.append(Piece(False, h, [h] + st.adj[h]))
    for i in spawns:
        c = st.tris[i]["c"]
        if style["rule"] == "full":
            best = c[0]  # metwesse 型: 一番多くユニットがいる角に出す
            for x in c:
                if st.mu[x] > st.mu[best]:
                    best = x
            pieces.append(Piece(True, i, [best]))
        else:
            pieces.append(Piece(True, i, list(c)))
    # 手順4b
    ev = Evaluator(st, style, spawns)
    blocked_corner = [False] * st.n
    for i, t in enumerate(st.tris):
        if ev.spawned[i] or kind_of(t) == "blocked":
            for x in t["c"]:
                blocked_corner[x] = True
    plan_captures(st, pieces, blocked_corner)
    # 手順5: 山登り(最大8周)
    m = [0] * st.n
    for p in pieces:
        m[p.options[p.choice]] += 1
    cur = ev(m)
    for _ in range(8):
        improved = False
        for p in pieces:
            base = piece_term(st, ev, p, p.choice)
            best, best_choice = cur, p.choice
            m[p.options[p.choice]] -= 1
            for k in range(len(p.options)):
                if k == p.choice:
                    continue
                m[p.options[k]] += 1
                v = ev(m) - base + piece_term(st, ev, p, k)
                m[p.options[k]] -= 1
                if v > best + 1e-9:
                    best, best_choice = v, k
            p.choice = best_choice
            m[p.options[p.choice]] += 1
            if best > cur + 1e-9:
                cur = ev(m)
                improved = True
        if not improved:
            break
    # 手順6: 出力。同じ (家, 行き先) の MOVE はまとめる
    moves = {}
    for p in pieces:
        if not p.is_spawn and p.options[p.choice] != p.frm:
            key = (p.frm, p.options[p.choice])
            moves[key] = moves.get(key, 0) + 1
    out = [f"MOVE {a} {b} {k}" for (a, b), k in moves.items()]
    for p in pieces:
        if p.is_spawn:
            a = p.options[p.choice]
            out.append("SPAWN " + " ".join(str(x) for x in [a] + [x for x in st.tris[p.frm]["c"] if x != a]))
    return ";".join(out) if out else "WAIT"


def main():
    name = "mimic_spawner"
    args = sys.argv[1:]
    if "--list" in args:
        for k in STYLES:
            print(k)
        return
    if "--style" in args:
        name = args[args.index("--style") + 1]
    if name not in STYLES:
        print(f"unknown style: {name}", file=sys.stderr)
        sys.exit(2)
    style = STYLES[name]
    n = int(input())
    for _ in range(n):
        input()
    turn = 0
    while True:
        turn += 1
        try:
            st = read_turn(n, turn)
        except EOFError:
            return
        try:
            out = decide(st, style)
        except Exception as e:  # 落ちるより動き続ける方を優先
            print(f"turn {turn}: strategy error: {e}", file=sys.stderr)
            out = "WAIT"
        print(out, flush=True)


if __name__ == "__main__":
    main()
