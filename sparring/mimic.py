"""まね bot(Python 版、読む用)。Bronze・Silver 上位プレイヤーと、Gold で v4 に勝つ相手の動きをまねた練習相手。提出用ではない。

対戦テストには C++ 版(mimic.cpp)を使う。この Python 版は同じロジック・同じ手順の番号で書いた読む用で、
実行して C++ 版と一致するかは確かめていない。
もとにした調査: reports/2026-11-03_E21_top_bots_study.md(Bronze)、reports/2026-11-03_E22_silver_top_study.md(Silver)

Silver 上位型(下の TopEngine。手順 S0〜S8):
    python sparring/mimic.py --style mimic_silver           ArturBieniek・DomiKo 型: 使える三角形は全部 SPAWN、ターン15から ATTACK
    python sparring/mimic.py --style mimic_silver_noattack  Arnaud.Net 型: 同じで ATTACK しない
    python sparring/mimic.py --style mimic_silver_banker    Shymohn 型: 持っている三角形が多いと点を貯める

Gold 型(同じ TopEngine に S1b ADD_PATH などを足した。リーグ3 = Gold で使う):
    python sparring/mimic.py --style mimic_gold         ターン8から ATTACK、リードしたら ADD_PATH、予測1段
    python sparring/mimic.py --style mimic_gold_saver   同じでターン14から SPAWN を半分に
    python sparring/mimic.py --style mimic_gold_strong  同じで予測2段(強い版)

Bronze 上位型の使い方(前の版):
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
    def __init__(self, n, turn, mu, ou, adj, tris, linkable=()):
        self.n, self.turn, self.mu, self.ou, self.adj, self.tris = n, turn, mu, ou, adj, tris
        self.linkable = list(linkable)  # つけられる道(Gold = リーグ3 のみ)
        self.add_used = 0  # この試合で自分が出した ADD_PATH の数(main が入れる)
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
        tris.append({"c": (a, b, c), "owner": owner, "me_can": mc == 1, "op_can": oc == 1})
    linkable = [tuple(map(int, input().split())) for _ in range(int(input()))]
    return State(n, turn, mu, ou, adj, tris, linkable)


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


# ===========================================================================
# Silver 上位型(mimic_silver など)。E-22 の調査(reports/2026-11-03_E22_silver_top_study.md)をもとにした。
# 盤面の計算と局所探索のしくみは v3(versions/v3/bot.py)と同じ形で、上位の動きに合わせて次を変えた:
#   - SPAWN: 持っている三角形のうち、2つ以上の角に自分のユニットがいるものは全部使う(上位は約 97%)
#   - ATTACK: ターン atk_turn 以降、相手のユニットが atk_min 体以上いる家に、1ターン1発まで
#   - 相手の動きの予測を2段にする: 「自分を予測して動く相手」を予測する(S0)。
#     v3 は「予測なしで動く相手」を予測するので、こちらが1段深い
#   - 行き先の安全条件(R1)は点数に入れられるが、既定は 0(入れると弱くなった。README を参照)
# 手順の番号(C++ 版の top:: と同じ):
#   S0 相手の動きを予測する   S1 ATTACK   S1b ADD_PATH(Gold 型)   S2 SPAWN する三角形   S3 守る家   S4 使った三角形の角を空ける
#   S5 三角形を取りに行く   S6 余ったユニットを1体ずつ散らす   S7 局所探索   S8 コマンド
# ===========================================================================
import random
import time

TOP_DEFAULTS = dict(
    spawn_min_corners=2,  # SPAWN する三角形: 自分のユニットがいる角の数がこれ以上
    spawn_rule=0,         # 0 = 使える三角形は全部、1 = banker(持っている数が多いと貯める)
    atk_turn=15,          # このターンから ATTACK する(0 = しない)
    atk_min=4,            # ATTACK する家の相手のユニット数(3 だと本物の2倍撃った)
    atk_mixed=1,          # 1 = 自分のユニットもいる家(入り混じった家)だけを撃つ
    atk_per_turn=1,       # 1ターンの ATTACK の上限
    w_tri=10, w_ready=4, w_house=1, w_kill=5, w_loss=8,
    w_unsafe=0,           # 行き先の安全条件(R1)を満たさない家のユニット(減点)
    w_risk=2, w_atkr=3, w_near=1, w_dist=2,
    w_stay=0,             # その場に残るユニット(減点)
    w_pred=60,            # 予測した相手の動きでの点数の重み(x10)
    w_pred0=30,           # 深さ 2 のとき、「予測なしで動く相手」の予測も足す重み(x10)
    pred_depth=2,         # 予測の深さ(0 = なし、1 = 相手は予測なし、2 = 相手も自分を予測する)
    search_ms=30, pred_share=30, max_stack=3, close_out=60,
    # Gold 上位型(mimic_gold)で足したもの
    add_path=0,           # 1 = ADD_PATH で自分の新しい三角形を作る(S1b)
    add_min_units=12,     # ADD_PATH: 自分のユニットがこの数以上で
    add_lead=0,           # ADD_PATH: 自分 - 相手のユニットがこの数以上
    add_per_turn=1,       # ADD_PATH: 1ターンの上限
    add_owned_pct=0,      # ADD_PATH: 全三角形のこの % 以上を持っている時だけ
    add_max=99,           # ADD_PATH: 1試合の上限
    spawn_late_turn=0,    # このターンから、使える三角形の spawn_late_pct % だけ SPAWN(0 = しない)
    spawn_late_pct=100,
)

_GOLD = {"atk_turn": 8, "atk_min": 4, "atk_mixed": 0, "add_path": 1, "add_lead": 5, "add_owned_pct": 40, "add_max": 6}

TOP_STYLES = {
    "mimic_silver": {},                                        # ArturBieniek・DomiKo 型
    "mimic_silver_noattack": {"atk_turn": 0},                  # Arnaud.Net 型
    "mimic_silver_banker": {"atk_turn": 0, "spawn_rule": 1},   # Shymohn 型
    # Gold 上位型(v4 の Gold のランキング戦 249 試合から)
    "mimic_gold": dict(_GOLD, pred_depth=1, w_pred=6),
    "mimic_gold_saver": dict(_GOLD, pred_depth=1, w_pred=6, spawn_late_turn=14, spawn_late_pct=50),
    "mimic_gold_strong": dict(_GOLD),
}


class TopEngine:
    def __init__(self, P, st, swap):
        """swap = True: 相手の側から見る(S0 の予測用)"""
        self.P = P
        self.n, self.turn, self.adj, self.dist = st.n, st.turn, st.adj, st.dist
        self.mu = list(st.ou if swap else st.mu)
        self.ou = list(st.mu if swap else st.ou)
        self.tris = []
        for t in st.tris:
            t = dict(t)
            if swap:
                if t["owner"] != -1:
                    t["owner"] = 1 - t["owner"]
                t["me_can"], t["op_can"] = t["op_can"], t["me_can"]
            self.tris.append(t)
        n = self.n
        self.tris_of = [[] for _ in range(n)]
        for i, t in enumerate(self.tris):
            for c in t["c"]:
                self.tris_of[c].append(i)
        self.opd = [min([self.dist[h][x] for x in range(n) if self.ou[x] > 0] or [INF]) for h in range(n)]
        self.my_units, self.op_units = sum(self.mu), sum(self.ou)
        # 隣の家すべてで相手が多い: このターンそこにいると死ぬ
        self.trap = [bool(self.adj[h]) and all(self.ou[v] > self.mu[v] for v in self.adj[h]) for h in range(n)]
        self.free = list(self.mu)
        self.have = [0] * n
        self.forbidden = [False] * n
        self.moves, self.spawns, self.attacks = [], [], []
        self.add_paths = []  # (三角形, 角, つなぐ家)
        self.linkable, self.add_used = st.linkable, st.add_used
        self.used = [False] * len(self.tris)
        self.op_pred = None
        self.op_pred0 = None

    # ---- 小さな道具 ----
    def owner(self, h):
        return owner_of(self, self.mu, self.ou, h)

    def threat(self, h):
        return max([self.ou[h]] + [self.ou[v] for v in self.adj[h]])

    def safe(self, i):
        return sum(1 for c in self.tris[i]["c"] if self.opd[c] <= 2) < 2

    def need_cap(self, h):
        return max(1, self.ou[h] + 1, self.threat(h))

    def need_sur(self, h):
        return max(1, self.ou[h] + 1)

    def need_guard(self, h):
        return max(1, self.threat(h) + 1)

    def recycle_candidates(self):
        res = []
        for i, t in enumerate(self.tris):
            if (t["owner"] == -1 and not t["me_can"]) or self.used[i]:
                if sum(1 for c in t["c"] if self.opd[c] <= 1) < 2:
                    res.append(i)
        return res

    def nearest_free(self, c):
        best = -1
        for h in range(self.n):
            if self.free[h] > 0 and self.pd[c][h] < INF and (best == -1 or self.pd[c][h] < self.pd[c][best]):
                best = h
        return best

    def send(self, h, c, k):
        self.free[h] -= k
        self.have[c] += k
        for _ in range(k):
            if h != c:
                self.moves.append((h, c))

    # ---- S1 ATTACK ----
    def s1_attacks(self):
        """自分の三角形の3つの角に動かないユニットが1体ずつあり、角の隣の家に相手が atk_min 体以上。
        ターン atk_turn 以降、1つの家に1発、1ターン atk_per_turn 発まで。自分のユニットもいる家を少し優先"""
        P = self.P
        if P["atk_turn"] <= 0 or self.turn < P["atk_turn"]:
            return
        hit = [False] * self.n
        while True:
            bt, bh, bv = -1, -1, 0
            for i, t in enumerate(self.tris):
                if t["owner"] != 0 or self.used[i] or any(self.free[c] < 1 for c in t["c"]):
                    continue
                for h in range(self.n):
                    if hit[h] or self.ou[h] < P["atk_min"]:
                        continue
                    if not any(h in self.adj[c] for c in t["c"]):
                        continue
                    if P["atk_mixed"] and self.mu[h] == 0:
                        continue  # 入り混じった家だけ
                    val = self.ou[h] * 2 + (1 if self.mu[h] > 0 else 0)
                    if val > bv:
                        bt, bh, bv = i, h, val
            if bt == -1 or len(self.attacks) >= P["atk_per_turn"]:
                break
            self.used[bt] = True
            hit[bh] = True
            for c in self.tris[bt]["c"]:
                self.free[c] -= 1
            self.attacks.append((bt, bh))

    # ---- S1b ADD_PATH(Gold 上位型) ----
    def s1b_add_paths(self):
        """自分のユニットが add_min_units 以上・相手より add_lead 以上多く、全三角形の add_owned_pct % 以上を持つ時、
        自分の三角形(3つの角に動かないユニット)の角 a から linkable の家 b へ道をつける。
        a と b の両方の隣の家 w ごとに新しい三角形 (a, b, w) ができる。w と b に自分のユニットがいるものを優先"""
        P = self.P
        if not P["add_path"] or not self.linkable:
            return
        if self.my_units < P["add_min_units"] or self.my_units - self.op_units < P["add_lead"]:
            return
        if self.add_used >= P["add_max"]:
            return
        mine = sum(1 for t in self.tris if t["owner"] == 0)
        if mine * 100 < P["add_owned_pct"] * len(self.tris):
            return
        touched = [False] * self.n  # 同じターンに同じ家どうしの道を2本つけない
        while len(self.add_paths) < P["add_per_turn"]:
            bt, ba, bb, bv = -1, -1, -1, 0
            for i, t in enumerate(self.tris):
                if t["owner"] != 0 or self.used[i] or any(self.free[c] < 1 for c in t["c"]):
                    continue
                for a in t["c"]:
                    if touched[a]:
                        continue
                    for link in self.linkable:
                        if a not in link:
                            continue
                        b = link[1] if link[0] == a else link[0]
                        if touched[b] or b in self.adj[a]:
                            continue
                        val = 0
                        for w in self.adj[a]:
                            if w not in self.adj[b]:
                                continue
                            # 新しい三角形 (a, b, w): 自分のユニットがいる角が多いほど取りやすい
                            occ = 1 + (self.mu[b] > 0) + (self.mu[w] > 0)
                            opc = (self.ou[b] > 0) + (self.ou[w] > 0)
                            val += 2 + 2 * occ - 2 * opc
                        if val > bv:
                            bt, ba, bb, bv = i, a, b, val
            if bt == -1:
                break
            self.used[bt] = True
            touched[ba] = touched[bb] = True
            for c in self.tris[bt]["c"]:
                self.free[c] -= 1
            self.add_paths.append((bt, ba, bb))

    # ---- S2 SPAWN ----
    def s2_spawns(self):
        P = self.P
        mine = sum(1 for t in self.tris if t["owner"] == 0)
        if self.tris and mine * 100 >= P["close_out"] * len(self.tris):
            return  # 全三角形の close_out % 以上: 80% 支配を狙って SPAWN をやめる
        cand = [i for i, t in enumerate(self.tris)
                if t["owner"] == 0 and not self.used[i]
                and sum(1 for c in t["c"] if self.mu[c] > 0) >= P["spawn_min_corners"]]
        k = len(cand)
        if P["spawn_rule"] == 1 and k > 3:
            # banker: 4〜7個なら相手に近い半分、8個以上なら2つ以上の角が相手のものだけ(相手のユニットが多い間は半分)
            by_dist = sorted((min(self.opd[c] for c in self.tris[i]["c"]), i) for i in cand)
            if k < 8 or self.my_units < self.op_units:
                cand = [i for _, i in by_dist[:(k + 1) // 2]]
            else:
                cand = [i for i in cand if sum(1 for c in self.tris[i]["c"] if self.owner(c) == 1) >= 2]
        if P["spawn_late_turn"] > 0 and self.turn >= P["spawn_late_turn"] and P["spawn_late_pct"] < 100 and cand:
            # 相手に近い三角形から、spawn_late_pct % を切り上げた数だけ使う。残りは持っておく
            by_dist = sorted((min(self.opd[c] for c in self.tris[i]["c"]), i) for i in cand)
            keep = (len(cand) * P["spawn_late_pct"] + 99) // 100
            cand = [i for _, i in by_dist[:keep]]
        for i in cand:
            self.spawns.append(i)
            self.used[i] = True

    # ---- S3 守る家(v3 と同じ) ----
    def s3_guards(self):
        T = len(self.tris)
        recycle_corner = [False] * self.n
        for i in self.recycle_candidates():
            for c in self.tris[i]["c"]:
                recycle_corner[c] = True
        uncovered = [i for i in range(T) if self.tris[i]["owner"] == 0 and not self.used[i] and not self.safe(i)]
        covered = [False] * T
        while True:
            left = [i for i in uncovered if not covered[i]]
            if not left:
                break
            cand = set(c for i in left for c in self.tris[i]["c"])
            best, best_key = -1, None
            for g in range(self.n):
                if g not in cand or self.trap[g]:
                    continue
                need = self.need_guard(g)
                avail = self.free[g] + sum(self.free[v] for v in self.adj[g])
                if avail < need:
                    continue
                cover = sum(1 for i in self.tris_of[g] if i in left)
                key = (0 if recycle_corner[g] else 1, cover * 1000 // need, min(self.free[g], need), -g)
                if best == -1 or key > best_key:
                    best, best_key = g, key
            if best == -1:
                break
            need = self.need_guard(best)
            k = min(self.free[best], need)
            self.send(best, best, k)
            need -= k
            for v in self.adj[best]:
                if need == 0:
                    break
                k = min(self.free[v], need)
                if k > 0:
                    self.send(v, best, k)
                    need -= k
            for i in self.tris_of[best]:
                covered[i] = True

    # ---- S4 使った三角形の角を空ける ----
    def blocked(self, h):
        return self.forbidden[h] or self.trap[h]

    def can_leave_all(self):
        for h in range(self.n):
            if self.forbidden[h] and self.free[h] > 0 and not any(not self.blocked(v) for v in self.adj[h]):
                return False
        return True

    def s4_recycle(self):
        for i in self.recycle_candidates():
            t = self.tris[i]
            if any(self.have[c] > 0 for c in t["c"]):
                continue
            added = [c for c in t["c"] if not self.forbidden[c]]
            for c in added:
                self.forbidden[c] = True
            if not self.can_leave_all():
                for c in added:
                    self.forbidden[c] = False
        self.pd = []
        for c in range(self.n):  # 通れない家を避けた距離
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

    # ---- S5 三角形を取りに行く(角は「立つ」か「隣の家すべてを押さえる」) ----
    def secured(self, c):
        if self.have[c] >= self.need_cap(c):
            return True
        return bool(self.adj[c]) and all(self.have[v] >= self.need_sur(v) for v in self.adj[c])

    def fill_cost(self, h, need):
        if self.blocked(h):
            return INF
        deficit = need - self.have[h]
        if deficit <= 0:
            return 0
        f = self.nearest_free(h)
        return INF if f == -1 else deficit * (self.pd[h][f] + 1)

    def capture_cost(self, i):
        t = self.tris[i]["c"]
        occ = []
        for c in t:
            if self.secured(c):
                occ.append(0)
            elif self.trap[c] or self.forbidden[c]:
                occ.append(INF)
            else:
                occ.append(self.fill_cost(c, self.need_cap(c)))
        best, sur = INF, -1
        if all(x < INF for x in occ):
            best = sum(occ)
        for k in range(3):
            a, b = (k + 1) % 3, (k + 2) % 3
            if occ[a] >= INF or occ[b] >= INF or self.secured(t[k]) or not self.adj[t[k]]:
                continue
            s = 0
            for v in self.adj[t[k]]:
                if v in (t[a], t[b]):
                    continue
                s += self.fill_cost(v, self.need_sur(v))
                if s >= INF:
                    break
            if s >= INF:
                continue
            if occ[a] + occ[b] + s < best:
                best, sur = occ[a] + occ[b] + s, k
        return best, sur

    def fill(self, h, need):
        while self.have[h] < need:
            f = self.nearest_free(h)
            if f == -1:
                break
            self.send(f, h, 1)

    def s5_capture(self):
        T = len(self.tris)
        is_target = [t["owner"] != 0 and t["me_can"] for t in self.tris]
        near_t = []
        for i in range(T):
            mark = set(j for c in self.tris[i]["c"] for j in self.tris_of[c])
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
                ci = self.tris[i]["c"]
                gain = 0
                for j in near_t[i]:  # これで3つの角がそろう三角形の数(相手のものは 2)
                    after = all(self.secured(c) or c in ci for c in self.tris[j]["c"])
                    now = all(self.secured(c) for c in self.tris[j]["c"])
                    if after and not now:
                        gain += 2 if self.tris[j]["owner"] == 1 else 1
                if (best == -1 or gain * best_cost > best_gain * cost
                        or (gain * best_cost == best_gain * cost and cost < best_cost)):
                    best, best_sur, best_gain, best_cost = i, sur, gain, cost
            if best == -1:
                break
            picked[best] = True
            t = self.tris[best]["c"]
            for k in range(3):
                if k != best_sur and not self.secured(t[k]):
                    self.fill(t[k], self.need_cap(t[k]))
            if best_sur != -1 and not self.secured(t[best_sur]):
                for v in self.adj[t[best_sur]]:
                    self.fill(v, self.need_sur(v))

    # ---- S6 余ったユニットを1体ずつ、まだ自分のものでない一番近い家へ ----
    def s6_leftover(self):
        claimed = [0] * self.n
        for h in range(self.n):
            while self.free[h] > 0:
                best = -1
                for x in range(self.n):
                    if x == h or self.blocked(x) or self.owner(x) == 0 or self.pd[x][h] >= INF:
                        continue
                    if self.have[x] + claimed[x] >= self.P["max_stack"]:
                        continue
                    if best == -1 or (self.pd[x][h], claimed[x], self.ou[x]) < (self.pd[best][h], claimed[best], self.ou[best]):
                        best = x
                if best == -1 and self.blocked(h):
                    best = next((v for v in self.adj[h] if not self.blocked(v)), -1)
                if best == -1:
                    self.send(h, h, self.free[h])
                    break
                claimed[best] += 1
                self.send(h, best, 1)

    # ---- S7 局所探索 ----
    def next_step(self, h, c):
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
        """自分のユニットがいる角のうち、取れる三角形に一番近い角"""
        target = set(c for t in self.tris if t["owner"] != 0 and t["me_can"] for c in t["c"])
        best, best_key = -1, None
        for k, c in enumerate(self.tris[i]["c"]):
            if self.trap[c]:
                continue
            d = min([self.dist[c][x] for x in target] or [INF])
            key = (0 if self.mu[c] > 0 else 1, d)
            if best == -1 or key < best_key:
                best, best_key = k, key
        return 0 if best == -1 else best

    def build_units(self):
        spent = [0] * self.n
        self.attacked = [False] * self.n
        for i, h in self.attacks:
            for c in self.tris[i]["c"]:
                spent[c] += 1
            self.attacked[h] = True
        for i, _, _ in self.add_paths:
            for c in self.tris[i]["c"]:
                spent[c] += 1
        left = [self.mu[h] - spent[h] for h in range(self.n)]
        self.units = []  # [出発, 目的地, このターンの1歩]
        for a, b in self.moves:
            if left[a] <= 0:
                continue
            v = self.next_step(a, b)
            left[a] -= 1
            self.units.append([a, b, a if v == -1 else v])
        for h in range(self.n):
            self.units += [[h, h, h] for _ in range(left[h])]
        self.spawn_at = [self.spawn_corner_first(i) for i in self.spawns]
        self.attackable = [False] * self.n  # 相手の三角形が次のターンに ATTACK できる家
        for t in self.tris:
            if t["owner"] == 1 and all(self.ou[c] >= 1 for c in t["c"]):
                for c in t["c"]:
                    for v in self.adj[c]:
                        self.attackable[v] = True

    def evaluate(self):
        P = self.P
        my, moved = [0] * self.n, [False] * self.n
        base = 0
        for frm, target, at in self.units:
            my[at] += 1
            if at != frm:
                moved[at] = True
            else:
                base -= P["w_stay"]
            base -= P["w_dist"] * self.dist[at][target]
        for k, i in enumerate(self.spawns):
            c = self.tris[i]["c"][self.spawn_at[k]]
            my[c] += 1
            moved[c] = True
        op = [0 if self.attacked[h] else self.ou[h] for h in range(self.n)]
        s = self.eval_with(my, op, moved, True)
        if self.op_pred is None:
            return base + s
        w0 = P["w_pred0"] if self.op_pred0 is not None else 0
        r = base * (10 + P["w_pred"] + w0) + s * 10 + P["w_pred"] * self.eval_with(my, self.op_pred, moved, False)
        if w0 > 0:
            r += w0 * self.eval_with(my, self.op_pred0, moved, False)
        return r

    def eval_with(self, my, op, moved, with_risk):
        """ターンの終わりの盤面の点数(審判と同じ順: 囲まれて死ぬ → 家の持ち主 → 三角形)"""
        P, n, adj = self.P, self.n, self.adj
        adv_me = [my[h] > op[h] for h in range(n)]
        adv_op = [op[h] > my[h] for h in range(n)]
        my2, op2 = list(my), list(op)
        lost = killed = 0
        for h in range(n):
            if not adj[h]:
                continue
            if my[h] > 0 and all(adv_op[v] for v in adj[h]):
                lost += my[h]
                my2[h] = 0
            if op[h] > 0 and all(adv_me[v] for v in adj[h]):
                killed += op[h]
                op2[h] = 0
        own = [owner_of(self, my2, op2, h) for h in range(n)]
        houses = own.count(0)
        held = ready = theirs = near_tri = 0
        for i, t in enumerate(self.tris):
            c = t["c"]
            owner = -1 if self.used[i] else t["owner"]
            me_can = False if self.used[i] else t["me_can"]
            empty_me = all(my2[x] == 0 for x in c)
            empty_op = all(op2[x] == 0 for x in c)
            can_me = owner != 0 if owner != -1 else (me_can or empty_me)
            can_op = owner != 1 if owner != -1 else (t["op_can"] or empty_op)
            o = owner
            if can_me and all(own[x] == 0 for x in c):
                o = 0
            if can_op and all(own[x] == 1 for x in c):
                o = 1
            if o == 0:
                held += 1
            elif o == 1:
                theirs += 1
            elif not me_can and empty_me:
                ready += 1
            if P["w_near"] > 0 and o != 0 and (can_me or empty_me):
                missing = [x for x in c if own[x] != 0]
                if len(missing) <= 2 and all(any(my2[v] > 0 for v in adj[x]) for x in missing):
                    near_tri += 1
        risky = unsafe = exposed = 0
        if with_risk:
            for h in range(n):
                if my2[h] == 0 or not adj[h]:
                    continue
                # 隣の家それぞれで、相手の数 + その隣の相手の一番多い集団 > 自分の数(v3 と同じ)
                if all(op2[v] + max([op2[w] for w in adj[v]] or [0]) > my2[v] for v in adj[h]):
                    risky += my2[h]
                # R1(動かした先・SPAWN した先): 隣に「相手の数 + その隣の相手の合計 <= 自分の数」の家が1つもない
                if moved[h] and P["w_unsafe"] > 0:
                    if not any(op2[v] + sum(op2[w] for w in adj[v]) <= my2[v] for v in adj[h]):
                        unsafe += my2[h]
            if P["w_atkr"] > 0:
                exposed = sum(my2[h] - 2 for h in range(n) if self.attackable[h] and my2[h] > 2)
        return (P["w_tri"] * (held - theirs) + P["w_ready"] * ready + P["w_house"] * houses
                + P["w_kill"] * killed - P["w_loss"] * lost - P["w_risk"] * risky
                - P["w_unsafe"] * unsafe - P["w_atkr"] * exposed + P["w_near"] * near_tri)

    def sweep(self, deadline):
        """1体ずつ一番良い1歩に変える(SPAWN は角)。変わらなくなるまで"""
        cur = self.evaluate()
        improved = True
        while improved and time.time() < deadline:
            improved = False
            for u in self.units:
                keep = best_at = u[2]
                best = cur
                for v in [u[0]] + self.adj[u[0]]:
                    if v == keep:
                        continue
                    u[2] = v
                    s = self.evaluate()
                    if s > best:
                        best, best_at = s, v
                u[2] = best_at
                if best_at != keep:
                    cur, improved = best, True
            for k in range(len(self.spawns)):
                keep = best_at = self.spawn_at[k]
                best = cur
                for c in range(3):
                    if c == keep:
                        continue
                    self.spawn_at[k] = c
                    s = self.evaluate()
                    if s > best:
                        best, best_at = s, c
                self.spawn_at[k] = best_at
                if best_at != keep:
                    cur, improved = best, True
        return cur

    def s7_refine(self, deadline):
        """S7: 1体ずつ変えたあと、時間いっぱい 2〜3体を同時に変えて、点数が上がれば採用"""
        cur = self.sweep(deadline)
        if not self.units:
            return
        rng = random.Random(12345 + self.turn)
        while time.time() < deadline:
            undo = []
            for _ in range(2 + rng.randrange(2)):
                u = self.units[rng.randrange(len(self.units))]
                opts = [u[0]] + self.adj[u[0]]
                undo.append((u, u[2]))
                u[2] = opts[rng.randrange(len(opts))]
            if self.evaluate() > cur:
                cur = self.sweep(deadline)
            else:
                for u, at in reversed(undo):
                    u[2] = at

    def end_positions(self):
        r = [(frm, at) for frm, _, at in self.units]
        r += [(-1, self.tris[i]["c"][self.spawn_at[k]]) for k, i in enumerate(self.spawns)]
        return r

    def prediction_of(self, enemy_end):
        r = [0] * self.n
        for frm, at in enemy_end:
            if frm < 0 or not self.attacked[frm]:
                r[at] += 1
        return r

    # ---- S8 コマンド ----
    def commands(self):
        out, moves = [], {}
        for frm, _, at in self.units:
            if at != frm:
                moves[(frm, at)] = moves.get((frm, at), 0) + 1
        out += [f"MOVE {a} {b} {k}" for (a, b), k in moves.items()]
        for i, h in self.attacks:
            out.append("ATTACK " + " ".join(str(x) for x in self.tris[i]["c"]) + f" {h}")
        for i, a, b in self.add_paths:
            others = [c for c in self.tris[i]["c"] if c != a]
            out.append(f"ADD_PATH {a} {others[0]} {others[1]} {b}")
        for k, i in enumerate(self.spawns):
            c, a = self.tris[i]["c"], self.spawn_at[k]
            out.append(f"SPAWN {c[a]} {c[(a + 1) % 3]} {c[(a + 2) % 3]}")
        return ";".join(out) if out else "WAIT"


def top_plan_side(st, P, swap, depth, start, budget_ms):
    """1つの側の計画。depth >= 1 なら、まず相手の側を depth - 1 で計画して予測に使う(S0)"""
    predict = depth >= 1 and P["w_pred"] > 0
    predict0 = depth >= 2 and P["w_pred0"] > 0
    sub = budget_ms * P["pred_share"] // 100
    enemy_end = enemy_end0 = None
    if predict0:  # 予測なしで動く相手(深さ 0)
        enemy_end0 = top_plan_side(st, P, not swap, 0, start, sub // 2).end_positions()
    if predict:
        enemy_end = top_plan_side(st, P, not swap, depth - 1, start, sub).end_positions()
    g = TopEngine(P, st, swap)
    g.s1_attacks()
    g.s1b_add_paths()
    g.s2_spawns()
    g.s3_guards()
    g.s4_recycle()
    g.s5_capture()
    g.s6_leftover()
    g.build_units()
    if predict:
        g.op_pred = g.prediction_of(enemy_end)
    if predict0:
        g.op_pred0 = g.prediction_of(enemy_end0)
    g.s7_refine(start + budget_ms / 1000.0)
    return g


def top_decide(st, P):
    budget = 400 if st.turn == 1 else P["search_ms"]
    return top_plan_side(st, P, False, P["pred_depth"], time.time(), budget).commands()


def main():
    name = "mimic_spawner"
    args = sys.argv[1:]
    if "--list" in args:
        for k in list(STYLES) + list(TOP_STYLES):
            print(k)
        return
    if "--style" in args:
        name = args[args.index("--style") + 1]
    if name not in STYLES and name not in TOP_STYLES:
        print(f"unknown style: {name}", file=sys.stderr)
        sys.exit(2)
    style = STYLES.get(name)
    params = None
    if name in TOP_STYLES:
        params = dict(TOP_DEFAULTS, **TOP_STYLES[name])
        # --set name=value(C++ 版の --set と同じ値。名前は Python ではスネークケース)
        for k, a in enumerate(args):
            if a == "--set" and k + 1 < len(args):
                key, val = args[k + 1].split("=")
                params[key] = int(val)
        if "--no-attack" in args:  # リーグ1(Bronze)用
            params["atk_turn"] = 0
    n = int(input())
    for _ in range(n):
        input()
    turn = 0
    add_used = 0  # Gold 上位型: この試合で出した ADD_PATH の数
    while True:
        turn += 1
        try:
            st = read_turn(n, turn)
        except EOFError:
            return
        st.add_used = add_used
        try:
            out = top_decide(st, params) if params is not None else decide(st, style)
        except Exception as e:  # 落ちるより動き続ける方を優先
            print(f"turn {turn}: strategy error: {e}", file=sys.stderr)
            out = "WAIT"
        add_used += out.count("ADD_PATH")
        print(out, flush=True)


if __name__ == "__main__":
    main()
