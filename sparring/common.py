"""練習相手の bot に共通する部分。

- 入力の読み取り(最初の家の一覧と、毎ターンの盤面)
- 距離(BFS)や家の持ち主の計算
- 不正なコマンドを出さないための「注文帳」(Orders)
- 三角形を貪欲に取りに行く共通の動き(greedy_capture)

ここに置くのは「どの bot でも同じになる処理」だけ。
行動の偏りは styles.py に、bot ごとの関数として書く。
"""

import sys
from collections import deque, namedtuple

INF = 10 ** 9

# 三角形1つ分の情報
#   corners: 3つの角の家番号(入力の順のまま)
#   owner: 0 = 自分、1 = 相手、-1 = 誰のものでもない
#   me_can / op_can: 今その三角形を取れるなら True
Tri = namedtuple("Tri", "corners owner me_can op_can")


def log(*a):
    """標準エラーにデバッグ表示する(審判には影響しない)。"""
    print(*a, file=sys.stderr, flush=True)


class State:
    """1ターン分の盤面。"""

    def __init__(self, n, coords, turn, my_score, op_score, mu, ou, edges, tris, linkable):
        self.n = n
        self.coords = coords
        self.turn = turn
        self.my_score = my_score
        self.op_score = op_score
        self.mu = mu          # 家ごとの自分のユニット数
        self.ou = ou          # 家ごとの相手のユニット数
        self.edges = edges    # (小さい番号, 大きい番号) の組の集合
        self.tris = tris      # Tri のリスト
        self.linkable = linkable  # つけられる道の一覧(レベル3未満では空)
        self.adj = [[] for _ in range(n)]
        for a, b in edges:
            self.adj[a].append(b)
            self.adj[b].append(a)
        for lst in self.adj:
            lst.sort()
        self.dist = self._all_pairs_bfs()
        self.owners = [self._owner(h) for h in range(n)]

    # ---- 距離 ----
    def _all_pairs_bfs(self):
        dist = []
        for s in range(self.n):
            d = [INF] * self.n
            d[s] = 0
            q = deque([s])
            while q:
                u = q.popleft()
                for v in self.adj[u]:
                    if d[v] == INF:
                        d[v] = d[u] + 1
                        q.append(v)
            dist.append(d)
        return dist

    def reachable(self, a, b):
        return self.dist[a][b] < INF

    def next_hop(self, frm, to):
        """frm から to へ最短経路で1歩進んだ先(審判と同じく番号の小さい隣を優先)。"""
        if frm == to or not self.reachable(frm, to):
            return None
        for v in self.adj[frm]:
            if self.dist[v][to] < self.dist[frm][to]:
                return v
        return None

    # ---- 持ち主 ----
    def _owner(self, h):
        """家 h の持ち主(0 = 自分、1 = 相手、-1 = なし)。ルールブック4章のとおり。"""
        nb = self.adj[h]
        if nb and all(self.mu[v] > self.ou[v] for v in nb):
            return 0
        if nb and all(self.ou[v] > self.mu[v] for v in nb):
            return 1
        if self.mu[h] > self.ou[h]:
            return 0
        if self.ou[h] > self.mu[h]:
            return 1
        return -1

    # ---- 便利な一覧 ----
    def my_houses(self):
        return [h for h in range(self.n) if self.mu[h] > 0]

    def op_houses(self):
        return [h for h in range(self.n) if self.ou[h] > 0]

    def my_tris(self):
        """自分の三角形。入力で owner=0 なら、このターンに使える(ソースより)。"""
        return [t for t in self.tris if t.owner == 0]

    def op_tris(self):
        return [t for t in self.tris if t.owner == 1]

    def total_my_units(self):
        return sum(self.mu)

    def threat(self, h):
        """家 h とその隣にいる相手ユニットの最大数(守りの目安)。"""
        return max([self.ou[h]] + [self.ou[v] for v in self.adj[h]])

    def tri_neighbors(self, tri):
        """三角形の角のどれかと隣り合う家(角そのものも含む)。ATTACK の的になれる家。"""
        res = set()
        for c in tri.corners:
            res.update(self.adj[c])
        return res


