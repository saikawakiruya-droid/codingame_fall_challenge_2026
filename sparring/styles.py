"""練習相手の行動の偏り。1つの関数が1種類の bot。

どの関数も style(st, orders, ctx) の形で、orders にコマンドを積むだけ。
不正なコマンドにならないかのチェックは common.Orders が受け持つ。
"""

from common import INF, free_pool, greedy_capture, nearest


# ---------------------------------------------------------------------------
# 小さな部品
# ---------------------------------------------------------------------------

def spawn_corner_toward(st, tri, goals):
    """三角形の角のうち、goals(家の一覧)に一番近い角。goals が空なら最初の角。"""
    goals = list(goals)
    if not goals:
        return tri.corners[0]
    return min(tri.corners, key=lambda c: (min(st.dist[c][g] for g in goals), c))


def not_mine(st):
    return [h for h in range(st.n) if st.owners[h] != 0]


def spawn_all(st, orders, goals=None):
    """持っている三角形を全部 SPAWN に使う。角は goals に近い方。"""
    if goals is None:
        goals = not_mine(st)
    for t in st.my_tris():
        orders.spawn(t, spawn_corner_toward(st, t, goals))


# ---------------------------------------------------------------------------
# 1. SPAWN しない: MOVE だけで三角形を取りに行く
# ---------------------------------------------------------------------------

def no_spawn(st, orders, ctx):
    # 取った三角形は角を離れても自分のまま(相手が3つの角を取るまで)。
    # そこで、相手が近くにいる角だけ守り(相手の脅威+1 まで残す)、残りは次の三角形へ
    for t in st.my_tris():
        for c in t.corners:
            if st.threat(c) > 0:
                orders.reserve(c, min(orders.free[c], st.threat(c) + 1))
    greedy_capture(st, orders)


# ---------------------------------------------------------------------------
# 2. MOVE しない: 最初の位置から動かず、SPAWN だけする
# ---------------------------------------------------------------------------

def no_move(st, orders, ctx):
    spawn_all(st, orders)


# ---------------------------------------------------------------------------
# 3. 何もしない: 毎ターン WAIT
# ---------------------------------------------------------------------------

def wait(st, orders, ctx):
    pass


# ---------------------------------------------------------------------------
# 4. SPAWN ばかり: 全部 SPAWN し、角を空けて取り直す回転を最優先する
# ---------------------------------------------------------------------------

def spawn_spam(st, orders, ctx):
    # (1) 持っている三角形は全部 SPAWN。出す角は、まだ取っていない家に近い方
    spawn_all(st, orders)

    # (2) 使ったあとの三角形(自分のものでなく、自分がまだ取り直せない)の角を空ける。
    #     角にいる自分のユニットを、その三角形の角でない隣の家へ全員動かす。
    #     出したばかりのユニット(このターンの SPAWN)は動けないので、次のターンに動く。
    blocked = [t for t in st.tris if t.owner != 0 and not t.me_can]
    blocked_corners = set()
    for t in blocked:
        blocked_corners.update(t.corners)
    for t in blocked:
        for c in t.corners:
            if orders.free[c] <= 0:
                continue
            # 行き先: 空けたい角でない隣。取れる三角形の角を優先、なければ相手の少ない家
            outs = [v for v in st.adj[c] if v not in blocked_corners]
            if not outs:
                outs = [v for v in st.adj[c] if v not in t.corners]
            if not outs:
                continue
            capt = set()
            for t2 in st.tris:
                if t2.owner != 0 and t2.me_can:
                    capt.update(t2.corners)
            dest = min(outs, key=lambda v: (v not in capt, st.ou[v], v))
            orders.move(c, dest, orders.free[c])

    # (3) 残りのユニットで取れる三角形を取りに行く(取ればまた次のターンに SPAWN できる)
    #     空けている最中の角には戻らない
    pool = {h: k for h, k in free_pool(orders).items()}
    greedy_capture(st, orders, pool)


# ---------------------------------------------------------------------------
# 5. 突撃: ひとかたまりになって、相手のユニットや三角形へ一直線
# ---------------------------------------------------------------------------

