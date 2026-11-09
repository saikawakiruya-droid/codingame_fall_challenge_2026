"""Fall Challenge 2026 bot v2(読む用の Python 版)。

bot.cpp と同じロジック。関数の分け方と番号付きの手順は bot.cpp と1対1で対応している。
同じ入力に対して bot.cpp と同じ出力になるように、タイブレークの順番まで揃えている
(集合は使わず、家の番号・三角形の番号の小さい順に調べる)。

毎ターンの手順:
  1. SPAWN する三角形を決める(A-5)
  2. 守る家を決める(A-1・A-2)
  3. 取り直す三角形の角を空ける(A-4)
  4. 三角形を取りに行く(A-2)
  5. 余ったユニットを動かす
  6. 移動を MOVE コマンドにする
  7. SPAWN コマンドを出す
"""
from collections import deque

INF = 10 ** 9
MAX_TURN = 200
SAFE_DIST = 2       # 相手のユニットがこの距離以内にいる角を「危ない角」とみる
RECYCLE_COST = 4    # SPAWN した三角形を取り直すまでに失う点の見積もり(A-4)
RISKY_COST = 8      # 危ない三角形を使う時の損の見積もり(取り直す前に相手に取られることがある)
UNIT_GAIN_DIV = 3   # ユニット1体は、残りターン数の 1/3 くらいの点を生むとみる(A-5)
DEMAND_MUL = 2      # ユニットの「足りている数」= 2 ×(取れる三角形の数 + 相手のユニット数)(A-5)


class Tri:
    def __init__(self, c, owner, me_can, op_can):
        self.c = c            # 3つの角(入力の順)
        self.owner = owner    # 0 = 自分, 1 = 相手, -1 = 誰のものでもない
        self.me_can = me_can  # 自分が今取れるなら 1
        self.op_can = op_can  # 相手が今取れるなら 1