class Game:
    """標準入力から読み取る係。"""

    def __init__(self, stream=None):
        self.stream = stream or sys.stdin
        self.n = int(self._line())
        self.coords = []
        for _ in range(self.n):
            _, x, y = map(int, self._line().split())
            self.coords.append((x, y))
        self.turn = 0

    def _line(self):
        line = self.stream.readline()
        if not line:
            raise EOFError
        return line.strip()

    def read_turn(self):
        self.turn += 1
        my_score, op_score = map(int, self._line().split())
        mu = [0] * self.n
        ou = [0] * self.n
        for _ in range(self.n):
            h, a, b = map(int, self._line().split())
            mu[h] = a
            ou[h] = b
        edges = set()
        for _ in range(int(self._line())):
            a, b = map(int, self._line().split())
            edges.add((min(a, b), max(a, b)))
        tris = []
        for _ in range(int(self._line())):
            a, b, c, o, mc, oc = map(int, self._line().split())
            tris.append(Tri((a, b, c), o, mc == 1, oc == 1))
        linkable = []
        for _ in range(int(self._line())):
            a, b = map(int, self._line().split())
            linkable.append((a, b))
        return State(self.n, self.coords, self.turn, my_score, op_score, mu, ou, edges, tris, linkable)


class Orders:
    """そのターンに出すコマンドを集める。審判に却下される形のものは受け付けない。

    - MOVE: 動かせる数(ターン開始時のユニット数 - もう動かした数 - 残すと決めた数)を超えない
    - SPAWN: 自分の三角形を1回だけ使う
    - ATTACK / ADD_PATH / REMOVE_PATH: 角のユニットを動かさずに残しておく(reserve)
    """

    def __init__(self, st):
        self.st = st
        self.free = list(st.mu)      # まだ動かせるユニット数
        self.moves = {}              # (from, to) -> 数
        self.used_tris = set()       # このターンに使った三角形(角の組)
        self.cmds = []               # SPAWN などの、MOVE 以外のコマンド
        self.msg = None

    # ---- ユニットを動かさずに残す ----
    def reserve(self, h, k=1):
        """家 h のユニットを k 体、このターン動かさないことにする。できなければ False。"""
        if self.free[h] < k:
            return False
        self.free[h] -= k
        return True

    # ---- MOVE ----
    def move(self, frm, to, k=1):
        """frm から to に向けて k 体動かす。合法でない分は出さない。動かせた数を返す。"""
        st = self.st
        if frm == to or not (0 <= frm < st.n and 0 <= to < st.n):
            return 0
        if not st.reachable(frm, to):
            return 0
        k = min(k, self.free[frm])
        if k <= 0:
            return 0
        self.free[frm] -= k
        self.moves[(frm, to)] = self.moves.get((frm, to), 0) + k
        return k

    # ---- 三角形を使うコマンド ----
    def _tri_key(self, tri):
        return tuple(sorted(tri.corners))

    def can_use(self, tri):
        return tri.owner == 0 and self._tri_key(tri) not in self.used_tris

    def spawn(self, tri, corner=None):
        """三角形 tri を使って、角 corner にユニットを出す。"""
        if not self.can_use(tri):
            return False
        if corner is None or corner not in tri.corners:
            corner = tri.corners[0]
        others = [c for c in tri.corners if c != corner]
        self.used_tris.add(self._tri_key(tri))
        self.cmds.append(f"SPAWN {corner} {others[0]} {others[1]}")
        return True

    def _reserve_corners(self, tri):
        """ATTACK などのため、3つの角のユニットを1体ずつ残す。全部残せた時だけ True。"""
        if not all(self.free[c] >= 1 for c in tri.corners):
            return False
        for c in tri.corners:
            self.free[c] -= 1
        return True

    def attack(self, tri, target):
        """ATTACK(レベル2以上)。角に動いていないユニットが必要。"""
        if not self.can_use(tri) or target not in self.st.tri_neighbors(tri):
            return False
        if not self._reserve_corners(tri):
            return False
        a, b, c = tri.corners
        self.used_tris.add(self._tri_key(tri))
        self.cmds.append(f"ATTACK {a} {b} {c} {target}")
        return True

    def add_path(self, tri, frm, to):
        """ADD_PATH(レベル3以上)。frm は tri の角、(frm, to) は linkable にある組。"""
        if not self.can_use(tri) or frm not in tri.corners:
            return False
        if (min(frm, to), max(frm, to)) not in {(min(a, b), max(a, b)) for a, b in self.st.linkable}:
            return False
        if not self._reserve_corners(tri):
            return False
        others = [c for c in tri.corners if c != frm]
        self.used_tris.add(self._tri_key(tri))
        self.cmds.append(f"ADD_PATH {frm} {others[0]} {others[1]} {to}")
        return True

    def remove_path(self, tri, frm, to):
        """REMOVE_PATH(レベル3以上)。frm は tri の角、to は frm の隣で tri の角でない家。"""
        if not self.can_use(tri) or frm not in tri.corners or to in tri.corners:
            return False
        if to not in self.st.adj[frm]:
            return False
        if not self._reserve_corners(tri):
            return False
        others = [c for c in tri.corners if c != frm]
        self.used_tris.add(self._tri_key(tri))
        self.cmds.append(f"REMOVE_PATH {frm} {others[0]} {others[1]} {to}")
        return True

    # ---- 出力 ----
    def output(self):
        parts = [f"MOVE {a} {b} {k}" for (a, b), k in self.moves.items()]
        parts += self.cmds
        if self.msg:
            parts.append("MSG " + self.msg)
        return ";".join(parts) if parts else "WAIT"


