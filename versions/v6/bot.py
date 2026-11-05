"""Fall Challenge 2026 bot v6(読む用の Python 版)。

(v6)相手の動きの予測をやめた(v3〜v5 は、自分と同じ計画を相手の側から行って相手の動きを予測していた)。
代わりに手順 7 の点数を、盤面の局所的な部分(家、固まり、三角形)ごとの評価の合計 1 つにした。相手の
ユニットは「今いる所から何ができるか」で数える: このターンに囲める自分の固まり、取れる自分の三角形、
次のターンに ATTACK できる家。重みは Gold のランキング戦(tests/board_study.py)と手元の評価で決めた。

提出するのは C++ 版(bot.cpp)。この Python 版は同じロジックを読みやすく書いたもので、
関数の分け方・手順の番号・タイブレークの順を bot.cpp とそろえている(動かしてのテストはしていない)。
手順 7 の局所探索は乱数(C++ は mt19937)を使うので、同じ盤面でも C++ 版と同じ手になるとは限らない。
C++ 版の点数の計算は 64 ビットのマスクで速くしてある(evalFast。点数は evalWith と同じ)。

1ターンの手順:
  1. ATTACK を決める(Silver = 審判のリーグレベル2 で使える)
  2. SPAWN に使う三角形を決める
  3. 守る家を決める
  4. 使った三角形の角を空ける(取り直せるようにする)
  5. 三角形を取りに行く(角は「そこに立つ」か「隣の家すべてを押さえる」で自分のものになる)
  6. 余ったユニットを1体ずつ散らす
  7. 各ユニットの「このターンの1歩」を局所探索で良くする(ターンの終わりの盤面を、相手のユニットは今の
     位置のまま審判と同じ規則で採点し、相手が今いる所からできること(囲む・取る・ATTACK)を足す)
  8. コマンドを出す
"""
import random
import sys
import time
from collections import deque

INF = 10**9
MAX_TURN = 200
SAFE_DIST = 2       # 相手のユニットがこの歩数以内にいる角は「危ない角」
RECYCLE_COST = 2    # 使った三角形を取り直すまでに失う点
RISKY_COST = 8      # 同じく、危ない三角形(取り直す前に取られるかもしれない)
UNIT_GAIN_DIV = 3   # ユニット1体は (残りターン) / 3 点くらい稼ぐ
DEMAND_MUL = 3      # 「ユニットは足りている」= 3 × (取れる三角形の数 + 相手のユニット数)
USE_ATTACK = True   # Silver(レベル2)では ATTACK が使える
ATTACK_MIN = 4      # 相手のユニットがこの数以上いる家を ATTACK する
MAX_STACK = 3       # 余ったユニット: 1つの家に向かうのはこの数まで
# 手順 7 の採点の重み(C++ 版はローカルのテストで引数から変えられる)
W_TRI = 10          # 持っている三角形1つ(相手に取られた三角形1つは −)
W_READY = 4         # 使った三角形で、3つの角が空いた(また取れる)もの1つ
W_HOUSE = 1         # 自分のものの家1軒
W_KILL = 5          # 囲んで倒す相手のユニット1体
W_LOSS = 8          # 囲まれて失う自分のユニット1体
W_RISK = 0          # (v5。v6 では 0、W_SUR に置き換え)隣の家ごとに相手の1集団で数えた「囲まれうる」ユニット1体
# (v6)相手がこのターンに実際に囲める家にいる自分のユニット1体: 相手が1歩の動き(と SPAWN)で、その家の
# 隣の家すべてで自分より多くなれる(ホールの条件で確かめる)
W_SUR = 2
SUR_SPAWN = 1       # W_SUR で相手の SPAWN も数える(相手の三角形1つにつき、角の1つに1体)
W_TRISK = 0         # (v6)持っている三角形で、3つの角すべてを相手がこのターンに上回れるもの(試したが良くならず 0)
ATKR_FREE = 2       # W_ATKR は、相手が ATTACK できる家でこの数を超えるユニットを数える
W_ATKR = 3          # 相手が次のターンに ATTACK できる家に ATKR_FREE 体を超えて置いた時、超える1体ごと
W_NEAR = 1          # 次のターンに取れそうな三角形1つ(どの角も自分のものか、隣に自分のユニット)
NEAR_MISSING = 2    # W_NEAR で数えるのは、まだ自分のものでない角がこの数以下の三角形だけ
CAP_THREAT = 1      # 1: 角に送る数を、隣にいる相手の数にも合わせる
W_DIST = 1          # ユニットと、計画した目的地との距離 1歩ごと(v5 で 2 → 1)
SEARCH_MS = 40      # 手順 7 の持ち時間(ターンの始めから。v5 で 30 → 40)
TIME_SCALE = 100    # 手元のテスト用: 持ち時間の %(C++ 版の TIME_SCALE。12 で CodinGame 相当の計算量)