def rush(st, orders, ctx):
    mine = st.my_houses()
    if not mine:
        spawn_all(st, orders)
        return
    # 集合場所: 自分のユニットが一番多い家
    rally = max(mine, key=lambda h: (st.mu[h], -h))
    # 目標: 相手のユニットが一番多い家。いなければ相手の三角形の角。どちらもなければ相手のいそうな遠い家
    goals = st.op_houses()
    if goals:
        target = max((g for g in goals if st.reachable(rally, g)),
                     key=lambda g: (st.ou[g], -st.dist[rally][g], -g), default=None)
    else:
        corners = {c for t in st.op_tris() for c in t.corners}
        target = nearest(st, rally, corners)
    if target is None:
        target = max((h for h in range(st.n) if st.reachable(rally, h)),
                     key=lambda h: (st.dist[rally][h], -h))
    # 集合: 集合場所以外のユニットは集合場所へ(集合場所が目標に向かうので、目標へ向かえば合流する)
    total = st.total_my_units()
    gathered = st.mu[rally] * 10 >= total * 8  # 8割集まったら出発
    for h in mine:
        if h == rally:
            continue
        orders.move(h, rally if not gathered else target, orders.free[h])
    if gathered and rally != target:
        orders.move(rally, target, orders.free[rally])
    # SPAWN は集合場所に近い角で(かたまりを大きくする)
    for t in st.my_tris():
        orders.spawn(t, spawn_corner_toward(st, t, [rally]))
    orders.msg = f"rush {target}"


# ---------------------------------------------------------------------------
# 6. 囲み狙い: 相手ユニットのいる家の隣を全部押さえて倒すことだけを狙う
# ---------------------------------------------------------------------------

def surround(st, orders, ctx):
    pool = free_pool(orders)
    total = sum(pool.values())

    def plan_cost(h):
        """家 h を囲むのに必要なユニット数と、かかる手間。"""
        need_total = 0
        cost = 0
        for v in st.adj[h]:
            need = max(0, st.ou[v] + 1 - st.mu[v])
            need_total += need
            if need:
                best = min((st.dist[p][v] for p in pool), default=INF)
                if best >= INF:
                    return INF, INF
                cost += need * (best + 1)
        return need_total, cost

    plans = []
    for h in st.op_houses():
        if not st.adj[h]:
            continue
        need_total, cost = plan_cost(h)
        if need_total <= total and cost < INF:
            # 相手が多い家ほど、手間が少ないほど良い
            plans.append((cost - 3 * st.ou[h], h))
    plans.sort()

    pool = dict(pool)
    have = list(st.mu)
    target = None
    for _, h in plans:
        target = h
        # 隣の家にすでにいる分は、そこに残す(他の隣へ引き抜かない)
        for v in st.adj[h]:
            keep = min(pool.get(v, 0), st.ou[v] + 1)
            if keep:
                orders.reserve(v, keep)
                pool[v] -= keep
                if pool[v] == 0:
                    del pool[v]
        for v in st.adj[h]:
            while have[v] <= st.ou[v] and pool:
                p = min(pool, key=lambda x: (st.dist[x][v], x))
                if st.dist[p][v] >= INF:
                    break
                pool[p] -= 1
                if pool[p] == 0:
                    del pool[p]
                have[v] += 1
                if p != v:
                    orders.move(p, v, 1)
                else:
                    orders.reserve(p, 1)
        break  # 1か所に集中する

    # 余ったユニットも目標の隣へ(押さえを厚くする)
    if target is not None:
        for p, k in list(pool.items()):
            nb = [v for v in st.adj[target] if v != p]
            dest = nearest(st, p, nb)
            if dest is not None and p not in st.adj[target]:
                orders.move(p, dest, k)
        orders.msg = f"surround {target}"
        goals = list(st.adj[target])
    else:
        # まだ囲めるだけの数がない時は、数を増やすために三角形を取る(取れば SPAWN できる)。
        # 余りは相手のユニットの方へ寄せておく
        greedy_capture(st, orders, pool, leftover=None)
        ops = st.op_houses()
        for p, k in free_pool(orders).items():
            dest = nearest(st, p, [h for h in ops if h != p])
            if dest is not None:
                orders.move(p, dest, k)
        goals = ops
    # SPAWN は目標に近い角で
    spawn_all(st, orders, goals or None)


# ---------------------------------------------------------------------------
# 7. 守り一辺倒: 取った三角形の角に全ユニットを張り付け、ほとんど動かない
# ---------------------------------------------------------------------------

