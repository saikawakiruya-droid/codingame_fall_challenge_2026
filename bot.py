"""Fall Challenge 2026 bot v10(読む用の Python 版)。v10 = v8 + W_SUR を実際に囲まれる割合で(v10)+ v10t の混んだマシンへの備え(時間だけ。(v10t) の所)。

v10: v8 と同じ手順で、W_SUR(相手がこのターンに実際に囲める家にいるユニット)の重みを「Gold のプレイヤーが実際に囲む割合」で
  付け直した。v7・v8 の Gold のランキング戦(tests/surround_study.py)で、囲まれて失ったユニットの 88% は予測の外
  (予測の相手は自分と同じ考え方で動くので、わざと囲みに来ない)だったが、どれも W_SUR(ホールの条件)は数えていた。
  ただし W_SUR は 1 体 1 点だけ(予測の重みを合わせると、失う見込み約 2% 分)。W_SUR が数えた家のうち、Gold のプレイヤーが
  実際に囲んだのは 8%(相手に余りがなく、まだ上回っていない隣が 3 つ以上なら 2%、余りがあって全部の隣を上回っていれば 29%)。
  SUR_MODE 1 では、その家のユニットをその割合(SUR_P)で失うものとして数える: W_LOSS ×(全部の盤面の重みの合計)× 割合

v10t: v8 もランキング戦 109 試合のうち 1 試合で時間切れした(v7 は 2 ではなく 5 / 348。座席 0 の 3 試合が数えられていなかった)。
  6 試合とも提出直後のまとまった試合の中で起き(v7 の 5 試合は 12 分の間)、盤面は軽く(再生すると 38ms)、
  CodinGame での bot の中の時間は 39ms を超えない。遅れは bot の外の、マシンの側のもの。v10t はそれを見張る:
  手順 7 の 2 回の評価の間が STALL_US(7ms)以上あいたら、プロセスが止められていた(マシンが混んでいる)とみて、
  そのターンの絶対の締め切りを「間 - STALL_US」だけ早め、続く STALL_TURNS ターンは持ち時間と絶対の締め切りを、見えた一番長い間の
  同じ分(最大 STALL_CAP_US)だけ減らして始める。そういう間が無ければ何も変わらない(v8 と同じ手・同じ時間)

v8: v7 と同じ手で、時間を安全にした(v7 は Gold のランキング戦 293 試合のうち 2 試合で時間切れ。ターン 9 と 12)。
  v7 は手順 7 の探索で、時計を 8 体ごと・16 回ごとにしか見ず、SPAWN の角の探索・手順 1〜6 では見ていなかったので、
  遅いターン(マシンが混んでいる時)に締め切りを過ぎて続けることがあった。v8 は
  - 探索の締め切り(SEARCH_MS)の見方は v7 のまま(1 回評価するごとに締め切りで打ち切ると弱くなった。
    小さい予測は、締め切りの後の数体分の探索に頼っていた)
  - その上に「ターンの絶対の締め切り」HARD_MS(最初の入力の行から 42ms)を置き、1 回評価するごとに見て、
    過ぎたらすぐやめる(まだ始めていない予測は飛ばす)。普通のターンでは届かない
  - 予測(手順 0)の締め切りを、その側の締め切りより後にしない
  - ターンの時計を、そのターンの最初の入力の行を読んだ時から始める(v7 は入力を全部読んでから)
  - 持ち時間 SEARCH_MS を 40 → 38ms(制限 50ms)
  C++ 版では時間の記録(TIME_LOG)を、ファイルを書き換えずに `#define FC_TIME_LOG 1` か引数 TIME_LOG=1 で出せる

以下は v7 の説明。
v7: v5 に、v6 の盤面の項を補いとして足した(相手が動かない場合の盤面の採点だけに入る。予測はそのまま)。
  - W_SUR: 相手がこのターンに実際に囲める家(ホールの条件、surroundable)にいる自分のユニット
  - W_TRISK: 持っている三角形で、3つの角すべてを相手がこのターンに上回れるもの
  - ATKR_FREE: W_ATKR で数えるのは、相手が ATTACK できる家でこの数を超える分
  新しい重み(W_SUR・W_TRISK)は 0.1 点単位。脅威は「実際に起きる割合 × 起きた時の損」くらいの重みにする
  (Gold のランキング戦では、囲まれうるユニットが実際に囲まれたのは 4〜7%、ATTACK されうるユニットは 11〜14%)
  採用した重み(手元の比べ方 tests/sweep.py で決めた): W_SUR 10(1 点)を v5 の W_RISK の代わりに(W_RISK は 0)、
  W_ATKR 3 → 1。W_TRISK・ATKR_FREE・C-10 の ATTACK の値(ATK_THREAT・ATK_DISARM)は試したが既定のまま

以下は v5 の説明。


v5 の C++ 版(versions/v5/bot.cpp)で今までに変えたのは、結果を変えない高速化(手順 7 の点数を
64ビットのマスクで計算、同じ予測の盤面をまとめる、距離表を1ターン1回、O3 の pragma)と、
局所探索で入れ替えても同じユニットを飛ばすこと(この Python 版にも入れた)。マスクでの計算は
C++ だけの書き方で、点数は evaluate と同じ。
既定値の変更(予測の深さを計算量で選ぶ、W_DIST 1、40ms)と B-6(予測した盤面での W_ATKR)も入れた。

以下は v4 の説明。

提出するのは C++ 版(bot.cpp)。この Python 版は同じロジックを読みやすく書いたもので、
関数の分け方・手順の番号・タイブレークの順を bot.cpp とそろえている(動かしてのテストはしていない)。
手順 7 の局所探索は乱数(C++ は mt19937)を使うので、同じ盤面でも C++ 版と同じ手になるとは限らない。

1ターンの手順:
  0. 相手の動きを予測する(同じ手順 0〜7 を相手の側から行う。v4 は予測の深さ 3: 「予測なしで動く相手」
     「こちらを予測して動く相手」「こちらが相手を予測することまで読んで動く相手」の3通りを予測する)
  1. ATTACK を決める(Silver = 審判のリーグレベル2 で使える)
  2. SPAWN に使う三角形を決める
  3. 守る家を決める
  4. 使った三角形の角を空ける(取り直せるようにする)
  5. 三角形を取りに行く(角は「そこに立つ」か「隣の家すべてを押さえる」で自分のものになる)
  6. 余ったユニットを1体ずつ散らす
  7. 各ユニットの「このターンの1歩」を局所探索で良くする(ターンの終わりの盤面を審判と同じ規則で採点。
     相手が動かない場合と、0 で予測した3通りの相手の動きの場合の、点数の重み付き平均)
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
ATTACK_MIN = 4      # ATTACK の値(v5 は相手のユニットの数)がこの数以上の家を ATTACK する
# (v7、C-10)ATTACK の値に、倒す相手のユニットの数より多く足す分(0 = 使わない)
ATK_THREAT = 0      # (1・2 を試して悪化)相手の固まりが、隣の「自分の三角形の角」の自分のユニットより多い時に足す
ATK_DISARM = 0      # (1 を試してはっきりした差なし)相手の固まりが、3つの角に相手のいる相手の三角形の角にいる時、
                    # その三角形が次のターンに ATTACK できる家の、自分のユニットの ATKR_FREE 体を超える分 × これを足す
MAX_STACK = 3       # 余ったユニット: 1つの家に向かうのはこの数まで
# 手順 7 の採点の重み(C++ 版はローカルのテストで引数から変えられる)
W_TRI = 10          # 持っている三角形1つ(相手に取られた三角形1つは −)
W_READY = 4         # 使った三角形で、3つの角が空いた(また取れる)もの1つ
W_HOUSE = 1         # 自分のものの家1軒
W_KILL = 5          # 囲んで倒す相手のユニット1体
W_LOSS = 8          # 囲まれて失う自分のユニット1体
RISK_MODE = 0       # 0: 隣の家ごとに相手の1集団で数える / 1: 周りの相手すべて(試したが良くならなかった)
W_RISK = 0          # このターンの相手の動きで囲まれうるユニット1体(v5 は 2。v7 は 0 にして、同じ脅威を正確に数える W_SUR に置き換えた)
W_ATKR = 1          # 相手が次のターンに ATTACK できる家で、ATKR_FREE 体を超える1体ごと(v5 は 3。v7 は 1: Gold のランキング戦で、
                    # ATTACK されうるユニットのうち実際に ATTACK されたのは 11〜14%)
W_NEAR = 1          # 次のターンに取れそうな三角形1つ(どの角も自分のものか、隣に自分のユニット)
NEAR_MISSING = 2    # W_NEAR で数えるのは、まだ自分のものでない角がこの数以下の三角形だけ
CAP_THREAT = 1      # 1: 角に送る数を、隣にいる相手の数にも合わせる
W_DIST = 1          # ユニットと、計画した目的地との距離 1歩ごと(v5 で 2 → 1)
SEARCH_MS = 38      # 手順 7 の持ち時間(ターンの始めから。v5 で 30 → 40、v8 で 40 → 38)
HARD_MS = 42        # (v8)ターンの絶対の締め切り(最初の入力の行から)。1 回評価するごとに見る
STALL_US = 7000     # (v10t)手順 7 の 2 回の評価の間がこれ以上あいたら、マシンが混んでいるとみる(µs)
STALL_TURNS = 10    # (v10t)見えた間で持ち時間を減らし続けるターン数
STALL_CAP_US = 12000  # (v10t)減らすのは最大でこれだけ(µs。TIME_SCALE で縮める)
TIME_SCALE = 100    # 手元のテスト用: 持ち時間の %(C++ 版の TIME_SCALE。12 で CodinGame 相当の計算量)
PRED_SHARE = 30     # 持ち時間のうち、相手の予測に使う割合(%)
W_UNSAFE = 0        # (G-24)相手がどう動いても囲まれうる家にいるユニット1体(試したが弱くなったので 0)
UNSAFE_SPAWN = 1    # G-24 の最悪の場合に、相手の三角形からの SPAWN も数える
# (B-9)予測の深さ。深さ 0 は「相手は動かない」とみなす。深さ d は、相手を深さ 0〜d-1 のそれぞれの
# プレイヤーとして予測し(深さ k の相手は、こちらを深さ k-1 で予測する。以下同じ)、各予測に対する
# ターンの終わりの点数を重み WPk(×10。相手が動かない場合は 10)で平均する
PRED_DEPTH = 2      # 1ターン目の深さ(v5)
WP = [30, 30, 30]   # WP0、WP1、WP2
# (v5)よい予測の深さは計算できる量で変わる: 探索がたくさんできる時(手元のテスト)は深さ 3、
# CodinGame の計算量(手元の約 1/8)では深さ 2。DEPTH_AUTO = 1 なら、1ターン目は PRED_DEPTH で動き、
# 1ターン目の評価の回数を普通のターンの持ち時間に直した数が DEPTH3_EVALS 以上なら深さ 3、そうでなければ 2
DEPTH_AUTO = 1
DEPTH3_EVALS = 10000
# (B-6)予測した盤面でも W_ATKR を数える: 3つの角に予測した相手のユニットがいる相手の三角形の隣の固まり
ATKR_PRED = 1
# (v7)v6 の盤面の項。相手が動かない場合の盤面だけで数える。W_SUR・W_TRISK は 0.1 点単位
W_SUR = 10          # 相手がこのターンに実際に囲める家にいる自分のユニット1体(surroundable。10 = 1 点)
SUR_SPAWN = 1       # W_SUR・W_TRISK で、相手の三角形からの SPAWN も数える(三角形1つにつき角のどれか1つに1体)
W_TRISK = 0         # 持っている三角形で、3つの角すべてを相手がこのターンに上回れるもの1つ(op_reach。5・20 を試して良くならず 0)
ATKR_FREE = 2       # W_ATKR で数えるのは、相手が ATTACK できる家で、この数を超える1体ごと
# (v10)SUR_MODE 0: v7 の W_SUR(1体 W_SUR の 0.1 点)。1: 相手が囲める家のユニットを、割合 SUR_P(‰)× SUR_SCALE / 100 で
# 失うものとして数える。割合は、ホールの条件の余り(相手の SPAWN 無しで、隣のどの組でも余る相手のユニットの最小。
# 負なら SPAWN が要る)と、相手がまだ上回っていない隣の数で決める。W_SUR > 0 は必要(W_SUR = 0 なら両方とも数えない)
SUR_MODE = 1
SUR_SCALE = 100
SUR_P = [
    # まだ上回っていない隣: 0、1、2、3 以上        (v7・v8 の Gold のランキング戦: 50,011 軒、囲まれた 4,114 軒)
    [10, 10, 10, 10],    # 余り < 0(SPAWN が要る): 0.8%
    [190, 70, 50, 20],   # 余り 0
    [230, 120, 90, 40],  # 余り 1〜2
    [290, 190, 120, 70],  # 余り 3 以上
]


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
        first = next(lines)
        self.arrived = time.perf_counter()  # (v8) ターンの時計はここから(残りの入力を読む前)
        self.my_score, self.op_score = map(int, first.split())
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


# (v8)ターンの絶対の締め切り(perf_counter の値)。main がターンごとに決める
hard_deadline = float("inf")


def past_hard():
    """(v8)ターンの絶対の締め切りを過ぎたか"""
    return time.perf_counter() >= hard_deadline


# (v10t)混んだマシンへの備え。評価 1 回は CodinGame で 10µs くらいなので、手順 7 の 2 回の評価の間が長くあいたら、プロセスが
# 止められていた(マシンが混んでいる)とみる。同じ遅れは、最初の入力の行を読む前や出力の後にも起こりうる(bot の時計には見えない)。
# v8 はターンを 39ms くらいで終えるので、そういう遅れに 11ms の余裕がある。STALL_US(7ms)以上の間 G が見えたら、G くらいの遅れが
# 来うるとみて、そのターンの絶対の締め切りを G - STALL_US だけすぐ早め(ターンは 49 - G ms くらいで終わる)、続く STALL_TURNS ターンは
# 持ち時間と絶対の締め切りを、見えた一番長い間について同じ分(最大 STALL_CAP_US。持ち時間と同じく TIME_SCALE で縮める)だけ減らして始める。
# 1 ターン目は見ない(制限 1000ms、起動直後)。普通のターンにはそういう間が無い(CodinGame のテストゲームで 0)ので、手も時間も v8 のまま
stall = {"on": False, "last": 0.0, "base": float("inf"), "max_us": 0, "cut_us": 0, "mem_us": 0, "age": 1 << 20}


def stall_cut(gap_us):
    return min(STALL_CAP_US, max(0, gap_us - STALL_US)) * TIME_SCALE // 100


def past_hard_eval():
    """(v10t)手順 7 の評価の後の past_hard()。前の評価からの間も見る"""
    global hard_deadline
    now = time.perf_counter()
    gap = int((now - stall["last"]) * 1e6)
    stall["last"] = now
    if stall["on"] and gap >= STALL_US:
        stall["max_us"] = max(stall["max_us"], gap)
        c = stall_cut(gap)
        if c > stall["cut_us"]:
            stall["cut_us"] = c
            hard_deadline = stall["base"] - c / 1e6
    return past_hard()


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
        self.preds = []  # (重み ×10, 予測した相手のユニットの、ターンの終わりの位置)
        self.pred_atk = []  # 予測ごとの「相手が次に ATTACK できる家」(B-6)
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

    def attack_value(self, h):
        """(v7、C-10)家 h の相手のユニットを ATTACK で倒す値: 倒す数 + (ATK_THREAT)h の相手が、隣の家の
        「自分の三角形の角」にいる自分のユニットより多い時(このターンに角を取られうる)+ (ATK_DISARM)h が、
        3つの角に相手のユニットがいる相手の三角形の角の時、その三角形が次のターンに ATTACK できる家の、
        自分のユニットの ATKR_FREE 体を超える分"""
        val = self.ou[h]
        if ATK_THREAT > 0:
            if any(self.ou[h] > self.mu[v] and any(self.tris[i].owner == 0 for i in self.tris_of[v])
                   for v in self.adj[h]):
                val += ATK_THREAT
        if ATK_DISARM > 0:
            best = 0
            for i in self.tris_of[h]:
                t = self.tris[i]
                if t.owner != 1 or any(self.ou[c] < 1 for c in t.c):
                    continue
                around = {v for c in t.c for v in self.adj[c]}
                best = max(best, sum(self.mu[v] - ATKR_FREE for v in around if self.mu[v] > ATKR_FREE))
            val += ATK_DISARM * best
        return val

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
                    if hit[h] or self.ou[h] == 0:
                        continue
                    val = self.attack_value(h)
                    if val < ATTACK_MIN:
                        continue
                    if not any(h in self.adj[c] for c in t.c):
                        continue
                    if val > bv:
                        bt, bh, bv = i, h, val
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

        # このターンの相手の届く数(相手は今いる家から動く。ATTACK で倒す分は除く)
        op = [0 if self.attacked[h] else self.ou[h] for h in range(n)]
        self.reach = [op[v] + sum(op[w] for w in self.adj[v]) for v in range(n)]
        self.supply = []
        for h in range(n):
            area = {h}
            for v in self.adj[h]:
                area.add(v)
                area.update(self.adj[v])
            self.supply.append(sum(op[x] for x in area))
        # (G-24)このターンの終わりに家 v に立てる相手のユニットの最大: v とその隣の相手すべて
        # (全部が入ってくる場合)+ v を角に持つ相手の三角形1つにつき1体(SPAWN)
        self.worst = self.reach[:]
        if UNSAFE_SPAWN:
            for t in self.tris:
                if t.owner == 1:
                    for c in t.c:
                        self.worst[c] += 1
        # (v7)相手が今いる所からできること: op_reach[v] = このターンの終わりに v に立てる相手のユニットの最大
        # (v とその隣の相手すべてが入り、v を角に持つ相手の三角形1つにつき1体 SPAWN する)
        self.op0 = op
        self.spawn_op = [0] * n
        if SUR_SPAWN:
            for t in self.tris:
                if t.owner == 1:
                    for c in t.c:
                        self.spawn_op[c] += 1
        self.op_reach = [self.reach[v] + self.spawn_op[v] for v in range(n)]
        # 家 v に届く相手のユニットがいる家(v 自身と、その隣で相手のいる家)
        self.src = [{w for w in [v] + self.adj[v] if op[w] > 0} for v in range(n)]
        # 相手の三角形が次のターンに ATTACK できる家(3つの角に相手のユニットがいる三角形の角の隣)
        self.attackable = [False] * n
        for t in self.tris:
            if t.owner != 1 or any(op[c] < 1 for c in t.c):
                continue
            for c in t.c:
                for v in self.adj[c]:
                    self.attackable[v] = True

    def evaluate(self):
        """ターンの終わりの盤面の点数(大きいほど良い)。相手が動かない場合の点数と、
        (予測があれば)予測した相手の動きそれぞれの場合の点数の重み付き平均。
        割り算で端数を落とさないよう、平均の代わりに重みの合計倍した値で比べる"""
        n = self.n
        my = [0] * n
        base = 0
        for u in self.units:
            my[u.at] += 1
            base -= W_DIST * self.dist[u.at][u.target]
        for k, i in enumerate(self.spawns):
            my[self.tris[i].c[self.spawn_at[k]]] += 1
        op = [0 if self.attacked[h] else self.ou[h] for h in range(n)]
        self.eval_count += 1
        # (v10)全部の盤面の重みの合計(W_SUR の SUR_MODE 1 で、失う見込みを全部の盤面の分として数える)
        self.wsum_preds = 10 + sum(w for w, _ in self.preds)
        # (v7)0.1 点単位の盤面の項(tenth)は、相手が動かない盤面(重み 10)だけで数えるので、s * 10 の横にそのまま足す
        s, tenth = self.eval_with(my, op, True)
        if not self.preds:
            return (base + s) * 10 + tenth
        wsum, r = 10, s * 10 + tenth
        for k, (w, p) in enumerate(self.preds):
            wsum += w
            r += w * self.eval_with(my, p, False, self.pred_atk[k])[0]
        return base * wsum + r

    def surroundable(self, h, my):
        """(v7、v6 から)相手はこのターンに家 h の自分のユニットを囲めるか。h の隣の家 v それぞれに、
        ターンの終わりに my[v] + 1 体の相手が要る。w にいる相手のユニットは w か w の隣で終われ、
        相手の三角形はそれぞれ角のどれか1つに1体 SPAWN できる。ホールの条件: 隣の家のどの組 S でも、
        S に届く相手のユニット(+ S への SPAWN)が S に要る数以上なら、全部を同時に満たせる。
        (2つの角が S にある三角形は2回数える: 少しだけ慎重すぎる)"""
        nb = self.adj[h]
        if not nb or len(nb) > 12:
            return False
        need = [my[v] + 1 for v in nb]
        if any(self.op_reach[v] < need[i] for i, v in enumerate(nb)):
            return False  # 1つの隣の家だけで足りない(ほとんどはここ)
        k = len(nb)
        for m in range(1, 1 << k):
            if m & (m - 1) == 0:
                continue  # 1つだけの組は上で確かめた
            idx = [i for i in range(k) if m >> i & 1]
            srcs = set()
            for i in idx:
                srcs |= self.src[nb[i]]
            have = sum(self.op0[w] for w in srcs) + sum(self.spawn_op[nb[i]] for i in idx)
            if have < sum(need[i] for i in idx):
                return False
        return True

    def sur_chance(self, h, my):
        """(v10)相手がこのターンに家 h の自分のユニットを実際に囲む割合(‰、SUR_P)。囲めないなら 0(surroundable と
        同じホールの条件)。囲めるなら、SPAWN 無しの余りと、まだ上回っていない隣の数で決める"""
        nb = self.adj[h]
        if not nb or len(nb) > 12:
            return 0
        need = [my[v] + 1 for v in nb]
        if any(self.op_reach[v] < need[i] for i, v in enumerate(nb)):
            return 0
        missing = sum(1 for v in nb if not self.op0[v] > my[v])
        k = len(nb)
        slack = INF
        for m in range(1, 1 << k):
            idx = [i for i in range(k) if m >> i & 1]
            srcs = set()
            for i in idx:
                srcs |= self.src[nb[i]]
            have = sum(self.op0[w] for w in srcs)
            nd = sum(need[i] for i in idx)
            if have + sum(self.spawn_op[nb[i]] for i in idx) < nd:
                return 0
            slack = min(slack, have - nd)
        a = 0 if slack < 0 else 1 if slack == 0 else 2 if slack <= 2 else 3
        return SUR_P[a][min(missing, 3)]

    def sur_cost(self, per_mille):
        """(v10)sur_chance のユニットの損(0.1 点単位、重みを合計した盤面の物差し): 相手が動かない盤面と予測した盤面の
        すべてで、その割合で失う(W_LOSS × 重みの合計)"""
        return per_mille * W_LOSS * self.wsum_preds * SUR_SCALE // 100000

    def eval_with(self, my, op, with_risk, atk=None):
        """自分のユニットが my、相手のユニットが op の位置でターンを終えた時の (点数, 0.1 点単位の項)。
        with_risk: 「このターンの相手の動きで囲まれうる」「ATTACK されうる」も数える(相手が動かない場合だけ)。
        0.1 点単位の項(v7 の W_SUR・W_TRISK)も、相手が動かない場合だけ"""
        n = self.n
        score = 0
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
                # (v7)3つの角すべてを、相手がこのターンに上回れる
                if with_risk and W_TRISK > 0 and all(self.op_reach[c] > my2[c] for c in t.c):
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
        # このターンの相手の動きで囲まれうるユニット
        risky = 0
        if with_risk and W_RISK > 0 and RISK_MODE == 0:
            # 隣の家すべてで、(相手の数 + その隣の相手の一番多い集団) が自分の数を上回る
            for h in range(n):
                if my2[h] == 0 or not self.adj[h]:
                    continue
                if all(op2[v] + max([0] + [op2[w] for w in self.adj[v]]) > my2[v] for v in self.adj[h]):
                    risky += my2[h]
        if with_risk and W_RISK > 0 and RISK_MODE == 1:
            # 隣の家すべてに相手が届き、周りの相手の数が全部の隣の家を上回るのに足りる
            for h in range(n):
                if my2[h] == 0 or not self.adj[h]:
                    continue
                if all(self.reach[v] > my[v] for v in self.adj[h]):
                    demand = sum(my[v] + 1 for v in self.adj[h])
                    if demand <= self.supply[h]:
                        risky += my2[h]
        # (G-24)予測によらず囲まれうる家のユニット: 隣のどの家 v でも、こちらの数が「このターンに v に
        # 立てる相手の最大」に届かない
        unsafe = 0
        if with_risk and W_UNSAFE > 0:
            for h in range(n):
                if my[h] == 0 or not self.adj[h]:
                    continue
                if not any(my[v] >= self.worst[v] for v in self.adj[h]):
                    unsafe += my[h]
        # (v7)相手がこのターンに実際に囲めるユニット((v10)SUR_MODE 1: それぞれ割合 sur_chance で)
        sur = 0
        sur_pm = 0
        if with_risk and W_SUR > 0:
            for h in range(n):
                if my2[h] > 0:
                    if SUR_MODE == 0:
                        if self.surroundable(h, my):
                            sur += my2[h]
                    else:
                        sur_pm += my2[h] * self.sur_chance(h, my)
        tenth = -W_SUR * sur - W_TRISK * tri_risk - self.sur_cost(sur_pm)
        # 次のターンの ATTACK: 相手の三角形の隣の固まりは、まとめて消される(ATKR_FREE 体を超える分)
        exposed = 0
        if with_risk and W_ATKR > 0:
            for h in range(n):
                if self.attackable[h] and my2[h] > ATKR_FREE:
                    exposed += my2[h] - ATKR_FREE
        elif atk is not None and W_ATKR > 0:  # (B-6)予測した盤面: その盤面で ATTACK できる家
            for h in range(n):
                if atk[h] and my2[h] > ATKR_FREE:
                    exposed += my2[h] - ATKR_FREE
        score += (W_TRI * (held - theirs) + W_READY * ready + W_HOUSE * houses + W_KILL * killed
                  - W_LOSS * lost - W_RISK * risky - W_ATKR * exposed + W_NEAR * near_tri - W_UNSAFE * unsafe)
        return score, tenth

    def end_positions(self):
        """この側のユニットのターンの終わりの位置: (出発の家, 行き先)。SPAWN は出発の家 -1"""
        r = [(u.from_, u.at) for u in self.units]
        for k, i in enumerate(self.spawns):
            r.append((-1, self.tris[i].c[self.spawn_at[k]]))
        return r

    def add_prediction(self, w, enemy_end):
        """予測した相手の位置を重み w で足す。こちらの ATTACK で倒す家から出発するユニットは除く"""
        p = [0] * self.n
        for frm, at in enemy_end:
            if frm < 0 or not self.attacked[frm]:
                p[at] += 1
        self.preds.append((w, p))
        # (B-6)この予測の盤面で、相手の三角形が次のターンに ATTACK できる家
        atk = None
        if ATKR_PRED:
            atk = [False] * self.n
            for t in self.tris:
                if t.owner != 1 or any(p[c] < 1 for c in t.c):
                    continue
                for c in t.c:
                    for v in self.adj[c]:
                        atk[v] = True
        self.pred_atk.append(atk)

    def step7_refine(self, deadline):
        """まず1体ずつの変更(sweep)、そのあと時間いっぱい、2〜3体を同時に変える(一緒に動いた時だけ得になる手、
        たとえば角の隣の家をすべて押さえる手)。点数が上がれば採用する"""
        stall["last"] = time.perf_counter()  # (v10t)間を測るのは手順 7 の評価の間だけ
        cur = self.sweep(deadline)
        if not self.units:
            return
        rng = random.Random(12345 + self.turn)
        it = 0
        while True:
            if it % 16 == 0 and time.perf_counter() >= deadline:
                break
            if past_hard_eval():  # (v8) 絶対の締め切りは毎回見る((v10t) と、評価の間)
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
                late = False
                for v in [u.from_] + self.adj[u.from_]:
                    if v == keep:
                        continue
                    if past_hard_eval():  # (v8) 絶対の締め切りは 1 回評価するごとに見る((v10t) と、評価の間)
                        late = True
                        break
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
                if late:
                    break
                if k % 8 == 7 and time.perf_counter() >= deadline:
                    break
            for k in range(len(self.spawns)):
                keep = self.spawn_at[k]
                best_at, best = keep, cur
                late = False
                for c in range(3):
                    if c == keep:
                        continue
                    if past_hard_eval():  # (v8) SPAWN の角でも絶対の締め切りを見る((v10t) と、評価の間)
                        late = True
                        break
                    self.spawn_at[k] = c
                    s = self.evaluate()
                    if s > best:
                        best, best_at = s, c
                self.spawn_at[k] = best_at
                if best_at != keep:
                    cur = best
                    improved = True
                    tried.clear()
                if late:
                    break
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


def pred_weight(k):
    return WP[k] if k < len(WP) else 0


def plan_side(inp, turn, swap, depth, deadline):
    """1つの側(swap = True なら相手の側)のこのターンを、予測の深さ depth で、deadline までの時間で計画する。
    深さ d なら、まず相手の側を重みのある深さ k < d それぞれで計画し(手順 0。予測の持ち時間を等分)、
    その予測に対して手順 1〜7 を行う"""
    total = max(0.0, deadline - time.perf_counter())
    ends = []
    ks = [k for k in range(depth) if pred_weight(k) > 0]
    if ks:
        share = total * PRED_SHARE / 100 / len(ks)
        for k in ks:
            if past_hard():  # (v8) この予測の時間は残っていない
                break
            # (v8) 予測の締め切りは、この側の締め切りより後にしない
            e = plan_side(inp, turn, not swap, k, min(deadline, time.perf_counter() + share))
            ends.append((pred_weight(k), e.end_positions()))
    g = Game()
    g.init(inp, turn, swap)
    g.step1_attacks()
    g.step2_choose_spawns()
    g.step3_guards()
    g.step4_recycle()
    g.step5_capture()
    g.step6_leftover()
    g.build_units()
    for w, e in ends:
        g.add_prediction(w, e)
    g.step7_refine(deadline)
    return g


def main():
    lines = iter(sys.stdin.readline, "")
    n = int(next(lines))
    for _ in range(n):
        next(lines)  # 家の座標は使わない
    turn = 0
    depth = PRED_DEPTH
    while True:
        turn += 1
        inp = Input()
        try:
            inp.read(n, lines)
        except StopIteration:
            return
        start = inp.arrived  # (v8) v7 は入力を全部読んでから時計を始めていた
        budget = (0.4 if turn == 1 else SEARCH_MS / 1000) * TIME_SCALE / 100
        # (v8) 絶対の締め切り: 持ち時間の後に HARD_MS - SEARCH_MS(この余裕は TIME_SCALE で縮めない。実時間の遅れのためなので)
        global hard_deadline
        hard_deadline = start + budget + (HARD_MS - SEARCH_MS) / 1000
        # (v10t)最近のターンに間が見えていたら、このターンの持ち時間と絶対の締め切りを始めから減らす
        stall["on"] = turn >= 2
        stall["max_us"] = 0
        stall["base"] = hard_deadline
        stall["cut_us"] = stall_cut(stall["mem_us"]) if stall["on"] and stall["age"] < STALL_TURNS else 0
        budget -= stall["cut_us"] / 1e6
        hard_deadline = stall["base"] - stall["cut_us"] / 1e6
        # 0〜7. 相手の動きを予測して(手順 0 は plan_side の中)、こちらのターンを計画する
        g = plan_side(inp, turn, False, depth, start + budget)
        if turn == 1 and DEPTH_AUTO:
            # 普通のターンなら何回評価できるか(1ターン目は 400ms、普通は SEARCH_MS)
            est = g.eval_count * SEARCH_MS // 400
            depth = 3 if est >= DEPTH3_EVALS else 2
        cmds = g.step8_commands()
        print(";".join(cmds) if cmds else "WAIT", flush=True)
        # (v10t)このターンの一番長い間を、続く STALL_TURNS ターンのために覚える
        if stall["max_us"] >= STALL_US:
            stall["mem_us"] = max(stall["mem_us"], stall["max_us"]) if stall["age"] < STALL_TURNS else stall["max_us"]
            stall["age"] = 0
        elif stall["age"] < (1 << 20):
            stall["age"] += 1


if __name__ == "__main__":
    main()