class Game:
    """1ターン分の入力と、そこから計算した値をまとめて持つ。"""

    def __init__(self, n, turn):
        self.n = n
        self.turn = turn
        line = input().split()
        self.my_score, self.op_score = int(line[0]), int(line[1])
        self.mu = [0] * n  # 家ごとの自分のユニット数
        self.ou = [0] * n  # 家ごとの相手のユニット数
        for _ in range(n):
            h, a, b = map(int, input().split())
            self.mu[h] = a
            self.ou[h] = b
        self.adj = [[] for _ in range(n)]
        for _ in range(int(input())):
            a, b = map(int, input().split())
            self.adj[a].append(b)
            self.adj[b].append(a)
        for lst in self.adj:
            lst.sort()  # 審判と同じく、隣の家は番号順
        self.tris = []
        for _ in range(int(input())):
            a, b, c, o, mc, oc = map(int, input().split())
            self.tris.append(Tri((a, b, c), o, mc, oc))
        for _ in range(int(input())):
            input()  # つけられる道(v2 では使わない)

        # 全点対の距離(BFS)
        self.dist = []
        for s in range(n):
            d = [INF] * n
            d[s] = 0
            q = deque([s])
            while q:
                u = q.popleft()
                for v in self.adj[u]:
                    if d[v] == INF:
                        d[v] = d[u] + 1
                        q.append(v)
            self.dist.append(d)

        # 家ごとの、その家を角に持つ三角形の番号
        self.tris_of = [[] for _ in range(n)]
        for i, t in enumerate(self.tris):
            for c in t.c:
                self.tris_of[c].append(i)

        # 家ごとの、一番近い相手のユニットまでの距離
        self.opd = [INF] * n
        for h in range(n):
            for x in range(n):
                if self.ou[x] > 0 and self.dist[h][x] < self.opd[h]:
                    self.opd[h] = self.dist[h][x]

        # 囲まれる家: 隣の家すべてで相手のユニットの方が多い。入ると全滅するので行かない
        self.trap = [False] * n
        for h in range(n):
            if self.adj[h] and all(self.ou[v] > self.mu[v] for v in self.adj[h]):
                self.trap[h] = True

        # 計画の途中経過
        self.free = self.mu[:]        # まだ役目が決まっていないユニット
        self.have = [0] * n           # このターンの終わりにその家にいる予定の自分のユニット
        self.forbidden = [False] * n  # 取り直しのため、このターンは空ける家(A-4)
        self.moves = []               # (出発する家, 目的の家) をユニット1体ずつ
        self.spawns = []              # SPAWN に使う三角形の番号

    # ---- 共通の小さな関数 ----

    def owner(self, h):
        """家の持ち主(審判と同じ規則): 0 = 自分, 1 = 相手, -1 = なし。"""
        adj, mu, ou = self.adj, self.mu, self.ou
        if adj[h] and all(mu[v] > ou[v] for v in adj[h]):
            return 0
        if adj[h] and all(ou[v] > mu[v] for v in adj[h]):
            return 1
        if mu[h] > ou[h]:
            return 0
        if ou[h] > mu[h]:
            return 1
        return -1

    def threat(self, h):
        """その家と隣の家にいる相手のユニットの最大数。"""
        t = self.ou[h]
        for v in self.adj[h]:
            t = max(t, self.ou[v])
        return t

    def danger(self, i):
        """三角形の角のうち、相手が SAFE_DIST 以内にいる角の数。"""
        return sum(1 for c in self.tris[i].c if self.opd[c] <= SAFE_DIST)

    def safe(self, i):
        """相手が三角形を取るには、少なくとも2つの角に相手のユニットが要る。
        危ない角が1つ以下なら、すぐには取られない(A-1)。"""
        return self.danger(i) < 2

    def need_cap(self, h):
        """家を取るのに置きたいユニット数(v1 と同じ)。"""
        return max(1, self.ou[h] + 1, self.threat(h))

    def need_guard(self, h):
        """守る家に置きたいユニット数。"""
        return max(1, self.threat(h) + 1)

    def recycle_candidates(self):
        """取り直しを狙う三角形: 自分が使った(owner -1、me_can 0)もの(A-4)。
        ただし、相手が隣まで来ている角が2つ以上あるなら、空けている間に取られやすいので待つ。"""
        res = []
        for i, t in enumerate(self.tris):
            if t.owner == -1 and t.me_can == 0:
                close = sum(1 for c in t.c if self.opd[c] <= 1)
                if close < 2:
                    res.append(i)
        return res

    def nearest_free(self, c):
        """家 c に一番近い、自由なユニットのいる家(同じ距離なら番号の小さい家)。"""
        best = -1
        for h in range(self.n):
            if self.free[h] > 0 and self.pd[c][h] < INF and (best == -1 or self.pd[c][h] < self.pd[c][best]):
                best = h
        return best

    def send(self, h, c, k):
        """家 h の自由なユニット k 体を、家 c に置く予定にする。"""
        self.free[h] -= k
        self.have[c] += k
        for _ in range(k):
            if h != c:
                self.moves.append((h, c))

    # ---- 1. SPAWN する三角形を決める(A-5) ----

    def step1_choose_spawns(self):
        """持っている三角形を使ってユニットを出すかを、点の損得で決める。
        - 損: 三角形の点が止まる。取り直せるので RECYCLE_COST 点。危ない三角形は RISKY_COST 点
        - 得: ユニット1体が残りターンで生む点 ≒ (残りターン - 現場までの距離) / UNIT_GAIN_DIV
        - ユニットが足りている時(DEMAND_MUL ×(取れる三角形の数 + 相手のユニット数)以上)は出さない"""
        n = self.n
        rem = MAX_TURN - self.turn
        target_house = [False] * n
        capturable = 0
        for t in self.tris:
            if t.owner != 0 and t.me_can == 1:
                capturable += 1
                for c in t.c:
                    target_house[c] = True
        demand = DEMAND_MUL * (capturable + sum(self.ou))
        units = sum(self.mu)

        cands = []  # (現場までの距離, 三角形の番号)
        for i, t in enumerate(self.tris):
            if t.owner != 0:
                continue
            travel = INF
            for c in t.c:
                for x in range(n):
                    if target_house[x] and self.dist[c][x] < travel:
                        travel = self.dist[c][x]
            cands.append((travel, i))
        cands.sort()

        for travel, i in cands:
            if units + len(self.spawns) >= demand:
                break
            if travel >= INF:
                continue
            gain = (rem - travel) // UNIT_GAIN_DIV
            cost = RECYCLE_COST if self.safe(i) else RISKY_COST
            if gain > cost:
                self.spawns.append(i)

    # ---- 2. 守る家を決める(A-1・A-2) ----

    def step2_guards(self):
        """三角形は、相手が3つの角をすべて取らないと奪われない。
        だから危ない三角形ごとに「角を1つだけ」守ればよい(A-1)。
        守る家は「そこを守ると守れる三角形の数 ÷ 必要なユニット数」が大きい順に選ぶ(A-2)。
        取り直したい三角形の角は、なるべく守る家に選ばない(空けたいので)。"""
        n = self.n
        spawned = [False] * len(self.tris)
        for i in self.spawns:
            spawned[i] = True
        recycle_corner = [False] * n
        for i in self.recycle_candidates():
            for c in self.tris[i].c:
                recycle_corner[c] = True

        uncovered = [i for i, t in enumerate(self.tris)
                     if t.owner == 0 and not spawned[i] and not self.safe(i)]
        covered = [False] * len(self.tris)
        while True:
            left = [i for i in uncovered if not covered[i]]
            if not left:
                break
            cand = [False] * n
            for i in left:
                for c in self.tris[i].c:
                    cand[c] = True
            best, best_key = -1, None
            for g in range(n):
                if not cand[g] or self.trap[g]:
                    continue
                need = self.need_guard(g)
                avail = self.free[g] + sum(self.free[v] for v in self.adj[g])
                if avail < need:
                    continue  # このターンに人数をそろえられない
                cover = sum(1 for i in self.tris_of[g] if i in left)
                key = (0 if recycle_corner[g] else 1, cover * 1000 // need, min(self.free[g], need), -g)
                if best_key is None or key > best_key:
                    best, best_key = g, key
            if best == -1:
                break
            self.place_guard(best, self.need_guard(best))
            for i in self.tris_of[best]:
                covered[i] = True

        # 人数をそろえられなかった三角形: 自分のユニットが一番多い角(囲まれる家は除く)に、いるだけ残す
        for i in uncovered:
            if covered[i]:
                continue
            g = -1
            for c in sorted(self.tris[i].c):
                if not self.trap[c] and (g == -1 or self.free[c] > self.free[g]):
                    g = c
            if g == -1:
                continue
            k = min(self.free[g], self.need_guard(g))
            if k > 0:
                self.send(g, g, k)
                for j in self.tris_of[g]:
                    covered[j] = True

    def place_guard(self, g, need):
        """家 g に need 体そろえる。まず g にいるユニット、足りなければ隣の家(番号順)から呼ぶ。"""
        k = min(self.free[g], need)
        self.send(g, g, k)
        need -= k
        for v in self.adj[g]:
            if need == 0:
                break
            k = min(self.free[v], need)
            if k > 0:
                self.send(v, g, k)
                need -= k

    # ---- 3. 取り直す三角形の角を空ける(A-4) ----

    def step3_recycle(self):
        """使った三角形は、3つの角すべてで自分のユニットが0になったターンの終わりに、
        また取れる状態に戻る。取り直しを狙う三角形(recycle_candidates)の角が守る家になっていなければ、
        このターンはその3つの角に自分のユニットを残さない(次のターンに取り直す)。
        角にいるユニットが入ってよい隣の家へ出られない時は、その三角形はあきらめる。
        最後に、入ってはいけない家を避けた歩数 pd を計算する(4〜6 で使う)。"""
        for i in self.recycle_candidates():
            corners = self.tris[i].c
            if any(self.have[c] > 0 for c in corners):
                continue  # 守る家になっている角は空けられない
            added = [c for c in corners if not self.forbidden[c]]
            for c in added:
                self.forbidden[c] = True
            if not self.can_leave_all():
                for c in added:  # 出られないユニットがいるなら、この三角形はやめる
                    self.forbidden[c] = False
        self.compute_path_dist()

    def blocked(self, h):
        """このターンに入ってはいけない家(空ける家・囲まれる家)。"""
        return self.forbidden[h] or self.trap[h]

    def can_leave_all(self):
        """空ける家にいる自分のユニットが、全員、入ってよい隣の家へ出られるか。"""
        for h in range(self.n):
            if self.forbidden[h] and self.mu[h] > 0:
                if not any(not self.blocked(v) for v in self.adj[h]):
                    return False
        return True

    def compute_path_dist(self):
        """pd[c][h]: 家 h から家 c まで、入ってはいけない家を通らずに行く時の歩数。
        c から逆向きに BFS し、入ってはいけない家は「着く」ことはできても、そこから先へは広げない
        (出発する家は入ってはいけない家でもよいため)。"""
        n = self.n
        self.pd = []
        for c in range(n):
            d = [INF] * n
            d[c] = 0
            q = deque([c])
            while q:
                u = q.popleft()
                if u != c and self.blocked(u):
                    continue
                for v in self.adj[u]:
                    if d[v] == INF:
                        d[v] = d[u] + 1
                        q.append(v)
            self.pd.append(d)

    # ---- 4. 三角形を取りに行く(A-2) ----

    def step4_capture(self):
        """取れる三角形のうち、「取ると完成する三角形の数 ÷ かかる手間」が一番大きいものから順に、
        自由なユニットを角へ送る。角を共有する三角形はまとめて完成するので、
        その数(相手の三角形は奪うと差が2点つくので2倍)を得点として数える(A-2)。"""
        n = self.n
        tris = self.tris
        is_target = [False] * len(tris)
        for i, t in enumerate(tris):
            if t.owner != 0 and t.me_can == 1 and not any(self.forbidden[c] for c in t.c):
                is_target[i] = True
        # 三角形ごとに、角を共有する目標の三角形(自分も含む、番号順)
        near = []
        for i in range(len(tris)):
            mark = [False] * len(tris)
            for c in tris[i].c:
                for j in self.tris_of[c]:
                    mark[j] = True
            near.append([j for j in range(len(tris)) if mark[j] and is_target[j]])

        picked = [False] * len(tris)
        while sum(self.free) > 0:
            best, best_gain, best_cost = -1, 0, 0
            for i in range(len(tris)):
                if not is_target[i] or picked[i]:
                    continue
                cost = self.capture_cost(i)
                if cost == 0 or cost >= INF:
                    continue  # もう取れる予定 / 届かない
                gain = 0
                for j in near[i]:
                    if all(self.have[c] >= self.need_cap(c) or c in tris[i].c for c in tris[j].c) \
                            and not all(self.have[c] >= self.need_cap(c) for c in tris[j].c):
                        gain += 2 if tris[j].owner == 1 else 1
                # gain / cost の大きい方。同じなら手間の小さい方、それも同じなら番号の小さい方
                if best == -1 or gain * best_cost > best_gain * cost or \
                        (gain * best_cost == best_gain * cost and cost < best_cost):
                    best, best_gain, best_cost = i, gain, cost
            if best == -1:
                break
            picked[best] = True
            for c in tris[best].c:
                while self.have[c] < self.need_cap(c):
                    h = self.nearest_free(c)
                    if h == -1:
                        break
                    self.send(h, c, 1)

    def capture_cost(self, i):
        """角ごとに「足りないユニット数 × (一番近い自由なユニットからの距離 + 1)」の合計(v1 と同じ)。"""
        cost = 0
        for c in self.tris[i].c:
            if self.trap[c]:
                return INF  # 囲まれる家には入らない
            deficit = self.need_cap(c) - self.have[c]
            if deficit <= 0:
                continue
            h = self.nearest_free(c)
            if h == -1:
                return INF
            cost += deficit * (self.pd[c][h] + 1)
        return cost

    # ---- 5. 余ったユニットを動かす ----

    def step5_leftover(self):
        """余ったユニットは、自分のものでない一番近い家へ向かう(v1 と同じ)。
        行き先がなく、空ける家にいるユニットは、空けない隣の家へどく。"""
        n = self.n
        for h in range(n):
            k = self.free[h]
            if k <= 0:
                continue
            best = -1
            for x in range(n):
                if x == h or self.blocked(x) or self.owner(x) == 0 or self.pd[x][h] >= INF:
                    continue
                if best == -1 or (self.pd[x][h], self.ou[x]) < (self.pd[best][h], self.ou[best]):
                    best = x
            if best == -1 and self.blocked(h):
                for v in self.adj[h]:
                    if not self.blocked(v):
                        best = v
                        break
            if best != -1:
                self.send(h, best, k)

    # ---- 6. 移動を MOVE コマンドにする ----

    def next_step(self, h, c):
        """h から c へ1歩進む時の行き先。審判は「最短経路上の隣の家のうち番号が一番小さい家」へ
        動かすが、空ける家(forbidden)と囲まれる家(trap)は通らないように、自分で隣の家を選んで指定する。"""
        d = self.pd[c]  # 入ってはいけない家を通らない歩数
        if d[h] < INF:
            for v in self.adj[h]:
                if d[v] == d[h] - 1 and (v == c or not self.blocked(v)):
                    return v
        if self.blocked(h):  # 入ってはいけない家にいるなら、どこでもいいのでどく
            for v in self.adj[h]:
                if not self.blocked(v):
                    return v
        return -1

    def step6_move_commands(self):
        cmds = []
        agg = []      # [(出発, 1歩先), 数] を最初に出てきた順に
        index = {}
        for h, c in self.moves:
            v = self.next_step(h, c)
            if v == -1:
                continue
            key = (h, v)
            if key in index:
                agg[index[key]][1] += 1
            else:
                index[key] = len(agg)
                agg.append([key, 1])
        for (h, v), k in agg:
            cmds.append(f"MOVE {h} {v} {k}")
        return cmds

    # ---- 7. SPAWN コマンドを出す ----

    def step7_spawn_commands(self):
        """出す角は、取りに行く三角形に一番近い角(空ける家は避ける。全部空けるなら出さない)。"""
        n = self.n
        target_house = [False] * n
        for t in self.tris:
            if t.owner != 0 and t.me_can == 1:
                for c in t.c:
                    target_house[c] = True
        cmds = []
        for i in self.spawns:
            t = self.tris[i]
            best, best_d = -1, INF
            for c in sorted(t.c):
                if self.forbidden[c]:
                    continue
                d = INF
                for x in range(n):
                    if target_house[x] and self.dist[c][x] < d:
                        d = self.dist[c][x]
                if best == -1 or d < best_d:
                    best, best_d = c, d
            if best == -1:
                continue
            others = [c for c in t.c if c != best]
            cmds.append(f"SPAWN {best} {others[0]} {others[1]}")
        return cmds


def main():
    n = int(input())
    for _ in range(n):
        input()
    turn = 0
    while True:
        turn += 1
        try:
            g = Game(n, turn)
        except EOFError:
            return
        g.step1_choose_spawns()
        g.step2_guards()
        g.step3_recycle()
        g.step4_capture()
        g.step5_leftover()
        cmds = g.step6_move_commands() + g.step7_spawn_commands()
        print(";".join(cmds) if cmds else "WAIT", flush=True)


if __name__ == "__main__":
    main()