def defend(st, orders, ctx):
    mine = st.my_tris()
    if not mine:
        # まだ三角形がない時だけ、一番近い三角形を1つ取りに行く
        greedy_capture(st, orders, max_targets=1, leftover=None)
        return
    corners = sorted({c for t in mine for c in t.corners})
    # 角にいるユニットは動かさない
    for c in corners:
        orders.reserve(c, orders.free[c])
    # 角にいないユニットは、一番危ない(相手の脅威 - 自分の数 が大きい)角へ
    have = list(st.mu)
    for h in st.my_houses():
        k = orders.free[h]
        for _ in range(k):
            reach = [c for c in corners if st.reachable(h, c)]
            if not reach:
                break
            c = max(reach, key=lambda c: (st.threat(c) - have[c], -st.dist[h][c], -c))
            orders.move(h, c, 1)
            have[c] += 1
    # SPAWN はしない(使うと三角形を手放すため)


# ---------------------------------------------------------------------------
# 8. ばらまき: ユニットを1体ずつ、できるだけ多くの家に散らす
# ---------------------------------------------------------------------------

def scatter(st, orders, ctx):
    # (1) 2体以上いる家からは、余りを1体ずつ、まだ誰も行っていない一番近い家へ
    claimed = {h for h in range(st.n) if st.mu[h] > 0}
    for h in sorted(st.my_houses(), key=lambda h: (-st.mu[h], h)):
        extra = orders.free[h] - 1  # 1体は残す
        for _ in range(max(0, extra)):
            empty = [x for x in range(st.n) if x not in claimed and st.reachable(h, x)]
            dest = nearest(st, h, empty)
            if dest is None:
                break
            orders.move(h, dest, 1)
            claimed.add(dest)
    # (2) 1体だけの家のユニットは、散らす数を増やすため、1体ずつで取れる三角形を1つ取りに行く
    #     (三角形がないと SPAWN できず、最初の3体のままになるため)
    singles = {h: 1 for h in range(st.n) if orders.free[h] == 1 and st.mu[h] == 1}
    if singles:
        greedy_capture(st, orders, singles, max_targets=1, leftover=None)
    # (3) SPAWN もして、散らす数を増やす。出す角は、まだ誰も行っていない家に近い方
    empty = [x for x in range(st.n) if x not in claimed]
    spawn_all(st, orders, empty or None)


# ---------------------------------------------------------------------------
# 9. ランダム: 合法な MOVE と SPAWN をランダムに出す
# ---------------------------------------------------------------------------

def random_bot(st, orders, ctx):
    rng = ctx["rng"]
    for h in st.my_houses():
        for _ in range(orders.free[h]):
            r = rng.random()
            if r < 0.4 or not st.adj[h]:
                continue  # その場に残る
            if r < 0.8:
                dest = rng.choice(st.adj[h])  # 隣へ1歩
            else:
                cand = [x for x in range(st.n) if x != h and st.reachable(h, x)]
                if not cand:
                    continue
                dest = rng.choice(cand)  # 遠くの家に向けて1歩
            orders.move(h, dest, 1)
    for t in st.my_tris():
        if rng.random() < 0.5:
            orders.spawn(t, rng.choice(t.corners))


# ATTACK / ADD_PATH / REMOVE_PATH は角から1体ずつ、計3体を使う。
# 最初の3体だけの時に使うと全滅して負けるので、使った後も3体以上残る時だけ使う
MIN_UNITS_FOR_SPECIAL = 6


def grow_if_small(st, orders):
    """ユニットが少ないうちは、持っている三角形で SPAWN して数を増やす(10〜12 共通)。"""
    if st.total_my_units() < MIN_UNITS_FOR_SPECIAL:
        spawn_all(st, orders)


# ---------------------------------------------------------------------------
# 10. ATTACK ばかり(レベル2以上): 相手ユニットの多い家に ATTACK
# ---------------------------------------------------------------------------

def attack_spam(st, orders, ctx):
    grow_if_small(st, orders)
    # 使える三角形すべてで、届く範囲の一番相手が多い家を撃つ
    hit = set()
    tris = st.my_tris() if st.total_my_units() >= MIN_UNITS_FOR_SPECIAL else []
    for t in sorted(tris, key=lambda t: t.corners):
        if st.total_my_units() - 3 * len(hit) - 3 < 3:
            break
        cand = [h for h in st.tri_neighbors(t) if st.ou[h] > 0 and h not in hit]
        if not cand:
            continue
        target = max(cand, key=lambda h: (st.ou[h], -h))
        if orders.attack(t, target):
            hit.add(target)
    # 撃てない三角形は、撃てるようになるまで角にユニットを1体ずつ残す
    for t in st.my_tris():
        if orders.can_use(t):
            for c in t.corners:
                orders.reserve(c, 1)
    greedy_capture(st, orders)