class Tri:
    def __init__(self, c, owner, me_can, op_can):
        self.c = c            # 3つの角
        self.owner = owner    # 0 = 自分、1 = 相手、-1 = なし
        self.me_can = me_can  # 自分が今取れるなら 1
        self.op_can = op_can


class Unit:
    """手順 7 で動かすユニット1体。from_ = 今いる家、target = 計画した目的地、at = このターンの行き先"""
    def __init__(self, from_, target, at):
        self.from_ = from_
        self.target = target
        self.at = at


class Input:
    """1ターン分の入力"""
    def read(self, n, lines):
        self.n = n
        self.my_score, self.op_score = map(int, next(lines).split())
        self.mu = [0] * n
        self.ou = [0] * n
        for _ in range(n):
            h, a, b = map(int, next(lines).split())
            self.mu[h] = a
            self.ou[h] = b
        self.adj = [[] for _ in range(n)]
        for _ in range(int(next(lines))):
            a, b = map(int, next(lines).split())
            self.adj[a].append(b)
            self.adj[b].append(a)
        for l in self.adj:
            l.sort()  # 隣の家を番号順に(審判と同じ)
        self.tris = []
        for _ in range(int(next(lines))):
            a, b, c, o, mc, oc = map(int, next(lines).split())
            self.tris.append((a, b, c, o, mc, oc))
        for _ in range(int(next(lines))):
            next(lines)  # linkable(Silver では 0 件)