# ---------------------------------------------------------------------------
# 共通の動き
# ---------------------------------------------------------------------------

def free_pool(orders):
    """まだ動かせるユニットを {家: 数} で返す。"""
    return {h: k for h, k in enumerate(orders.free) if k > 0}


def greedy_capture(st, orders, pool=None, max_targets=None, leftover="nearest_unowned"):
    """取れる三角形を、安い順に取りに行く(v1 を簡単にしたもの)。

    pool: 使ってよいユニット {家: 数}。省略すると、まだ動かせる全ユニット。
    max_targets: 同時に狙う三角形の数の上限(None なら無制限)。
    leftover: 余ったユニットの扱い。"nearest_unowned" なら自分のものでない一番近い家へ、
              None ならその場に残す。
    """
    if pool is None:
        pool = free_pool(orders)
    pool = dict(pool)
    # 角にすでに居て、動かさないユニットは「その角にいる」と数える
    have = [st.mu[h] - pool.get(h, 0) for h in range(st.n)]

    def need(c):
        return max(1, st.ou[c] + 1)

    def tri_cost(corners):
        cost = 0
        for c in corners:
            deficit = need(c) - have[c]
            if deficit <= 0:
                continue
            best = min((st.dist[h][c] for h in pool), default=INF)
            if best >= INF:
                return INF
            cost += deficit * (best + 1)
        return cost

    targets = [t for t in st.tris if t.owner != 0 and t.me_can]
    taken = 0
    while pool and targets and (max_targets is None or taken < max_targets):
        targets.sort(key=lambda t: tri_cost(t.corners))
        corners = targets.pop(0).corners
        if tri_cost(corners) >= INF:
            break
        taken += 1
        for c in corners:
            while have[c] < need(c) and pool:
                h = min(pool, key=lambda x: (st.dist[x][c], x))
                if st.dist[h][c] >= INF:
                    break
                pool[h] -= 1
                if pool[h] == 0:
                    del pool[h]
                have[c] += 1
                if h != c:
                    orders.move(h, c, 1)
                else:
                    orders.reserve(h, 1)

    if leftover == "nearest_unowned":
        for h, k in list(pool.items()):
            cand = [x for x in range(st.n) if x != h and st.owners[x] != 0 and st.reachable(h, x)]
            if cand:
                x = min(cand, key=lambda x: (st.dist[h][x], st.ou[x], x))
                orders.move(h, x, k)
    return pool


def nearest(st, frm, candidates):
    """frm から一番近い家(届かないものは除く)。なければ None。"""
    cand = [c for c in candidates if st.reachable(frm, c)]
    if not cand:
        return None
    return min(cand, key=lambda c: (st.dist[frm][c], c))


def run(strategy, ctx=None):
    """bot の本体ループ。strategy(st, orders, ctx) を毎ターン呼ぶ。

    strategy の中で例外が起きても落ちずに、それまでに集めたコマンド(なければ WAIT)を出す。
    """
    if ctx is None:
        ctx = {}
    try:
        game = Game()
    except (EOFError, ValueError):
        return
    while True:
        try:
            st = game.read_turn()
        except (EOFError, ValueError):
            return
        orders = Orders(st)
        try:
            strategy(st, orders, ctx)
        except Exception as e:  # 練習相手なので、落ちるより動き続ける方を優先
            log(f"turn {st.turn}: strategy error: {e!r}")
        print(orders.output(), flush=True)