# ---------------------------------------------------------------------------
# 11. 道を消す(レベル3以上): 相手の三角形の道を REMOVE_PATH で消す
# ---------------------------------------------------------------------------

def _edge_tris(st, a, b):
    """道 (a, b) を辺に持つ三角形。"""
    return [t for t in st.tris if a in t.corners and b in t.corners]


def remove_path(st, orders, ctx):
    grow_if_small(st, orders)
    best = None
    tris = st.my_tris() if st.total_my_units() >= MIN_UNITS_FOR_SPECIAL else []
    for t in tris:
        for a in t.corners:
            for b in st.adj[a]:
                if b in t.corners:
                    continue
                ts = _edge_tris(st, a, b)
                # 相手の三角形を壊せる道を最優先、次に相手が取れる三角形の道
                score = 2 * sum(1 for x in ts if x.owner == 1) + sum(1 for x in ts if x.owner == -1 and x.op_can)
                if score > 0 and (best is None or score > best[0]):
                    best = (score, t, a, b)
    if best is not None:
        _, t, a, b = best
        orders.remove_path(t, a, b)
    # 角に1体ずつ残しておき(次のターンに使えるように)、残りで三角形を取る
    for t in st.my_tris():
        if orders.can_use(t):
            for c in t.corners:
                orders.reserve(c, 1)
    # 相手の三角形の角に近い三角形を取りたいので、余りは相手の三角形の方へ
    greedy_capture(st, orders, leftover=None)
    op_corners = {c for t in st.op_tris() for c in t.corners}
    for h, k in free_pool(orders).items():
        dest = nearest(st, h, op_corners - {h})
        if dest is not None:
            orders.move(h, dest, k)


# ---------------------------------------------------------------------------
# 12. 道を足す(レベル3以上): ADD_PATH で自分の三角形を作る
# ---------------------------------------------------------------------------

def add_path(st, orders, ctx):
    grow_if_small(st, orders)
    linkable = {(min(a, b), max(a, b)) for a, b in st.linkable}
    best = None
    tris = st.my_tris() if st.total_my_units() >= MIN_UNITS_FOR_SPECIAL else []
    for t in tris:
        for a in t.corners:
            for x, y in linkable:
                if a not in (x, y):
                    continue
                b = y if x == a else x
                if b in st.adj[a]:
                    continue
                # 新しい道 a-b で三角形ができるか: a と b の両方につながる家 w がある
                commons = set(st.adj[a]) & set(st.adj[b])
                if not commons:
                    continue
                # 自分のユニットがいる家どうしを結ぶほど、すぐ取れる
                score = len(commons) * 2 + (st.mu[b] > 0) + sum(1 for w in commons if st.mu[w] > 0)
                if best is None or score > best[0]:
                    best = (score, t, a, b)
    if best is not None:
        _, t, a, b = best
        orders.add_path(t, a, b)
    for t in st.my_tris():
        if orders.can_use(t):
            for c in t.corners:
                orders.reserve(c, 1)
    greedy_capture(st, orders)


# 名前 → (関数, 説明)
STYLES = {
    "no_spawn": (no_spawn, "SPAWN しない。MOVE だけで三角形を取る"),
    "no_move": (no_move, "MOVE しない。最初の位置のまま SPAWN だけ"),
    "wait": (wait, "何もしない。毎ターン WAIT"),
    "spawn_spam": (spawn_spam, "毎ターン全部 SPAWN し、角を空けて取り直す"),
    "rush": (rush, "ひとかたまりで相手へ突撃"),
    "surround": (surround, "相手ユニットのいる家を囲んで倒す"),
    "defend": (defend, "取った三角形の角に張り付く"),
    "scatter": (scatter, "1体ずつ多くの家に散らす"),
    "random": (random_bot, "合法な MOVE と SPAWN をランダムに(--seed で再現)"),
    "attack_spam": (attack_spam, "[レベル2以上] ATTACK ばかり"),
    "remove_path": (remove_path, "[レベル3以上] 相手の三角形の道を REMOVE_PATH で消す"),
    "add_path": (add_path, "[レベル3以上] ADD_PATH で自分の三角形を作る"),
}