class Game:
    # ---- 入力から、毎ターン最初に作る表 ----
    def init(self, inp, turn, swap):
        """swap = True なら盤面を相手の側から見る(相手の動きの予測に使う)"""
        n = inp.n
        self.n = n
        self.turn = turn
        self.my_score, self.op_score = (inp.op_score, inp.my_score) if swap else (inp.my_score, inp.op_score)
        self.mu = (inp.ou if swap else inp.mu)[:]
        self.ou = (inp.mu if swap else inp.ou)[:]
        self.adj = inp.adj
        self.tris = []
        for a, b, c, o, mc, oc in inp.tris:
            if swap:
                o = o if o == -1 else 1 - o
                mc, oc = oc, mc
            self.tris.append(Tri([a, b, c], o, mc, oc))
        self.eval_count = 0

        # 全点間の歩数(BFS)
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

        # 家ごとに、その家を角に持つ三角形
        self.tris_of = [[] for _ in range(n)]
        for i, t in enumerate(self.tris):
            for c in t.c:
                self.tris_of[c].append(i)

        # 一番近い相手のユニットまでの歩数
        self.opd = [INF] * n
        for h in range(n):
            for x in range(n):
                if self.ou[x] > 0 and self.dist[h][x] < self.opd[h]:
                    self.opd[h] = self.dist[h][x]

        self.my_units = sum(self.mu)
        self.op_units = sum(self.ou)

        # 罠: 隣の家すべてで、すでに相手のユニットの方が多い家(入るとこのターンに全滅)
        self.trap = [False] * n
        for h in range(n):
            if self.adj[h]:
                self.trap[h] = all(self.ou[v] > self.mu[v] for v in self.adj[h])

        # 計画の途中の状態
        self.free = self.mu[:]          # まだ行き先の決まっていないユニット数
        self.have = [0] * n             # ターンの終わりにその家にいる予定の数
        self.forbidden = [False] * n    # このターンに入らない家(空ける角)
        self.moves = []                 # (出発の家, 目的地) を1体ずつ
        self.spawns = []                # SPAWN に使う三角形
        self.attacks = []               # (三角形, ATTACK する家)
        self.used_tri = [False] * len(self.tris)  # このターンに使う三角形

    # ---- 小さな道具 ----
    def owner(self, h):
        """家の持ち主(審判と同じ規則): 0 = 自分、1 = 相手、-1 = なし"""
        if self.adj[h]:
            if all(self.mu[v] > self.ou[v] for v in self.adj[h]):
                return 0
            if all(self.ou[v] > self.mu[v] for v in self.adj[h]):
                return 1
        if self.mu[h] > self.ou[h]:
            return 0
        if self.ou[h] > self.mu[h]:
            return 1
        return -1

    def threat(self, h):
        """家 h とその隣にいる相手のユニットの最大数"""
        return max([self.ou[h]] + [self.ou[v] for v in self.adj[h]])

    def danger_corners(self, i):
        return sum(1 for c in self.tris[i].c if self.opd[c] <= SAFE_DIST)

    def safe(self, i):
        """相手が三角形を取るには2つ以上の角にユニットが要る。危ない角が1つ以下なら安全"""
        return self.danger_corners(i) < 2

    def need_cap(self, h):
        if CAP_THREAT:
            return max(1, self.ou[h] + 1, self.threat(h))
        return max(1, self.ou[h] + 1)

    def need_sur(self, h):
        """角を囲んで取る時、隣の家に置く数"""
        return max(1, self.ou[h] + 1)

    def need_guard(self, h):
        return max(1, self.threat(h) + 1)

    def recycle_candidates(self):
        """使った三角形(このターンに使うものを含む)。相手が2つ以上の角のすぐ隣にいるものは除く"""
        res = []
        for i, t in enumerate(self.tris):
            if (t.owner == -1 and t.me_can == 0) or self.used_tri[i]:
                close = sum(1 for c in t.c if self.opd[c] <= 1)
                if close < 2:
                    res.append(i)
        return res

    def nearest_free(self, c):
        """c に一番近い、行き先の決まっていないユニットのいる家(同じ距離なら番号の小さい家)"""
        best = -1
        for h in range(self.n):
            if self.free[h] > 0 and self.pd[c][h] < INF and (best == -1 or self.pd[c][h] < self.pd[c][best]):
                best = h
        return best

    def send(self, h, c, k):
        """家 h の k 体を、ターンの終わりに c にいる予定にする"""
        self.free[h] -= k
        self.have[c] += k
        for _ in range(k):
            if h != c:
                self.moves.append((h, c))

    # ---- 1. ATTACK を決める ----
    def step1_attacks(self):
        """自分の三角形の3つの角に、動かさないユニットが1体ずつあれば、角の隣の家の相手を全滅させられる。
        相手が ATTACK_MIN 体以上いる家だけ狙う(3体と三角形1つを使うので、少ない相手には割に合わない)"""
        if not USE_ATTACK:
            return
        hit = [False] * self.n
        while True:
            bt, bh, bv = -1, -1, 0
            for i, t in enumerate(self.tris):
                if t.owner != 0 or self.used_tri[i]:
                    continue
                if any(self.free[c] < 1 for c in t.c):
                    continue
                for h in range(self.n):
                    if hit[h] or self.ou[h] < ATTACK_MIN:
                        continue
                    if not any(h in self.adj[c] for c in t.c):
                        continue
                    if self.ou[h] > bv:
                        bt, bh, bv = i, h, self.ou[h]
            if bt == -1:
                break
            self.used_tri[bt] = True
            hit[bh] = True
            for c in self.tris[bt].c:
                self.free[c] -= 1  # この3体は ATTACK で使われる
            self.attacks.append((bt, bh))

    # ---- 2. SPAWN に使う三角形を決める ----
    def step2_choose_spawns(self):
        """損(三角形の点が止まる)と得(ユニット1体が残りターンで稼ぐ点)を比べる"""
        rem = MAX_TURN - self.turn
        target_house = [False] * self.n
        capturable = 0
        for t in self.tris:
            if t.owner != 0 and t.me_can == 1:
                capturable += 1
                for c in t.c:
                    target_house[c] = True
        demand = DEMAND_MUL * (capturable + self.op_units)

        cands = []
        for i, t in enumerate(self.tris):
            if t.owner != 0 or self.used_tri[i]:
                continue
            travel = min([self.dist[c][x] for c in t.c for x in range(self.n) if target_house[x]] + [INF])
            cands.append((travel, i))
        cands.sort()

        for travel, i in cands:
            if self.my_units + len(self.spawns) >= demand:
                break
            if travel >= INF:
                travel = 0
            gain = (rem - travel) // UNIT_GAIN_DIV
            cost = RECYCLE_COST if self.safe(i) else RISKY_COST
            if gain > cost:
                self.spawns.append(i)
                self.used_tri[i] = True

    # ---- 3. 守る家を決める ----
    def step3_guards(self):
        """危ない三角形(危ない角が2つ以上)の角を1つだけ守る。1軒で多くの三角形を守れる家を優先"""
        T = len(self.tris)
        recycle_corner = [False] * self.n
        for i in self.recycle_candidates():
            for c in self.tris[i].c:
                recycle_corner[c] = True

        uncovered = [i for i in range(T)
                     if self.tris[i].owner == 0 and not self.used_tri[i] and not self.safe(i)]
        covered = [False] * T
        while True:
            is_left = [False] * T
            for i in uncovered:
                if not covered[i]:
                    is_left[i] = True
            if not any(is_left):
                break
            cand = [False] * self.n
            for i in range(T):
                if is_left[i]:
                    for c in self.tris[i].c:
                        cand[c] = True
            best, best_key = -1, None
            for g in range(self.n):
                if not cand[g] or self.trap[g]:
                    continue
                need = self.need_guard(g)
                avail = self.free[g] + sum(self.free[v] for v in self.adj[g])
                if avail < need:
                    continue  # このターンに集められない
                cover = sum(1 for i in self.tris_of[g] if is_left[i])
                key = (0 if recycle_corner[g] else 1, cover * 1000 // need, min(self.free[g], need), -g)
                if best == -1 or key > best_key:
                    best, best_key = g, key
            if best == -1:
                break
            self.place_guard(best, self.need_guard(best))
            for i in self.tris_of[best]:
                covered[i] = True

        # 守り手を集められなかった三角形: ユニットの一番多い角(罠でない)に、いる分を残す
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
        """g に need 体を集める: g にいる分から、次に隣の家から番号順に"""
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

    # ---- 4. 使った三角形の角を空ける ----
    def step4_recycle(self):
        """使った三角形は、3つの角すべてから自分のユニットがいなくなったターンの終わりに、また取れる。
        このターンに使う三角形も入れる(次のターンには、どのみち角を空ける必要がある)"""
        for i in self.recycle_candidates():
            t = self.tris[i]
            if any(self.have[c] > 0 for c in t.c):
                continue  # 守っている角は空けられない
            added = []
            for c in t.c:
                if not self.forbidden[c]:
                    self.forbidden[c] = True
                    added.append(c)
            if not self.can_leave_all():
                for c in added:
                    self.forbidden[c] = False  # 外へ出られないユニットがいる: この三角形はあきらめる
        self.compute_path_dist()

    def blocked(self, h):
        """このターンに入らない家(空ける角、罠)"""
        return self.forbidden[h] or self.trap[h]

    def can_leave_all(self):
        for h in range(self.n):
            if self.forbidden[h] and self.free[h] > 0:
                if not any(not self.blocked(v) for v in self.adj[h]):
                    return False
        return True

    def compute_path_dist(self):
        """pd[c][h]: 入らない家を通らずに h から c へ行く歩数(c から BFS。入らない家は、たどり着けるが先へ広げない)"""
        self.pd = []
        for c in range(self.n):
            d = [INF] * self.n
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

    # ---- 5. 三角形を取りに行く ----
    # 角はターンの終わりに、(a) 十分な数で立っているか、(b) 隣の家すべてで自分のユニットの方が多ければ自分のもの
    def secured_occ(self, c):
        return self.have[c] >= self.need_cap(c)

    def secured_sur(self, c):
        return bool(self.adj[c]) and all(self.have[v] >= self.need_sur(v) for v in self.adj[c])

    def secured(self, c):
        return self.secured_occ(c) or self.secured_sur(c)

    def fill_cost(self, h, need):
        """家 h に need 体そろえる手間 = 足りない数 × (一番近い自由なユニットからの歩数 + 1)"""
        if self.blocked(h):
            return INF
        deficit = need - self.have[h]
        if deficit <= 0:
            return 0
        f = self.nearest_free(h)
        if f == -1:
            return INF
        return deficit * (self.pd[h][f] + 1)

    def sur_cost(self, c, s1, s2):
        """角 c を囲んで取る手間。s1, s2(ほかの2つの角)は別に数えるので除く"""
        if not self.adj[c]:
            return INF
        cost = 0
        for v in self.adj[c]:
            if v == s1 or v == s2:
                continue
            cost += self.fill_cost(v, self.need_sur(v))
            if cost >= INF:
                return INF
        return cost

    def capture_cost(self, i):
        """三角形 i を取る一番安いやり方: (手間, 囲んで取る角の番号 or -1)。
        3つの角すべてに立つか、2つの角に立って残り1つを囲む"""
        t = self.tris[i]
        occ = []
        for c in t.c:
            if self.secured(c):
                occ.append(0)
            elif self.trap[c] or self.forbidden[c]:
                occ.append(INF)
            else:
                occ.append(self.fill_cost(c, self.need_cap(c)))
        best, sur = INF, -1
        if all(o < INF for o in occ):
            best = sum(occ)
        for k in range(3):
            a, b = t.c[(k + 1) % 3], t.c[(k + 2) % 3]
            if occ[(k + 1) % 3] >= INF or occ[(k + 2) % 3] >= INF:
                continue
            if self.secured(t.c[k]):
                continue
            s = self.sur_cost(t.c[k], a, b)
            if s >= INF:
                continue
            tot = occ[(k + 1) % 3] + occ[(k + 2) % 3] + s
            if tot < best:
                best, sur = tot, k
        return best, sur

    def fill(self, h, need):
        while self.have[h] < need:
            f = self.nearest_free(h)
            if f == -1:
                break
            self.send(f, h, 1)

    def step5_capture(self):
        """得 ÷ 手間 が一番大きい三角形から順に、ユニットを割り当てる。
        得 = その三角形の角をそろえると完成する三角形の数(角を共有するものも数える。相手の三角形は2倍)"""
        T = len(self.tris)
        is_target = [t.owner != 0 and t.me_can == 1 for t in self.tris]
        near_t = []
        for i in range(T):
            mark = set()
            for c in self.tris[i].c:
                mark.update(self.tris_of[c])
            near_t.append([j for j in range(T) if j in mark and is_target[j]])

        picked = [False] * T
        while sum(self.free) > 0:
            best, best_sur, best_gain, best_cost = -1, -1, 0, 0
            for i in range(T):
                if not is_target[i] or picked[i]:
                    continue
                cost, sur = self.capture_cost(i)
                if cost == 0 or cost >= INF:
                    continue
                gain = 0
                ti = self.tris[i]
                for j in near_t[i]:
                    all_after = all(self.secured(c) or c in ti.c for c in self.tris[j].c)
                    all_now = all(self.secured(c) for c in self.tris[j].c)
                    if all_after and not all_now:
                        gain += 2 if self.tris[j].owner == 1 else 1
                # 得 / 手間 が大きい方。同じなら手間の小さい方、さらに同じなら番号の小さい方
                if (best == -1 or gain * best_cost > best_gain * cost
                        or (gain * best_cost == best_gain * cost and cost < best_cost)):
                    best, best_sur, best_gain, best_cost = i, sur, gain, cost
            if best == -1:
                break
            picked[best] = True
            t = self.tris[best]
            for k in range(3):
                c = t.c[k]
                if k == best_sur or self.secured(c):
                    continue
                self.fill(c, self.need_cap(c))
            if best_sur != -1:
                c = t.c[best_sur]
                if not self.secured(c):
                    for v in self.adj[c]:
                        self.fill(v, self.need_sur(v))

    # ---- 6. 余ったユニットを1体ずつ散らす ----
    def step6_leftover(self):
        """1体ずつ、まだ自分のものでない一番近い家へ。1つの家に向かうのは MAX_STACK 体まで"""
        claimed = [0] * self.n
        for h in range(self.n):
            while self.free[h] > 0:
                best = -1
                for x in range(self.n):
                    if x == h or self.blocked(x) or self.owner(x) == 0 or self.pd[x][h] >= INF:
                        continue
                    if self.have[x] + claimed[x] >= MAX_STACK:
                        continue
                    if best == -1 or (self.pd[x][h], claimed[x], self.ou[x]) < (self.pd[best][h], claimed[best], self.ou[best]):
                        best = x
                if best == -1 and self.blocked(h):
                    for v in self.adj[h]:
                        if not self.blocked(v):
                            best = v
                            break
                if best == -1:
                    self.send(h, h, self.free[h])  # その場に残る
                    break
                claimed[best] += 1
                self.send(h, best, 1)

    # ---- 7. 各ユニットのこのターンの1歩を、局所探索で良くする ----
    # ここまでの計画で、各ユニットには目的地がある。ここでは各ユニットの本当の1歩(残るか隣の家か)と
    # 各 SPAWN の角を選び直して、ターンの終わりの盤面の点数を最大にする。点数は審判と同じ規則で計算する
    # (相手のユニットは動かないと仮定):
    #   持っている三角形、また取れるようになる使った三角形、自分のものの家、囲んで倒す相手 − 囲まれる自分、
    #   このターンの相手の動きで囲まれうるユニット、ATTACK されうる固まり、次のターンに取れそうな三角形、
    #   計画した目的地までの距離(遠くの計画を崩さないため)
    def next_step(self, h, c):
        """h から c へ、入らない家を通らない1歩(隣の家を自分で指定する)"""
        d = self.pd[c]
        if d[h] < INF:
            for v in self.adj[h]:
                if d[v] == d[h] - 1 and (v == c or not self.blocked(v)):
                    return v
        if self.blocked(h):
            for v in self.adj[h]:
                if not self.blocked(v):
                    return v
        return -1

    def spawn_corner_first(self, i):
        """SPAWN の角の最初の案: 取れる三角形に一番近い角(罠は避ける)"""
        target_house = [False] * self.n
        for t in self.tris:
            if t.owner != 0 and t.me_can == 1:
                for c in t.c:
                    target_house[c] = True
        best, best_d = -1, INF
        for k in range(3):
            c = self.tris[i].c[k]
            if self.trap[c]:
                continue
            d = min([self.dist[c][x] for x in range(self.n) if target_house[x]] + [INF])
            if best == -1 or d < best_d or (d == best_d and c < self.tris[i].c[best]):
                best, best_d = k, d
        return 0 if best == -1 else best

    def build_units(self):
        n = self.n
        self.spent = [0] * n
        self.attacked = [False] * n
        for i, h in self.attacks:
            for c in self.tris[i].c:
                self.spent[c] += 1
            self.attacked[h] = True
        left = [self.mu[h] - self.spent[h] for h in range(n)]
        self.units = []
        for frm, tgt in self.moves:
            if left[frm] <= 0:
                continue
            v = self.next_step(frm, tgt)
            if v == -1:
                v = frm
            left[frm] -= 1
            self.units.append(Unit(frm, tgt, v))
        for h in range(n):
            for _ in range(left[h]):
                self.units.append(Unit(h, h, h))
        self.spawn_at = [self.spawn_corner_first(i) for i in self.spawns]

        # (v6) 相手が今いる所からできること(相手は今いる家から動く。こちらの ATTACK で倒す分は除く):
        # このターンに届く家、SPAWN、次のターンの ATTACK
        self.op0 = [0 if self.attacked[h] else self.ou[h] for h in range(n)]
        op = self.op0
        self.spawn_op = [0] * n  # 家 v を角に持つ相手の三角形の数(1つにつき1体 SPAWN できる)
        if SUR_SPAWN:
            for t in self.tris:
                if t.owner == 1:
                    for c in t.c:
                        self.spawn_op[c] += 1
        # op_reach[v]: このターンの終わりに v に立てる相手のユニットの最大(v とその隣の相手すべてが入り、
        # v を角に持つ相手の三角形1つにつき1体 SPAWN する)
        self.op_reach = [op[v] + self.spawn_op[v] + sum(op[w] for w in self.adj[v]) for v in range(n)]
        # 家 v に届く相手のユニットがいる家(v と v の隣のうち、相手のユニットがいる家)
        self.src = [{w for w in [v] + self.adj[v] if op[w] > 0} for v in range(n)]
        # 相手の三角形が次のターンに ATTACK できる家(3つの角に相手のユニットがいる三角形の角の隣)
        self.attackable = [False] * n
        for t in self.tris:
            if t.owner != 1 or any(op[c] < 1 for c in t.c):
                continue
            for c in t.c:
                for v in self.adj[c]:
                    self.attackable[v] = True

    # ---- 手順 7 の盤面の評価(大きいほど良い) ----
    # ターンの終わりの盤面(相手のユニットは今の位置)を、局所的な部分(家、固まり、三角形)ごとに数えて足す:
    #   W_TRI    持っている三角形(相手の三角形は −)
    #   W_READY  使った三角形で、3つの角が空いた(また取れる)もの
    #   W_HOUSE  自分の家
    #   W_KILL   囲んで倒す相手のユニット(相手が動かない場合)/ W_LOSS 囲まれて失う自分のユニット
    #   W_NEAR   次のターンに取れそうな三角形(どの角も自分のものか、隣に自分のユニット)
    #   W_SUR    相手がこのターンに実際に囲める家にいる自分のユニット(surroundable)
    #   W_ATKR   相手の三角形が次のターンに ATTACK できる家で、ATKR_FREE 体を超える1体
    #   W_TRISK  持っている三角形で、3つの角すべてを相手がこのターンに上回れるもの(op_reach)
    #   W_DIST   ユニットと、計画した目的地との距離 1歩(長い目で見た計画を保つ)
    def evaluate(self):
        n = self.n
        my = [0] * n
        base = 0
        for u in self.units:
            my[u.at] += 1
            base -= W_DIST * self.dist[u.at][u.target]
        for k, i in enumerate(self.spawns):
            my[self.tris[i].c[self.spawn_at[k]]] += 1
        self.eval_count += 1
        return base + self.eval_with(my)

    def surroundable(self, h, my):
        """(v6) 相手はこのターンに、家 h の自分のユニットを囲めるか。h の隣の家 v それぞれに、ターンの終わりに
        my[v] + 1 体の相手が要る。家 w の相手のユニットは w か w の隣で終われ、相手の三角形はそれぞれ角の
        1つに1体 SPAWN できる。ホールの条件により、隣の家のどの組 S でも「S に届く相手のユニット + S の
        SPAWN」が「S で要る数」以上なら囲める(同じ三角形の 2 つの角が S にあると 2 回数える: 少し慎重め)"""
        vs = self.adj[h]
        k = len(vs)
        if k == 0 or k > 12:
            return False
        for v in vs:
            if self.op_reach[v] < my[v] + 1:  # 隣の家 1 つだけで足りない(ほとんどはここで決まる)
                return False
        for m in range(1, 1 << k):
            if m & (m - 1) == 0:
                continue  # 1 つだけの組は上で確かめた
            need = sp = 0
            sup = set()
            for i in range(k):
                if m >> i & 1:
                    need += my[vs[i]] + 1
                    sp += self.spawn_op[vs[i]]
                    sup |= self.src[vs[i]]
            if sum(self.op0[w] for w in sup) + sp < need:
                return False
        return True

    def eval_with(self, my):
        """自分のユニットが my の位置でターンを終えた時の盤面の点数(相手のユニットは今の位置 op0)"""
        n = self.n
        op = self.op0
        # 囲まれたユニットが死ぬ(1ターンに1回)
        adv_me = [my[h] > op[h] for h in range(n)]
        adv_op = [op[h] > my[h] for h in range(n)]
        lost = killed = 0
        my2, op2 = my[:], op[:]
        for h in range(n):
            if not self.adj[h]:
                continue
            if my[h] > 0 and all(adv_op[v] for v in self.adj[h]):
                lost += my[h]
                my2[h] = 0
            if op[h] > 0 and all(adv_me[v] for v in self.adj[h]):
                killed += op[h]
                op2[h] = 0
        # そのあとの家の持ち主
        own = [-1] * n
        houses = 0
        for h in range(n):
            o = -1
            if self.adj[h]:
                if all(my2[v] > op2[v] for v in self.adj[h]):
                    o = 0
                elif all(op2[v] > my2[v] for v in self.adj[h]):
                    o = 1
            if o == -1:
                if my2[h] > op2[h]:
                    o = 0
                elif op2[h] > my2[h]:
                    o = 1
            own[h] = o
            if o == 0:
                houses += 1
        # 三角形
        held = ready = theirs = near_tri = tri_risk = 0
        for i, t in enumerate(self.tris):
            owner = -1 if self.used_tri[i] else t.owner
            me_can = False if self.used_tri[i] else t.me_can == 1
            empty_me = all(my2[c] == 0 for c in t.c)
            empty_op = all(op2[c] == 0 for c in t.c)
            can_me = (owner != 0) if owner != -1 else (me_can or empty_me)
            can_op = (owner != 1) if owner != -1 else (t.op_can == 1 or empty_op)
            all_me = all(own[c] == 0 for c in t.c)
            all_op = all(own[c] == 1 for c in t.c)
            o = owner
            if can_me and all_me:
                o = 0
            if can_op and all_op:
                o = 1
            if o == 0:
                held += 1
                # (v6) 3つの角すべてを、相手がこのターンに上回れる
                if W_TRISK > 0 and all(self.op_reach[c] > my2[c] for c in t.c):
                    tri_risk += 1
            elif o == 1:
                theirs += 1
            elif not me_can and empty_me:
                ready += 1
            # 次のターンに取れそうか: どの角も自分のものか、隣に自分のユニットがいる
            if W_NEAR > 0 and o != 0 and (can_me or empty_me):
                missing = sum(1 for c in t.c if own[c] != 0)
                if missing <= NEAR_MISSING and all(own[c] == 0 or any(my2[v] > 0 for v in self.adj[c]) for c in t.c):
                    near_tri += 1
        # (v5)隣の家ごとに相手の1集団で数えた「囲まれうる」ユニット(v6 では使わない。W_RISK = 0)
        risky = 0
        if W_RISK > 0:
            for h in range(n):
                if my2[h] == 0 or not self.adj[h]:
                    continue
                if all(op2[v] + max([0] + [op2[w] for w in self.adj[v]]) > my2[v] for v in self.adj[h]):
                    risky += my2[h]
        # (v6)相手がこのターンに実際に囲めるユニット
        sur = 0
        if W_SUR > 0:
            for h in range(n):
                if my2[h] > 0 and self.surroundable(h, my):
                    sur += my2[h]
        # 次のターンの ATTACK: 相手の三角形の隣の固まりは、まとめて消される
        exposed = 0
        if W_ATKR > 0:
            for h in range(n):
                if self.attackable[h] and my2[h] > ATKR_FREE:
                    exposed += my2[h] - ATKR_FREE
        return (W_TRI * (held - theirs) + W_READY * ready + W_HOUSE * houses + W_KILL * killed
                - W_LOSS * lost + W_NEAR * near_tri - W_RISK * risky - W_SUR * sur - W_ATKR * exposed
                - W_TRISK * tri_risk)

    def step7_refine(self, deadline):
        """まず1体ずつの変更(sweep)、そのあと時間いっぱい、2〜3体を同時に変える(一緒に動いた時だけ得になる手、
        たとえば角の隣の家をすべて押さえる手)。点数が上がれば採用する"""
        cur = self.sweep(deadline)
        if not self.units:
            return
        rng = random.Random(12345 + self.turn)
        it = 0
        while True:
            if it % 16 == 0 and time.perf_counter() >= deadline:
                break
            it += 1
            k = 2 + rng.randrange(2)
            undo = []
            for _ in range(k):
                ui = rng.randrange(len(self.units))
                u = self.units[ui]
                opt = rng.randrange(len(self.adj[u.from_]) + 1)
                undo.append((ui, u.at))
                u.at = u.from_ if opt == 0 else self.adj[u.from_][opt - 1]
            s = self.evaluate()
            if s > cur:
                cur = self.sweep(deadline)
            else:
                for ui, at in reversed(undo):
                    self.units[ui].at = at

    def sweep(self, deadline):
        """1つずつの変更で、点数が上がらなくなるまで繰り返す。点数を返す"""
        cur = self.evaluate()
        improved = True
        # (v5) 出発・目的地・行き先が同じユニットは入れ替えても同じ。1体で改善がなければ、
        # 何かが変わるまで残りは飛ばす(結果は同じで、評価の回数が減る)
        tried = set()
        while improved and time.perf_counter() < deadline:
            improved = False
            tried.clear()
            for k, u in enumerate(self.units):
                key = (u.from_, u.target, u.at)
                if key in tried:
                    continue
                keep = u.at
                best_at, best = keep, cur
                for v in [u.from_] + self.adj[u.from_]:
                    if v == keep:
                        continue
                    u.at = v
                    s = self.evaluate()
                    if s > best:
                        best, best_at = s, v
                u.at = best_at
                if best_at != keep:
                    cur = best
                    improved = True
                    tried.clear()
                else:
                    tried.add(key)
                if k % 8 == 7 and time.perf_counter() >= deadline:
                    break
            for k in range(len(self.spawns)):
                keep = self.spawn_at[k]
                best_at, best = keep, cur
                for c in range(3):
                    if c == keep:
                        continue
                    self.spawn_at[k] = c
                    s = self.evaluate()
                    if s > best:
                        best, best_at = s, c
                self.spawn_at[k] = best_at
                if best_at != keep:
                    cur = best
                    improved = True
                    tried.clear()
        return cur

    # ---- 8. コマンドを出す ----
    def step8_commands(self):
        cmds = []
        agg = {}  # (出発, 行き先) -> 数(最初に出た順)
        for u in self.units:
            if u.at == u.from_:
                continue
            agg[(u.from_, u.at)] = agg.get((u.from_, u.at), 0) + 1
        for (a, b), k in agg.items():
            cmds.append(f"MOVE {a} {b} {k}")
        for i, h in self.attacks:
            t = self.tris[i]
            cmds.append(f"ATTACK {t.c[0]} {t.c[1]} {t.c[2]} {h}")
        for k, i in enumerate(self.spawns):
            t = self.tris[i]
            a = self.spawn_at[k]
            cmds.append(f"SPAWN {t.c[a]} {t.c[(a + 1) % 3]} {t.c[(a + 2) % 3]}")  # 1番目の角に出る
        return cmds


def plan_turn(inp, turn, deadline):
    """こちらのこのターンを、deadline までの時間で計画する(v6: 相手の予測はしない)"""
    g = Game()
    g.init(inp, turn, False)
    g.step1_attacks()
    g.step2_choose_spawns()
    g.step3_guards()
    g.step4_recycle()
    g.step5_capture()
    g.step6_leftover()
    g.build_units()
    g.step7_refine(deadline)
    return g


def main():
    lines = iter(sys.stdin.readline, "")
    n = int(next(lines))
    for _ in range(n):
        next(lines)  # 家の座標は使わない
    turn = 0
    while True:
        turn += 1
        inp = Input()
        try:
            inp.read(n, lines)
        except StopIteration:
            return
        start = time.perf_counter()
        budget = (0.4 if turn == 1 else SEARCH_MS / 1000) * TIME_SCALE / 100
        # 1〜7. こちらのターンを計画する
        g = plan_turn(inp, turn, start + budget)
        cmds = g.step8_commands()
        print(";".join(cmds) if cmds else "WAIT", flush=True)


if __name__ == "__main__":
    main()
