// まね bot(C++ 版)。Bronze・Silver 上位プレイヤーと、Gold で v4 に勝つ相手の動きをまねた練習相手。提出用ではない。
// 読む用の Python 版は mimic.py(同じ手順・同じ番号)。
// もとにした調査: reports/2026-11-03_E21_top_bots_study.md(Bronze)、reports/2026-11-03_E22_silver_top_study.md(Silver)
//
// 使い方:
//   Silver 上位型(下の namespace top。ATTACK を使う。リーグ1で使う時は --no-attack):
//   mimic --style mimic_silver           ArturBieniek・DomiKo 型: 使える三角形は全部 SPAWN、ターン15から ATTACK
//   mimic --style mimic_silver_noattack  Arnaud.Net 型: 同じで ATTACK しない
//   mimic --style mimic_silver_banker    Shymohn 型: 持っている三角形が多いと点を貯める。ATTACK しない
//   mimic --style mimic_silver --set wPred0=0   調整用に値を変える(名前は top::Params)
//   Gold 型(同じ namespace top に S1b ADD_PATH などを足した。リーグ3 = Gold で使う):
//   mimic --style mimic_gold             ターン8から ATTACK、リードしたら ADD_PATH、予測1段。v4(CodinGame 相当)に約 56% 勝つ
//   mimic --style mimic_gold_saver       同じでターン14から SPAWN を半分に(SPAWN の総数が本物に近い)
//   mimic --style mimic_gold_strong      同じで予測2段(強い版)
//   Bronze 上位型(前の版。この下の手順1〜6):
//   mimic --style mimic_spawner       GlobeMaster17・Arnaud.Net 型: 持っている三角形をほぼ全部 SPAWN
//   mimic --style mimic_banker        Shymohn・orangebird 型: 序盤は SPAWN、持っている三角形が 8個以上で点を貯める
//   mimic --style mimic_full_corner   metwesse 型: 角にユニットがいる三角形だけ SPAWN、ユニットは固めて置く
//   mimic --list
//
// Bronze 上位型の1ターンの手順(Python 版と同じ番号):
//   手順1  入力を読む
//   手順2  三角形を分ける(自分の / 取れる / 使ったあと取り直し待ち / 相手の)
//   手順3  SPAWN する三角形を style ごとに選ぶ
//   手順4  「動かすもの」を作る: 動かせるユニット1体ずつ(その場 / 隣の家)と、SPAWN 1つずつ(出す角)
//   手順4b 三角形を取る計画: 安い三角形から、必要な家(3つの角、または2つの角 + 3つ目の角の隣の家すべて)に
//          近いユニットを割り当てる。割り当てた家が、そのユニットの行き先
//   手順5  盤面の評価 + ユニットごとの点(行き先までの距離)が上がる限り、1つずつ選び直す(山登り)
//   手順6  MOVE(隣の家へ1歩)と SPAWN を出す
//
// 盤面の評価(手順5、相手は動かないとみなす):
//   (a) 囲まれて死ぬユニットを先に消す   (b) 家の持ち主   (c) 三角形: 取れる / 取り直し待ちの角を空ける / 持っている三角形を守る
//   (d) 相手を囲んで倒す   (e) 家の数・散らばり・1軒に置きすぎない
//   ユニットごとの点: 計画の行き先までの距離、行き先がなければ、まだ自分のものでない家までの距離(どちらも減点)
// 標準入出力で審判(シミュレーター)とやりとりする。デバッグ表示は標準エラーへ。

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <deque>
#include <random>
#include <tuple>
#include <iostream>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <vector>

using namespace std;

static const int INF = 1000000000;
static bool g_debug = false;  // --debug: 標準エラーに様子を出す

// ---------------------------------------------------------------------------
// style ごとの設定
// ---------------------------------------------------------------------------

enum SpawnRule { SPAWN_ALL, SPAWN_BANK, SPAWN_FULL };

struct Style {
    const char* name;
    const char* desc;
    SpawnRule rule;
    double wSpread;  // ユニットのいる家 1軒あたり
    int cap;         // 1軒に置く数の目安。超えた分は減点
    double wFull;    // 3つの角すべてにユニットがいる三角形 1つあたり(metwesse 型)
    double enough;   // ユニットが相手のこの倍数以上(かつ家の数以上)なら SPAWN を控える。0 = 控えない
};

static const Style STYLES[] = {
    {"mimic_spawner", "GlobeMaster17・Arnaud.Net 型: 持っている三角形をほぼ全部 SPAWN", SPAWN_ALL, 2.0, 2, 0.0, 0.0},
    {"mimic_banker", "Shymohn・orangebird 型: 序盤は SPAWN、8個以上で点を貯める", SPAWN_BANK, 2.0, 2, 0.0, 2.0},
    {"mimic_full_corner", "metwesse 型: 角にユニットがいる三角形だけ SPAWN、ユニットは固めて置く", SPAWN_FULL, 0.5, 4, 12.0, 0.0},
};

// 評価の重み(全 style 共通)
static const double W_CAPTURE = 100;    // 取れる三角形の3つの角が全部自分のもの
static const double W_CAPTURE_OPP = 30; // それが相手の三角形なら上乗せ
static const double W_PART = 2;         // 取れる三角形の角が k 個自分のもの: W_PART * k^2
static const double W_VACATE = 40;      // 取り直し待ちの三角形の3つの角から自分のユニットがいなくなる
static const double W_VACATE_PART = 5;  // その途中(空いた角 1つあたり)
static const double W_BLOCK_UNIT = 3;   // 取り直し待ちの三角形の角に残るユニット 1体あたり(減点)
static const double W_LOSE = 60;        // 持っている三角形の3つの角が全部相手のもの(取られる)
static const double W_LOSE_PART = 8;    // 持っている三角形の角が相手のもの(1つあたり)
static const double W_DIE = 50;         // 囲まれて確実に死ぬユニット 1体あたり
static const double W_RISK = 8;         // 相手が動けば囲まれうるユニット 1体あたり
static const double W_KILL = 25;        // 囲んで倒せる相手のユニット 1体あたり
static const double W_OWN = 3;          // 自分のものの家 1軒あたり
static const double W_OPP_OWN = 2;      // 相手のものの家 1軒あたり(減点)
static const double W_CROWD = 6;        // 1軒に cap を超えて置いた 1体あたり(減点)
static const double W_DIST = 1.5;       // まだ自分のものでない家までの距離 1あたり(ユニット1体ごと、減点)
static const double W_PLAN = 20;        // 計画の行き先までの距離 1あたり(ユニットごと、減点)
static const double PLAN_MAX_COST = 80; // 計画: これより高くつく三角形は狙わない
static const int BANK_LIMIT = 8;        // banker: 持っている三角形がこの数以上なら貯める
static const int FULL_MIN = 2;          // full_corner: 角にユニットがいる数がこれ以上なら SPAWN
static const int BANK_ALL = 3;          // banker: 持っている三角形がこの数以下なら全部 SPAWN
static const int SPAWNER_LATE_TURN = 20;  // spawner: このターンから 4つに3つだけ SPAWN
static const double CLOSE_OUT = 0.6;    // 全三角形のこの割合以上を持ったら SPAWN をやめて 80% 支配を狙う

// ---------------------------------------------------------------------------
// 盤面(手順1)
// ---------------------------------------------------------------------------

struct Tri {
    array<int, 3> c;
    int owner;  // 0 = 自分、1 = 相手、-1 = なし
    bool meCan, opCan;
};

struct State {
    int n = 0, turn = 0;
    vector<int> mu, ou;
    vector<vector<int>> adj;
    vector<Tri> tris;
    vector<vector<int>> dist;
    vector<pair<int, int>> linkable;  // つけられる道(Gold = リーグ3 のみ。それ未満は空)
};

static bool readTurn(State& st, int n, int turn) {
    st = State();
    st.n = n;
    st.turn = turn;
    int s0, s1;
    if (!(cin >> s0 >> s1)) return false;
    st.mu.assign(n, 0);
    st.ou.assign(n, 0);
    for (int i = 0; i < n; i++) {
        int h, a, b;
        if (!(cin >> h >> a >> b)) return false;
        if (h >= 0 && h < n) { st.mu[h] = a; st.ou[h] = b; }
    }
    st.adj.assign(n, {});
    int pc;
    if (!(cin >> pc)) return false;
    for (int i = 0; i < pc; i++) {
        int a, b;
        if (!(cin >> a >> b)) return false;
        st.adj[a].push_back(b);
        st.adj[b].push_back(a);
    }
    for (auto& v : st.adj) sort(v.begin(), v.end());
    int tc;
    if (!(cin >> tc)) return false;
    for (int i = 0; i < tc; i++) {
        Tri t;
        int mc, oc;
        if (!(cin >> t.c[0] >> t.c[1] >> t.c[2] >> t.owner >> mc >> oc)) return false;
        t.meCan = mc == 1;
        t.opCan = oc == 1;
        st.tris.push_back(t);
    }
    int lc;
    if (!(cin >> lc)) return false;
    for (int i = 0; i < lc; i++) {
        int a, b;
        if (!(cin >> a >> b)) return false;
        st.linkable.push_back({a, b});
    }
    st.dist.assign(n, vector<int>(n, INF));
    for (int s = 0; s < n; s++) {
        auto& d = st.dist[s];
        d[s] = 0;
        queue<int> q;
        q.push(s);
        while (!q.empty()) {
            int u = q.front();
            q.pop();
            for (int v : st.adj[u])
                if (d[v] == INF) { d[v] = d[u] + 1; q.push(v); }
        }
    }
    return true;
}

// 家の持ち主(ルールブック4章)。m = 自分、o = 相手のユニット数
static int ownerOf(const State& st, const vector<int>& m, const vector<int>& o, int h) {
    const auto& nb = st.adj[h];
    if (!nb.empty()) {
        bool all0 = true, all1 = true;
        for (int v : nb) {
            if (!(m[v] > o[v])) all0 = false;
            if (!(o[v] > m[v])) all1 = false;
        }
        if (all0) return 0;
        if (all1) return 1;
    }
    if (m[h] > o[h]) return 0;
    if (o[h] > m[h]) return 1;
    return -1;
}

// ---------------------------------------------------------------------------
// 手順2: 三角形を分ける
// ---------------------------------------------------------------------------

enum Kind { MINE, CAPTURABLE, BLOCKED, OTHER };

static Kind kindOf(const Tri& t) {
    if (t.owner == 0) return MINE;           // 自分の(このターン使える)
    if (t.meCan) return CAPTURABLE;          // 取れる(誰のものでもない / 相手の)
    if (t.owner == -1) return BLOCKED;       // 自分が使ったあと、まだ角に自分のユニットがいる
    return OTHER;
}

// ---------------------------------------------------------------------------
// 手順3: SPAWN する三角形を選ぶ
// ---------------------------------------------------------------------------

static vector<int> chooseSpawns(const State& st, const Style& style) {
    vector<int> mine;
    for (int i = 0; i < (int)st.tris.size(); i++) if (st.tris[i].owner == 0) mine.push_back(i);
    int total = (int)st.tris.size();
    // 3-1 全三角形の 60% 以上を持ったら、SPAWN をやめて 80% 支配を狙う(上位の試合は 14〜18 ターンで支配して終わる)
    if (total > 0 && mine.size() >= CLOSE_OUT * total) return {};
    vector<int> owners(st.n);
    for (int h = 0; h < st.n; h++) owners[h] = ownerOf(st, st.mu, st.ou, h);
    auto threatened = [&](int i) {  // 2つ以上の角が相手のもの(取られそう)
        int opCorners = 0;
        for (int c : st.tris[i].c) opCorners += owners[c] == 1;
        return opCorners >= 2;
    };
    vector<int> r;
    // 3-1b ユニットが十分(相手の enough 倍以上、かつ家の数以上)なら、取られそうな三角形だけ使う
    int myUnits = 0, opUnits = 0;
    for (int h = 0; h < st.n; h++) { myUnits += st.mu[h]; opUnits += st.ou[h]; }
    if (style.enough > 0 && myUnits >= style.enough * opUnits && myUnits >= st.n) {
        for (int i : mine) if (threatened(i)) r.push_back(i);
        return r;
    }
    if (style.rule == SPAWN_ALL) {
        // 3-2 spawner: 全部。ターン20以降は4つに3つ(ログ: GlobeMaster17 はターン20以降 70〜86%、Arnaud.Net は 100%)
        for (int k = 0; k < (int)mine.size(); k++)
            if (st.turn < SPAWNER_LATE_TURN || k % 4 != 3) r.push_back(mine[k]);
    } else if (style.rule == SPAWN_BANK) {
        // 3-3 banker: 3個以下なら全部、4〜7個なら相手に近い半分、8個以上なら取られそうな三角形(2つ以上の角が相手のもの)だけ
        //     (ログ: Shymohn は持っている数 1〜3 で 79〜100%、4〜7 で 25〜65%、8以上で 0〜17%)
        //     ただし相手のユニットの方が多い間は、8個以上でも半分を使う(貯めている間に数で押し切られないように)
        int k = (int)mine.size();
        if (k <= BANK_ALL) return mine;
        if (k < BANK_LIMIT || myUnits < opUnits) {
            vector<pair<int, int>> byDist;  // (相手のユニットまでの距離, 三角形)
            for (int i : mine) {
                int d = INF;
                for (int c : st.tris[i].c)
                    for (int h = 0; h < st.n; h++) if (st.ou[h] > 0) d = min(d, st.dist[c][h]);
                byDist.push_back({d, i});
            }
            sort(byDist.begin(), byDist.end());
            for (int j = 0; j < (k + 1) / 2; j++) r.push_back(byDist[j].second);
            return r;
        }
        for (int i : mine) if (threatened(i)) r.push_back(i);
    } else {
        // 3-4 full_corner: 角に自分のユニットがいる数が FULL_MIN 以上の三角形だけ。
        //     調査のルールは「3つの角すべて」だが、ログでは metwesse は 2つの角の三角形も 100% 使っていた(sparring/README.md)
        for (int i : mine) {
            const auto& c = st.tris[i].c;
            if ((st.mu[c[0]] > 0) + (st.mu[c[1]] > 0) + (st.mu[c[2]] > 0) >= FULL_MIN) r.push_back(i);
        }
    }
    return r;
}

// ---------------------------------------------------------------------------
// 手順5: 盤面の評価
// ---------------------------------------------------------------------------

struct Evaluator {
    const State& st;
    const Style& style;
    vector<char> spawned;   // このターン SPAWN に使う三角形
    vector<char> goal;      // まだ自分のものでない家(近づく目標)
    vector<int> goalDist;   // 家 -> 一番近い目標までの距離

    Evaluator(const State& s, const Style& sty, const vector<int>& spawnIdx) : st(s), style(sty) {
        spawned.assign(st.tris.size(), 0);
        for (int i : spawnIdx) spawned[i] = 1;
        goal.assign(st.n, 0);
        for (int h = 0; h < st.n; h++) goal[h] = ownerOf(st, st.mu, st.ou, h) != 0;
        goalDist.assign(st.n, 0);
        for (int h = 0; h < st.n; h++) {
            int d = INF;
            for (int g = 0; g < st.n; g++) if (goal[g]) d = min(d, st.dist[h][g]);
            goalDist[h] = d >= INF ? 0 : d;
        }
    }

    // m = 動かしたあとの自分のユニット数(SPAWN で出るユニットを含む)
    double operator()(vector<int> m) const {
        const auto& o = st.ou;
        double e = 0;
        // (a) 囲まれて死ぬ: 隣の家すべてで相手の方が多い
        for (int h = 0; h < st.n; h++) {
            if (m[h] == 0 || st.adj[h].empty()) continue;
            bool dead = true, risky = true;
            for (int v : st.adj[h]) {
                if (!(o[v] > m[v])) dead = false;
                int pot = o[v];
                for (int w : st.adj[v]) if (w != h) pot += o[w];
                if (!(pot > m[v])) risky = false;
            }
            if (dead) {
                e -= W_DIE * m[h];
                m[h] = 0;
            } else if (risky) {
                e -= W_RISK * m[h];
            }
        }
        // (b) 家の持ち主
        vector<int> own(st.n);
        for (int h = 0; h < st.n; h++) {
            own[h] = ownerOf(st, m, o, h);
            if (own[h] == 0) e += W_OWN;
            else if (own[h] == 1) e -= W_OPP_OWN;
        }
        // (c) 三角形
        for (int i = 0; i < (int)st.tris.size(); i++) {
            const Tri& t = st.tris[i];
            int k = 0, kOpp = 0, empty = 0, occupied = 0;
            for (int c : t.c) {
                k += own[c] == 0;
                kOpp += own[c] == 1;
                empty += m[c] == 0;
                occupied += m[c] > 0;
            }
            Kind kind = spawned[i] ? BLOCKED : kindOf(t);
            if (kind == CAPTURABLE) {
                if (k == 3) e += W_CAPTURE + (t.owner == 1 ? W_CAPTURE_OPP : 0);
                else e += W_PART * k * k;
            } else if (kind == BLOCKED) {
                if (empty == 3) {
                    e += W_VACATE;
                } else {
                    e += W_VACATE_PART * empty;
                    for (int c : t.c) e -= W_BLOCK_UNIT * m[c];
                }
            } else if (kind == MINE) {
                if (kOpp == 3) e -= W_LOSE;
                else e -= W_LOSE_PART * kOpp;
            }
            if ((kind == MINE || kind == CAPTURABLE) && occupied == 3) e += style.wFull;
        }
        // (d) 囲んで倒せる相手
        for (int h = 0; h < st.n; h++) {
            if (o[h] == 0 || st.adj[h].empty()) continue;
            bool dead = true;
            for (int v : st.adj[h]) if (!(m[v] > o[v])) { dead = false; break; }
            if (dead) e += W_KILL * o[h];
        }
        // (e) 散らばり・置きすぎ((f) 目標への近さはユニットごとに pieceTerm で)
        for (int h = 0; h < st.n; h++) {
            if (m[h] == 0) continue;
            e += style.wSpread;
            if (m[h] > style.cap) e -= W_CROWD * (m[h] - style.cap);
        }
        return e;
    }
};

// ---------------------------------------------------------------------------
// 手順4〜6
// ---------------------------------------------------------------------------

struct Piece {
    bool isSpawn;   // false: ユニット 1体、true: SPAWN 1つ
    int from;       // ユニットのいる家 / SPAWN する三角形の番号
    vector<int> options;  // 行き先(ユニット: その場と隣の家、SPAWN: 出す角)
    int choice;     // options の何番目か
    int target;     // 手順4b で割り当てた行き先の家(-1 = なし)
};

// 手順4b: 三角形を取る計画。取れる三角形ごとに「必要な家」の組を作り、近いユニットを割り当てる。
//   必要な家の組(安い方を選ぶ): 3つの角すべて、または「2つの角 + 3つ目の角の隣の家すべて」(3つ目の角は空き家のまま取る)
//   必要な数は、その家の相手のユニット数 + 1。安い三角形から順に、ユニットがなくなるまで
// 必要な家の組 req に、pool のユニットを割り当てる。先にその家にいるユニットをそのまま使い、
// 足りない分は近いユニットから。割り当て (pieces の番号, 家) と、その手間(距離 + 1 の合計)を返す
static double assignReq(const State& st, const vector<Piece>& pieces, vector<int> pool, vector<int> have,
                        const vector<int>& req, const vector<char>& blockedCorner, vector<pair<int, int>>& out) {
    out.clear();
    double cost = 0;
    for (int h : req) {  // その家にいるユニットはそのまま
        for (int k = 0; k < (int)pool.size() && have[h] < st.ou[h] + 1;) {
            if (pieces[pool[k]].from == h) {
                out.push_back({pool[k], h});
                pool.erase(pool.begin() + k);
                have[h]++;
                cost += 1;
            } else {
                k++;
            }
        }
    }
    for (int h : req) {  // 足りない分は近いユニットから
        while (have[h] < st.ou[h] + 1) {
            int bi = -1;
            for (int k = 0; k < (int)pool.size(); k++)
                if (bi < 0 || st.dist[pieces[pool[k]].from][h] < st.dist[pieces[pool[bi]].from][h]) bi = k;
            if (bi < 0 || st.dist[pieces[pool[bi]].from][h] >= INF) return 1e18;
            cost += st.dist[pieces[pool[bi]].from][h] + 1.0 + (blockedCorner[h] ? 3.0 : 0.0);
            out.push_back({pool[bi], h});
            pool.erase(pool.begin() + bi);
            have[h]++;
        }
    }
    return cost;
}

static void planCaptures(const State& st, vector<Piece>& pieces, const vector<char>& blockedCorner) {
    vector<int> pool;  // まだ割り当てていないユニット(pieces の番号)
    for (int i = 0; i < (int)pieces.size(); i++) if (!pieces[i].isSpawn) pool.push_back(i);
    vector<int> have(st.n, 0);
    vector<char> done(st.tris.size(), 0);
    vector<pair<int, int>> tmp, bestAssign;
    while (!pool.empty()) {
        double bestCost = 1e18;
        int bestTri = -1;
        for (int ti = 0; ti < (int)st.tris.size(); ti++) {
            const Tri& t = st.tris[ti];
            if (done[ti] || kindOf(t) != CAPTURABLE) continue;
            vector<vector<int>> options = {{t.c[0], t.c[1], t.c[2]}};
            for (int f = 0; f < 3; f++) {
                vector<int> req;
                for (int c : t.c) if (c != t.c[f]) req.push_back(c);
                for (int v : st.adj[t.c[f]]) if (v != req[0] && v != req[1]) req.push_back(v);
                options.push_back(req);
            }
            for (auto& req : options) {
                double cost = assignReq(st, pieces, pool, have, req, blockedCorner, tmp);
                if (cost >= 1e17) continue;
                if (t.owner == 1) cost -= 2;  // 相手の三角形は少し優先
                if (cost < bestCost) { bestCost = cost; bestTri = ti; bestAssign = tmp; }
            }
        }
        if (bestTri < 0 || bestCost > PLAN_MAX_COST) break;
        done[bestTri] = 1;
        for (auto& a : bestAssign) {
            pieces[a.first].target = a.second;
            pool.erase(find(pool.begin(), pool.end(), a.first));
            have[a.second]++;
        }
    }
}

// ユニットごとの点: 計画の行き先があればそこへの距離、なければまだ自分のものでない家への距離(減点)
static double pieceTerm(const State& st, const Evaluator& ev, const Piece& p, int choice) {
    if (p.isSpawn) return 0;
    int at = p.options[choice];
    if (p.target >= 0) return -W_PLAN * st.dist[at][p.target];
    return -W_DIST * ev.goalDist[at];
}

static string decide(const State& st, const Style& style) {
    // 手順3
    vector<int> spawns = chooseSpawns(st, style);
    // 手順4
    vector<Piece> pieces;
    for (int h = 0; h < st.n; h++) {
        for (int u = 0; u < st.mu[h]; u++) {
            Piece p{false, h, {h}, 0, -1};
            for (int v : st.adj[h]) p.options.push_back(v);
            pieces.push_back(p);
        }
    }
    for (int i : spawns) {
        const auto& c = st.tris[i].c;
        Piece p{true, i, {}, 0, -1};
        if (style.rule == SPAWN_FULL) {
            // metwesse 型: 一番多くユニットがいる角に出す
            int best = c[0];
            for (int x : c) if (st.mu[x] > st.mu[best]) best = x;
            p.options = {best};
        } else {
            p.options = {c[0], c[1], c[2]};
        }
        pieces.push_back(p);
    }
    // 手順4b: 三角形を取る計画(取り直し待ちの三角形の角は、できれば使わない)
    Evaluator eval(st, style, spawns);
    vector<char> blockedCorner(st.n, 0);
    for (int i = 0; i < (int)st.tris.size(); i++)
        if (eval.spawned[i] || kindOf(st.tris[i]) == BLOCKED)
            for (int c : st.tris[i].c) blockedCorner[c] = 1;
    planCaptures(st, pieces, blockedCorner);
    // 手順5: 山登り。1つずつ選び直し、評価(盤面 + ユニットごとの点)が上がる選択に変える。上がらなくなるまで(最大8周)
    vector<int> m(st.n, 0);
    for (auto& p : pieces) m[p.options[p.choice]]++;
    double cur = eval(m);
    for (int pass = 0; pass < 8; pass++) {
        bool improved = false;
        for (auto& p : pieces) {
            int bestChoice = p.choice;
            double base = pieceTerm(st, eval, p, p.choice);
            double best = cur;
            m[p.options[p.choice]]--;
            for (int k = 0; k < (int)p.options.size(); k++) {
                if (k == p.choice) continue;
                m[p.options[k]]++;
                double v = eval(m) - base + pieceTerm(st, eval, p, k);
                m[p.options[k]]--;
                if (v > best + 1e-9) { best = v; bestChoice = k; }
            }
            p.choice = bestChoice;
            m[p.options[p.choice]]++;
            if (best > cur + 1e-9) { cur = eval(m); improved = true; }
        }
        if (!improved) break;
    }
    if (g_debug) {
        fprintf(stderr, "plan:");
        for (auto& p : pieces)
            if (!p.isSpawn) fprintf(stderr, " %d->%d(%d)", p.from, p.options[p.choice], p.target);
        fprintf(stderr, "\n");
    }
    // 手順6: 出力。同じ (家, 行き先) の MOVE はまとめる
    map<pair<int, int>, int> moves;
    vector<pair<int, int>> order;
    string out;
    for (auto& p : pieces) {
        if (p.isSpawn) continue;
        int to = p.options[p.choice];
        if (to == p.from) continue;
        auto key = make_pair(p.from, to);
        if (!moves.count(key)) order.push_back(key);
        moves[key]++;
    }
    auto add = [&](const string& s) {
        if (!out.empty()) out += ";";
        out += s;
    };
    for (auto& k : order)
        add("MOVE " + to_string(k.first) + " " + to_string(k.second) + " " + to_string(moves[k]));
    for (auto& p : pieces) {
        if (!p.isSpawn) continue;
        const auto& c = st.tris[p.from].c;
        int a = p.options[p.choice];
        string s = "SPAWN " + to_string(a);
        for (int x : c) if (x != a) s += " " + to_string(x);
        add(s);
    }
    return out.empty() ? "WAIT" : out;
}

// ===========================================================================
// Silver 上位型(mimic_silver など)の手順。E-22 の調査(reports/2026-11-03_E22_silver_top_study.md)をもとにした。
// 盤面の計算と局所探索のしくみは v3(versions/v3/bot.cpp)と同じ形で、上位の動きに合わせて次を変えた:
//   - SPAWN: 持っている三角形のうち、2つ以上の角に自分のユニットがいるものは全部使う(上位は約 97%)
//   - ATTACK: ターン atkTurn(15)以降、自分のユニットもいて相手が atkMin(4)体以上いる家に、1ターン1発
//     (上位は ターン15 以降が 87%、入り混じった家が 93%)
//   - 相手の動きの予測を2段にする: 「自分を予測して動く相手」を予測する(v3 は「予測なしで動く相手」を予測する)。
//     採点は「相手が動かない」「2段の予測」「1段の予測」の重み付き平均(10 : wPred 60 : wPred0 30)
//   - 行き先の安全条件(R1: 行き先の隣に「相手が一斉に動いても自分が優勢のまま残る家」が1つもない家は減点)は
//     wUnsafe で入れられるが、入れると弱くなったので既定は 0(sparring/README.md)
// 手順の番号(Python 版 mimic.py と同じ):
//   S0 相手の動きを予測する   S1 ATTACK を決める   S2 SPAWN する三角形を決める   S3 守る家を決める
//   S4 使った三角形の角を空ける   S5 三角形を取りに行く   S6 余ったユニットを1体ずつ散らす
//   S7 局所探索(各ユニットの1歩と SPAWN の角を選び直し、ターンの終わりの盤面を採点)   S8 コマンドを出す
// ===========================================================================

namespace top {

// 調整できる値(--set NAME=VALUE で変えられる。style ごとの既定値は TopStyle)
struct Params {
    int spawnMinCorners = 2;  // SPAWN する三角形: 自分のユニットがいる角の数がこれ以上
    int atkTurn = 15;         // このターンから ATTACK する(0 = しない)
    int atkMin = 4;           // ATTACK する家の相手のユニット数(3 だと本物の2倍撃った)
    int atkMixed = 1;         // 1 = 自分のユニットもいる家(入り混じった家)だけを撃つ(上位は撃つ家の 93%)
    int atkPerTurn = 1;       // 1ターンの ATTACK の数の上限(上位は同じターンに複数発をあまり撃たない)
    int spawnRule = 0;        // 0 = 使える三角形は全部 SPAWN、1 = banker(持っている数が多いと貯める)
    int wTri = 10;            // 持っている三角形(相手に取られるものは −)
    int wReady = 4;           // 使った三角形で、3つの角が空いたもの
    int wHouse = 1;           // 自分のものの家
    int wKill = 5;            // 囲んで倒す相手のユニット
    int wLoss = 8;            // 囲まれて失う自分のユニット
    int wUnsafe = 0;          // 行き先の安全条件(R1)を満たさない家にいるユニット(減点)
    int wRisk = 2;            // 相手の動きで囲まれうるユニット(v3 と同じ簡単な判定)
    int wAtkr = 3;            // 相手が次のターンに ATTACK できる家に置いた3体目以降
    int wNear = 1;            // 次のターンに取れそうな三角形
    int wDist = 2;            // 計画した目的地までの距離(1歩ごと)
    int wStay = 0;            // その場に残るユニット(減点。上位は 9割を動かす)
    int wPred = 60;           // 予測した相手の動きでの点数の重み(x10。静止 : 予測 = 10 : wPred)
    int searchMs = 30;        // 1ターンの持ち時間(1ターン目は 400ms)
    int predShare = 30;       // そのうち予測に使う割合(%)
    int wPred0 = 30;          // predDepth 2 のとき、「予測なしで動く相手」の予測も足す重み(x10)
    int predDepth = 2;        // 予測の深さ(0 = 予測なし、1 = 相手は予測なしで動く、2 = 相手も自分を予測して動く)
    int maxStack = 3;         // 余ったユニット: 1つの家に向かうのはこの数まで
    int closeOut = 60;        // 全三角形のこの % 以上を持ったら SPAWN をやめる
    // Gold 上位型(mimic_gold)で足したもの
    int addPath = 0;          // 1 = ADD_PATH で自分の新しい三角形を作る(S1b)
    int addMinUnits = 12;     // ADD_PATH: 自分のユニットがこの数以上で
    int addLead = 0;          // ADD_PATH: 自分のユニット - 相手のユニットがこの数以上(リードしている時だけ)
    int addPerTurn = 1;       // ADD_PATH: 1ターンの上限
    int addOwnedPct = 0;      // ADD_PATH: 全三角形のこの % 以上を持っている時だけ
    int addMax = 99;          // ADD_PATH: 1試合の上限(自分が実際に出した数)
    int spawnLateTurn = 0;    // このターンから、使える三角形の spawnLatePct % だけ SPAWN する(0 = しない)
    int spawnLatePct = 100;   // (相手に近い三角形から。Gold の相手は ターン 15 以降 SPAWN が減る)
};

static const int INF = 1000000000;

struct Tri {
    int c[3];
    int owner, meCan, opCan;
};

struct Input {
    int n = 0, myScore = 0, opScore = 0;
    vector<int> mu, ou;
    vector<vector<int>> adj;
    vector<Tri> tris;
    vector<pair<int, int>> linkable;
    int addUsed = 0;  // この試合で自分が出した ADD_PATH の数(予測の相手の側も同じ値を使う)
};

struct Engine {
    const Params &P;
    int n = 0, turn = 0;
    vector<int> mu, ou;
    vector<vector<int>> adj;
    vector<Tri> tris;
    vector<vector<int>> dist, trisOf, pd;
    vector<int> opd;
    vector<bool> trap;
    int myUnits = 0, opUnits = 0;
    vector<int> freeU, have;
    vector<bool> forbidden;
    vector<pair<int, int>> moves;
    vector<int> spawns;
    vector<bool> usedTri;
    vector<pair<int, int>> attacks;  // (三角形, 的の家)
    vector<pair<int, pair<int, int>>> addPaths;  // (三角形, (角, つなぐ家))
    vector<pair<int, int>> linkable;
    int addUsed = 0;

    explicit Engine(const Params &p) : P(p) {}

    // swap = true: 相手の側から見る(S0 の予測用)
    void init(const Input &in, int turn_, bool swap) {
        n = in.n;
        turn = turn_;
        mu = swap ? in.ou : in.mu;
        ou = swap ? in.mu : in.ou;
        adj = in.adj;
        tris = in.tris;
        if (swap)
            for (auto &t : tris) {
                if (t.owner != -1) t.owner = 1 - t.owner;
                std::swap(t.meCan, t.opCan);
            }
        dist.assign(n, vector<int>(n, INF));
        for (int s = 0; s < n; s++) {
            auto &d = dist[s];
            d[s] = 0;
            deque<int> q{s};
            while (!q.empty()) {
                int u = q.front();
                q.pop_front();
                for (int v : adj[u])
                    if (d[v] == INF) {
                        d[v] = d[u] + 1;
                        q.push_back(v);
                    }
            }
        }
        trisOf.assign(n, {});
        for (int i = 0; i < (int)tris.size(); i++)
            for (int c : tris[i].c) trisOf[c].push_back(i);
        opd.assign(n, INF);
        for (int h = 0; h < n; h++)
            for (int x = 0; x < n; x++)
                if (ou[x] > 0 && dist[h][x] < opd[h]) opd[h] = dist[h][x];
        myUnits = opUnits = 0;
        for (int h = 0; h < n; h++) {
            myUnits += mu[h];
            opUnits += ou[h];
        }
        trap.assign(n, false);  // 隣の家すべてで相手が多い: このターンそこにいると死ぬ
        for (int h = 0; h < n; h++) {
            if (adj[h].empty()) continue;
            bool all = true;
            for (int v : adj[h])
                if (!(ou[v] > mu[v])) all = false;
            trap[h] = all;
        }
        freeU = mu;
        have.assign(n, 0);
        forbidden.assign(n, false);
        moves.clear();
        spawns.clear();
        attacks.clear();
        addPaths.clear();
        linkable = in.linkable;
        addUsed = in.addUsed;
        usedTri.assign(tris.size(), false);
    }

    int owner(int h) const {
        if (!adj[h].empty()) {
            bool allMe = true, allOp = true;
            for (int v : adj[h]) {
                if (!(mu[v] > ou[v])) allMe = false;
                if (!(ou[v] > mu[v])) allOp = false;
            }
            if (allMe) return 0;
            if (allOp) return 1;
        }
        if (mu[h] > ou[h]) return 0;
        if (ou[h] > mu[h]) return 1;
        return -1;
    }
    int threat(int h) const {
        int t = ou[h];
        for (int v : adj[h]) t = max(t, ou[v]);
        return t;
    }
    bool safe(int i) const {
        int k = 0;
        for (int c : tris[i].c)
            if (opd[c] <= 2) k++;
        return k < 2;
    }
    int needCap(int h) const { return max({1, ou[h] + 1, threat(h)}); }
    int needSur(int h) const { return max(1, ou[h] + 1); }
    int needGuard(int h) const { return max(1, threat(h) + 1); }

    vector<int> recycleCandidates() const {
        vector<int> res;
        for (int i = 0; i < (int)tris.size(); i++) {
            const Tri &t = tris[i];
            if ((t.owner == -1 && t.meCan == 0) || usedTri[i]) {
                int close = 0;
                for (int c : t.c)
                    if (opd[c] <= 1) close++;
                if (close < 2) res.push_back(i);
            }
        }
        return res;
    }
    int nearestFree(int c) const {
        int best = -1;
        for (int h = 0; h < n; h++)
            if (freeU[h] > 0 && pd[c][h] < INF && (best == -1 || pd[c][h] < pd[c][best])) best = h;
        return best;
    }
    void send(int h, int c, int k) {
        freeU[h] -= k;
        have[c] += k;
        for (int i = 0; i < k; i++)
            if (h != c) moves.push_back({h, c});
    }

    // S1 ATTACK: 自分の三角形の3つの角に動かないユニットが1体ずつあり、角の隣の家に相手が atkMin 体以上
    //    (ターン atkTurn 以降。1つの家には1発だけ。相手の多い家から)
    void s1Attacks() {
        if (P.atkTurn <= 0 || turn < P.atkTurn) return;
        vector<bool> hit(n, false);
        while (true) {
            int bt = -1, bh = -1, bv = 0;
            for (int i = 0; i < (int)tris.size(); i++) {
                const Tri &t = tris[i];
                if (t.owner != 0 || usedTri[i]) continue;
                if (freeU[t.c[0]] < 1 || freeU[t.c[1]] < 1 || freeU[t.c[2]] < 1) continue;
                for (int h = 0; h < n; h++) {
                    if (hit[h] || ou[h] < P.atkMin) continue;
                    bool near = false;
                    for (int c : t.c)
                        for (int v : adj[c])
                            if (v == h) near = true;
                    if (!near) continue;
                    if (P.atkMixed && mu[h] == 0) continue;  // 入り混じった家だけ
                    // 入り混じった家(自分のユニットもいる家)を少し優先(上位は 93%)
                    int val = ou[h] * 2 + (mu[h] > 0 ? 1 : 0);
                    if (val > bv) {
                        bt = i;
                        bh = h;
                        bv = val;
                    }
                }
            }
            if (bt == -1 || (int)attacks.size() >= P.atkPerTurn) break;
            usedTri[bt] = true;
            hit[bh] = true;
            for (int c : tris[bt].c) freeU[c]--;
            attacks.push_back({bt, bh});
        }
    }

    // S1b ADD_PATH(Gold 上位型): 自分のユニットが addMinUnits 以上で、相手より addLead 以上多い時、
    //    自分の三角形(3つの角に動かないユニット)の角 a から、linkable の家 b へ道をつける。
    //    a と b の両方の隣の家 w ごとに新しい三角形 (a, b, w) ができるので、w と b に自分のユニットがいる
    //    (取りやすい)ものを優先する(Gold の相手は 34 / 249 試合で使い、28 試合で v4 に勝った。リードしている時が多い)
    void s1bAddPaths() {
        if (!P.addPath || linkable.empty()) return;
        if (myUnits < P.addMinUnits || myUnits - opUnits < P.addLead || addUsed >= P.addMax) return;
        int mine = 0;
        for (auto &t : tris) mine += t.owner == 0;
        if (mine * 100 < P.addOwnedPct * (int)tris.size()) return;
        auto isAdj = [&](int a, int b) {
            for (int v : adj[a])
                if (v == b) return true;
            return false;
        };
        vector<bool> touched(n, false);  // 同じターンに同じ家どうしの道を2本つけない
        while ((int)addPaths.size() < P.addPerTurn) {
            int bt = -1, ba = -1, bb = -1, bv = 0;
            for (int i = 0; i < (int)tris.size(); i++) {
                const Tri &t = tris[i];
                if (t.owner != 0 || usedTri[i]) continue;
                if (freeU[t.c[0]] < 1 || freeU[t.c[1]] < 1 || freeU[t.c[2]] < 1) continue;
                for (int a : t.c) {
                    if (touched[a]) continue;
                    for (auto &l : linkable) {
                        if (l.first != a && l.second != a) continue;
                        int b = l.first == a ? l.second : l.first;
                        if (touched[b] || isAdj(a, b)) continue;
                        int val = 0;
                        for (int w : adj[a]) {
                            if (!isAdj(b, w)) continue;
                            // 新しい三角形 (a, b, w): 自分のユニットがいる角が多いほど取りやすい
                            int occ = 1 + (mu[b] > 0) + (mu[w] > 0);
                            int opc = (ou[b] > 0) + (ou[w] > 0);
                            val += 2 + 2 * occ - 2 * opc;
                        }
                        if (val > bv) {
                            bt = i;
                            ba = a;
                            bb = b;
                            bv = val;
                        }
                    }
                }
            }
            if (bt == -1) break;
            usedTri[bt] = true;
            touched[ba] = touched[bb] = true;
            for (int c : tris[bt].c) freeU[c]--;
            addPaths.push_back({bt, {ba, bb}});
        }
    }

    // S2 SPAWN: 持っている三角形のうち、自分のユニットがいる角が spawnMinCorners 以上のものは全部。
    //    全三角形の closeOut % 以上を持ったら、80% 支配を狙って SPAWN をやめる
    void s2Spawns() {
        int mine = 0;
        for (auto &t : tris) mine += t.owner == 0;
        if (!tris.empty() && mine * 100 >= P.closeOut * (int)tris.size()) return;
        vector<int> cand;  // 使える三角形(自分のユニットがいる角が spawnMinCorners 以上)
        for (int i = 0; i < (int)tris.size(); i++) {
            if (tris[i].owner != 0 || usedTri[i]) continue;
            int occ = 0;
            for (int c : tris[i].c) occ += mu[c] > 0;
            if (occ < P.spawnMinCorners) continue;
            cand.push_back(i);
        }
        int k = cand.size();
        if (P.spawnRule == 1 && k > 3) {
            // banker(Shymohn 型): 4〜7個なら相手に近い半分、8個以上なら「2つ以上の角が相手のもの」だけ。
            // ただし相手のユニットの方が多い間は 8個以上でも半分(前の版の mimic_banker と同じ規則)
            vector<pair<int, int>> byDist;
            for (int i : cand) {
                int d = INF;
                for (int c : tris[i].c) d = min(d, opd[c]);
                byDist.push_back({d, i});
            }
            sort(byDist.begin(), byDist.end());
            vector<int> r;
            if (k < 8 || myUnits < opUnits) {
                for (int j = 0; j < (k + 1) / 2; j++) r.push_back(byDist[j].second);
            } else {
                for (int i : cand) {
                    int opCorners = 0;
                    for (int c : tris[i].c) opCorners += owner(c) == 1;
                    if (opCorners >= 2) r.push_back(i);
                }
            }
            cand = r;
        }
        if (P.spawnLateTurn > 0 && turn >= P.spawnLateTurn && P.spawnLatePct < 100 && !cand.empty()) {
            // 相手に近い(取られやすい)三角形から、spawnLatePct % を切り上げた数だけ使う。残りは持っておく
            vector<pair<int, int>> byDist;
            for (int i : cand) {
                int d = INF;
                for (int c : tris[i].c) d = min(d, opd[c]);
                byDist.push_back({d, i});
            }
            sort(byDist.begin(), byDist.end());
            int keep = ((int)cand.size() * P.spawnLatePct + 99) / 100;
            cand.clear();
            for (int j = 0; j < keep; j++) cand.push_back(byDist[j].second);
        }
        for (int i : cand) {
            spawns.push_back(i);
            usedTri[i] = true;
        }
    }

    // S3 守る家: v3 と同じ。相手が近い(2つ以上の角が相手から2歩以内)自分の三角形の角に、相手より多く置く
    void s3Guards() {
        int T = tris.size();
        vector<bool> recycleCorner(n, false);
        for (int i : recycleCandidates())
            for (int c : tris[i].c) recycleCorner[c] = true;
        vector<int> uncovered;
        for (int i = 0; i < T; i++)
            if (tris[i].owner == 0 && !usedTri[i] && !safe(i)) uncovered.push_back(i);
        vector<bool> covered(T, false);
        while (true) {
            vector<bool> isLeft(T, false);
            bool any = false;
            for (int i : uncovered)
                if (!covered[i]) {
                    isLeft[i] = true;
                    any = true;
                }
            if (!any) break;
            vector<bool> cand(n, false);
            for (int i = 0; i < T; i++)
                if (isLeft[i])
                    for (int c : tris[i].c) cand[c] = true;
            int best = -1;
            tuple<int, int, int, int> bestKey;
            for (int g = 0; g < n; g++) {
                if (!cand[g] || trap[g]) continue;
                int need = needGuard(g);
                int avail = freeU[g];
                for (int v : adj[g]) avail += freeU[v];
                if (avail < need) continue;
                int cover = 0;
                for (int i : trisOf[g])
                    if (isLeft[i]) cover++;
                auto key = make_tuple(recycleCorner[g] ? 0 : 1, cover * 1000 / need, min(freeU[g], need), -g);
                if (best == -1 || key > bestKey) {
                    best = g;
                    bestKey = key;
                }
            }
            if (best == -1) break;
            int need = needGuard(best);
            int k = min(freeU[best], need);
            send(best, best, k);
            need -= k;
            for (int v : adj[best]) {
                if (need == 0) break;
                k = min(freeU[v], need);
                if (k > 0) {
                    send(v, best, k);
                    need -= k;
                }
            }
            for (int i : trisOf[best]) covered[i] = true;
        }
    }

    // S4 使った三角形(このターン使うものも)の角を空ける
    void s4Recycle() {
        for (int i : recycleCandidates()) {
            const Tri &t = tris[i];
            bool guarded = false;
            for (int c : t.c)
                if (have[c] > 0) guarded = true;
            if (guarded) continue;
            vector<int> added;
            for (int c : t.c)
                if (!forbidden[c]) {
                    forbidden[c] = true;
                    added.push_back(c);
                }
            if (!canLeaveAll())
                for (int c : added) forbidden[c] = false;
        }
        computePathDist();
    }
    bool blocked(int h) const { return forbidden[h] || trap[h]; }
    bool canLeaveAll() const {
        for (int h = 0; h < n; h++)
            if (forbidden[h] && freeU[h] > 0) {
                bool ok = false;
                for (int v : adj[h])
                    if (!blocked(v)) ok = true;
                if (!ok) return false;
            }
        return true;
    }
    void computePathDist() {
        pd.assign(n, vector<int>(n, INF));
        for (int c = 0; c < n; c++) {
            auto &d = pd[c];
            d[c] = 0;
            deque<int> q{c};
            while (!q.empty()) {
                int u = q.front();
                q.pop_front();
                if (u != c && blocked(u)) continue;
                for (int v : adj[u])
                    if (d[v] == INF) {
                        d[v] = d[u] + 1;
                        q.push_back(v);
                    }
            }
        }
    }

    // S5 三角形を取りに行く: 角は「そこに立つ」か「隣の家すべてを押さえる」の安い方
    bool securedOcc(int c) const { return have[c] >= needCap(c); }
    bool securedSur(int c) const {
        if (adj[c].empty()) return false;
        for (int v : adj[c])
            if (have[v] < needSur(v)) return false;
        return true;
    }
    bool secured(int c) const { return securedOcc(c) || securedSur(c); }
    long long fillCost(int h, int need) const {
        if (blocked(h)) return INF;
        int deficit = need - have[h];
        if (deficit <= 0) return 0;
        int f = nearestFree(h);
        if (f == -1) return INF;
        return (long long)deficit * (pd[h][f] + 1);
    }
    long long surCost(int c, int s1, int s2) const {
        if (adj[c].empty()) return INF;
        long long cost = 0;
        for (int v : adj[c]) {
            if (v == s1 || v == s2) continue;
            cost += fillCost(v, needSur(v));
            if (cost >= INF) return INF;
        }
        return cost;
    }
    long long captureCost(int i, int &sur) const {
        const Tri &t = tris[i];
        long long occ[3];
        for (int k = 0; k < 3; k++) {
            int c = t.c[k];
            if (secured(c)) occ[k] = 0;
            else if (trap[c] || forbidden[c]) occ[k] = INF;
            else occ[k] = fillCost(c, needCap(c));
        }
        long long best = INF;
        sur = -1;
        if (occ[0] < INF && occ[1] < INF && occ[2] < INF) best = occ[0] + occ[1] + occ[2];
        for (int k = 0; k < 3; k++) {
            int a = t.c[(k + 1) % 3], b = t.c[(k + 2) % 3];
            if (occ[(k + 1) % 3] >= INF || occ[(k + 2) % 3] >= INF) continue;
            if (secured(t.c[k])) continue;
            long long s = surCost(t.c[k], a, b);
            if (s >= INF) continue;
            long long tot = occ[(k + 1) % 3] + occ[(k + 2) % 3] + s;
            if (tot < best) {
                best = tot;
                sur = k;
            }
        }
        return best;
    }
    void fill(int h, int need) {
        while (have[h] < need) {
            int f = nearestFree(h);
            if (f == -1) break;
            send(f, h, 1);
        }
    }
    void s5Capture() {
        int T = tris.size();
        vector<bool> isTarget(T, false);
        for (int i = 0; i < T; i++)
            if (tris[i].owner != 0 && tris[i].meCan == 1) isTarget[i] = true;
        vector<vector<int>> nearT(T);
        for (int i = 0; i < T; i++) {
            vector<bool> mark(T, false);
            for (int c : tris[i].c)
                for (int j : trisOf[c]) mark[j] = true;
            for (int j = 0; j < T; j++)
                if (mark[j] && isTarget[j]) nearT[i].push_back(j);
        }
        vector<bool> picked(T, false);
        while (true) {
            int freeTotal = 0;
            for (int h = 0; h < n; h++) freeTotal += freeU[h];
            if (freeTotal <= 0) break;
            int best = -1, bestSur = -1;
            long long bestGain = 0, bestCost = 0;
            for (int i = 0; i < T; i++) {
                if (!isTarget[i] || picked[i]) continue;
                int sur;
                long long cost = captureCost(i, sur);
                if (cost == 0 || cost >= INF) continue;
                long long gain = 0;
                const Tri &ti = tris[i];
                for (int j : nearT[i]) {
                    bool allAfter = true, allNow = true;
                    for (int c : tris[j].c) {
                        bool inI = c == ti.c[0] || c == ti.c[1] || c == ti.c[2];
                        bool s = secured(c);
                        if (!(s || inI)) allAfter = false;
                        if (!s) allNow = false;
                    }
                    if (allAfter && !allNow) gain += tris[j].owner == 1 ? 2 : 1;
                }
                if (best == -1 || gain * bestCost > bestGain * cost ||
                    (gain * bestCost == bestGain * cost && cost < bestCost)) {
                    best = i;
                    bestSur = sur;
                    bestGain = gain;
                    bestCost = cost;
                }
            }
            if (best == -1) break;
            picked[best] = true;
            const Tri &t = tris[best];
            for (int k = 0; k < 3; k++) {
                int c = t.c[k];
                if (k == bestSur || secured(c)) continue;
                fill(c, needCap(c));
            }
            if (bestSur != -1) {
                int c = t.c[bestSur];
                if (!secured(c))
                    for (int v : adj[c]) fill(v, needSur(v));
            }
        }
    }

    // S6 余ったユニットを1体ずつ、まだ自分のものでない一番近い家へ(1つの家に maxStack 体まで)
    void s6Leftover() {
        vector<int> claimed(n, 0);
        for (int h = 0; h < n; h++) {
            while (freeU[h] > 0) {
                int best = -1;
                for (int x = 0; x < n; x++) {
                    if (x == h || blocked(x) || owner(x) == 0 || pd[x][h] >= INF) continue;
                    if (have[x] + claimed[x] >= P.maxStack) continue;
                    if (best == -1 || make_tuple(pd[x][h], claimed[x], ou[x]) <
                                          make_tuple(pd[best][h], claimed[best], ou[best]))
                        best = x;
                }
                if (best == -1 && blocked(h))
                    for (int v : adj[h])
                        if (!blocked(v)) {
                            best = v;
                            break;
                        }
                if (best == -1) {
                    send(h, h, freeU[h]);
                    break;
                }
                claimed[best]++;
                send(h, best, 1);
            }
        }
    }

    // S7 局所探索
    struct Unit {
        int from, target, at;
    };
    vector<Unit> units;
    vector<int> spawnAt;
    vector<bool> attacked;
    vector<bool> attackable;
    vector<int> opPred;   // 予測した相手のユニット(空 = 予測なし)
    vector<int> opPred0;  // もう1つの予測(predDepth 2 で、相手が予測なしで動く場合。空 = なし)

    int nextStep(int h, int c) const {
        auto &d = pd[c];
        if (d[h] < INF)
            for (int v : adj[h])
                if (d[v] == d[h] - 1 && (v == c || !blocked(v))) return v;
        if (blocked(h))
            for (int v : adj[h])
                if (!blocked(v)) return v;
        return -1;
    }
    // SPAWN の角の最初の案: 自分のユニットがいる角のうち、取れる三角形に一番近い角(上位は 86% が自分のいる角)
    int spawnCornerFirst(int i) const {
        vector<bool> targetHouse(n, false);
        for (auto &t : tris)
            if (t.owner != 0 && t.meCan == 1)
                for (int c : t.c) targetHouse[c] = true;
        int best = -1;
        pair<int, int> bestKey;
        for (int k = 0; k < 3; k++) {
            int c = tris[i].c[k];
            if (trap[c]) continue;
            int d = INF;
            for (int x = 0; x < n; x++)
                if (targetHouse[x] && dist[c][x] < d) d = dist[c][x];
            pair<int, int> key = {mu[c] > 0 ? 0 : 1, d};
            if (best == -1 || key < bestKey) {
                best = k;
                bestKey = key;
            }
        }
        return best == -1 ? 0 : best;
    }
    void buildUnits() {
        vector<int> spent(n, 0);
        attacked.assign(n, false);
        for (auto &[i, h] : attacks) {
            for (int c : tris[i].c) spent[c]++;
            attacked[h] = true;
        }
        for (auto &ap : addPaths)
            for (int c : tris[ap.first].c) spent[c]++;
        vector<int> left(n);
        for (int h = 0; h < n; h++) left[h] = mu[h] - spent[h];
        units.clear();
        for (auto &m : moves) {
            if (left[m.first] <= 0) continue;
            int v = nextStep(m.first, m.second);
            if (v == -1) v = m.first;
            left[m.first]--;
            units.push_back({m.first, m.second, v});
        }
        for (int h = 0; h < n; h++)
            for (int k = 0; k < left[h]; k++) units.push_back({h, h, h});
        spawnAt.clear();
        for (int i : spawns) spawnAt.push_back(spawnCornerFirst(i));
        attackable.assign(n, false);
        for (auto &t : tris) {
            if (t.owner != 1) continue;
            if (ou[t.c[0]] < 1 || ou[t.c[1]] < 1 || ou[t.c[2]] < 1) continue;
            for (int c : t.c)
                for (int v : adj[c]) attackable[v] = true;
        }
    }

    long long evaluate() const {
        vector<int> my(n, 0), op(n, 0);
        vector<char> moved(n, 0);  // そのターンに動かした・SPAWN した先
        long long base = 0;
        for (auto &u : units) {
            my[u.at]++;
            if (u.at != u.from) moved[u.at] = 1;
            else base -= P.wStay;
            base -= (long long)P.wDist * dist[u.at][u.target];
        }
        for (size_t k = 0; k < spawns.size(); k++) {
            int c = tris[spawns[k]].c[spawnAt[k]];
            my[c]++;
            moved[c] = 1;
        }
        for (int h = 0; h < n; h++) op[h] = attacked[h] ? 0 : ou[h];
        long long s = evalWith(my, op, moved, true);
        if (opPred.empty()) return base + s;
        long long w0 = opPred0.empty() ? 0 : P.wPred0;
        long long r = base * (10 + P.wPred + w0) + s * 10 + (long long)P.wPred * evalWith(my, opPred, moved, false);
        if (w0 > 0) r += w0 * evalWith(my, opPred0, moved, false);
        return r;
    }

    long long evalWith(const vector<int> &my, const vector<int> &op, const vector<char> &moved, bool withRisk) const {
        vector<char> advMe(n), advOp(n);
        for (int h = 0; h < n; h++) {
            advMe[h] = my[h] > op[h];
            advOp[h] = op[h] > my[h];
        }
        int lost = 0, killed = 0;
        vector<int> my2 = my, op2 = op;
        for (int h = 0; h < n; h++) {
            if (adj[h].empty()) continue;
            bool allOp = true, allMe = true;
            for (int v : adj[h]) {
                if (!advOp[v]) allOp = false;
                if (!advMe[v]) allMe = false;
            }
            if (my[h] > 0 && allOp) {
                lost += my[h];
                my2[h] = 0;
            }
            if (op[h] > 0 && allMe) {
                killed += op[h];
                op2[h] = 0;
            }
        }
        vector<int> own(n, -1);
        int houses = 0;
        for (int h = 0; h < n; h++) {
            int o = -1;
            if (!adj[h].empty()) {
                bool allMe = true, allOp = true;
                for (int v : adj[h]) {
                    if (!(my2[v] > op2[v])) allMe = false;
                    if (!(op2[v] > my2[v])) allOp = false;
                }
                if (allMe) o = 0;
                else if (allOp) o = 1;
            }
            if (o == -1) {
                if (my2[h] > op2[h]) o = 0;
                else if (op2[h] > my2[h]) o = 1;
            }
            own[h] = o;
            if (o == 0) houses++;
        }
        int held = 0, ready = 0, theirs = 0, nearTri = 0;
        for (int i = 0; i < (int)tris.size(); i++) {
            const Tri &t = tris[i];
            int owner = usedTri[i] ? -1 : t.owner;
            bool meCan = usedTri[i] ? false : t.meCan == 1;
            bool emptyMe = my2[t.c[0]] == 0 && my2[t.c[1]] == 0 && my2[t.c[2]] == 0;
            bool emptyOp = op2[t.c[0]] == 0 && op2[t.c[1]] == 0 && op2[t.c[2]] == 0;
            bool canMe = owner != -1 ? owner != 0 : (meCan || emptyMe);
            bool canOp = owner != -1 ? owner != 1 : (t.opCan == 1 || emptyOp);
            bool allMe = own[t.c[0]] == 0 && own[t.c[1]] == 0 && own[t.c[2]] == 0;
            bool allOp = own[t.c[0]] == 1 && own[t.c[1]] == 1 && own[t.c[2]] == 1;
            int o = owner;
            if (canMe && allMe) o = 0;
            if (canOp && allOp) o = 1;
            if (o == 0) held++;
            else if (o == 1) theirs++;
            else if (!meCan && emptyMe) ready++;
            if (P.wNear > 0 && o != 0 && (canMe || emptyMe)) {
                bool near = true;
                int missing = 0;
                for (int c : t.c) {
                    if (own[c] == 0) continue;
                    if (++missing > 2) {
                        near = false;
                        break;
                    }
                    bool any = false;
                    for (int v : adj[c])
                        if (my2[v] > 0) {
                            any = true;
                            break;
                        }
                    if (!any) {
                        near = false;
                        break;
                    }
                }
                if (near) nearTri++;
            }
        }
        int risky = 0, unsafe = 0, exposed = 0;
        if (withRisk) {
            for (int h = 0; h < n; h++) {
                if (my2[h] == 0 || adj[h].empty()) continue;
                // v3 と同じ簡単な判定: 隣の家それぞれで、相手の数 + その隣の相手の一番多い集団 > 自分の数
                bool all = true;
                for (int v : adj[h]) {
                    int mx = 0;
                    for (int w : adj[v]) mx = max(mx, op2[w]);
                    if (!(op2[v] + mx > my2[v])) {
                        all = false;
                        break;
                    }
                }
                if (all) risky += my2[h];
                // R1(動かした先・SPAWN した先だけ): 隣に「相手の数 + その隣の相手の合計 <= 自分の数」の家が1つもない
                if (moved[h] && P.wUnsafe > 0) {
                    bool ok = false;
                    for (int v : adj[h]) {
                        int worst = op2[v];
                        for (int w : adj[v]) worst += op2[w];
                        if (worst <= my2[v]) {
                            ok = true;
                            break;
                        }
                    }
                    if (!ok) unsafe += my2[h];
                }
            }
            if (P.wAtkr > 0)
                for (int h = 0; h < n; h++)
                    if (attackable[h] && my2[h] > 2) exposed += my2[h] - 2;
        }
        return (long long)P.wTri * (held - theirs) + (long long)P.wReady * ready + (long long)P.wHouse * houses +
               (long long)P.wKill * killed - (long long)P.wLoss * lost - (long long)P.wRisk * risky -
               (long long)P.wUnsafe * unsafe - (long long)P.wAtkr * exposed + (long long)P.wNear * nearTri;
    }

    void planUntil(chrono::steady_clock::time_point deadline) {
        s1Attacks();
        s1bAddPaths();
        s2Spawns();
        s3Guards();
        s4Recycle();
        s5Capture();
        s6Leftover();
        buildUnits();
        s7Refine(deadline);
    }

    void s7Refine(chrono::steady_clock::time_point deadline) {
        long long cur = sweep(deadline);
        if (units.empty()) return;
        mt19937 rng(12345 + turn);
        int iter = 0;
        while (true) {
            if ((iter++ & 15) == 0 && chrono::steady_clock::now() >= deadline) break;
            int k = 2 + (int)(rng() % 2);
            vector<pair<int, int>> undo;
            for (int j = 0; j < k; j++) {
                int ui = rng() % units.size();
                Unit &u = units[ui];
                int opt = rng() % (adj[u.from].size() + 1);
                undo.push_back({ui, u.at});
                u.at = opt == 0 ? u.from : adj[u.from][opt - 1];
            }
            long long s = evaluate();
            if (s > cur) {
                cur = sweep(deadline);
            } else {
                for (int j = (int)undo.size() - 1; j >= 0; j--) units[undo[j].first].at = undo[j].second;
            }
        }
    }
    long long sweep(chrono::steady_clock::time_point deadline) {
        long long cur = evaluate();
        bool improved = true;
        while (improved && chrono::steady_clock::now() < deadline) {
            improved = false;
            for (size_t k = 0; k < units.size(); k++) {
                Unit &u = units[k];
                int keep = u.at, bestAt = keep;
                long long best = cur;
                vector<int> opts{u.from};
                for (int v : adj[u.from]) opts.push_back(v);
                for (int v : opts) {
                    if (v == keep) continue;
                    u.at = v;
                    long long s = evaluate();
                    if (s > best) {
                        best = s;
                        bestAt = v;
                    }
                }
                u.at = bestAt;
                if (bestAt != keep) {
                    cur = best;
                    improved = true;
                }
                if ((k & 7) == 7 && chrono::steady_clock::now() >= deadline) break;
            }
            for (size_t k = 0; k < spawns.size(); k++) {
                int keep = spawnAt[k], bestAt = keep;
                long long best = cur;
                for (int c = 0; c < 3; c++) {
                    if (c == keep) continue;
                    spawnAt[k] = c;
                    long long s = evaluate();
                    if (s > best) {
                        best = s;
                        bestAt = c;
                    }
                }
                spawnAt[k] = bestAt;
                if (bestAt != keep) {
                    cur = best;
                    improved = true;
                }
            }
        }
        return cur;
    }

    vector<pair<int, int>> endPositions() const {
        vector<pair<int, int>> r;
        for (auto &u : units) r.push_back({u.from, u.at});
        for (size_t k = 0; k < spawns.size(); k++) r.push_back({-1, tris[spawns[k]].c[spawnAt[k]]});
        return r;
    }
    vector<int> predictionOf(const vector<pair<int, int>> &enemyEnd) const {
        vector<int> r(n, 0);
        for (auto &[from, at] : enemyEnd)
            if (from < 0 || !attacked[from]) r[at]++;
        return r;
    }

    // S8 コマンド
    string commands() const {
        vector<pair<pair<int, int>, int>> agg;
        map<pair<int, int>, int> index;
        for (auto &u : units) {
            if (u.at == u.from) continue;
            pair<int, int> key = {u.from, u.at};
            auto it = index.find(key);
            if (it == index.end()) {
                index[key] = agg.size();
                agg.push_back({key, 1});
            } else {
                agg[it->second].second++;
            }
        }
        string out;
        auto add = [&](const string &s) {
            if (!out.empty()) out += ";";
            out += s;
        };
        for (auto &a : agg)
            add("MOVE " + to_string(a.first.first) + " " + to_string(a.first.second) + " " + to_string(a.second));
        for (auto &[i, h] : attacks) {
            const Tri &t = tris[i];
            add("ATTACK " + to_string(t.c[0]) + " " + to_string(t.c[1]) + " " + to_string(t.c[2]) + " " + to_string(h));
        }
        for (auto &ap : addPaths) {
            const Tri &t = tris[ap.first];
            int a = ap.second.first, o[2], m = 0;
            for (int c : t.c)
                if (c != a) o[m++] = c;
            add("ADD_PATH " + to_string(a) + " " + to_string(o[0]) + " " + to_string(o[1]) + " " + to_string(ap.second.second));
        }
        for (size_t k = 0; k < spawns.size(); k++) {
            const Tri &t = tris[spawns[k]];
            int a = spawnAt[k];
            add("SPAWN " + to_string(t.c[a]) + " " + to_string(t.c[(a + 1) % 3]) + " " + to_string(t.c[(a + 2) % 3]));
        }
        return out.empty() ? "WAIT" : out;
    }
};

// 1ターン分: S0 予測 → S1〜S7 → S8
// 1つの側の計画: depth >= 1 なら、まず相手の側を depth - 1 で計画して予測に使う(S0)。
// depth 0 は予測なし(相手は動かないとみなす)。depth 2 は「自分を予測して動く相手」を予測する
static Engine planSide(const Input &in, int turn, const Params &P, bool swap, int depth,
                       chrono::steady_clock::time_point start, int budgetMs) {
    vector<pair<int, int>> enemyEnd, enemyEnd0;
    bool predict = depth >= 1 && P.wPred > 0;
    bool predict0 = depth >= 2 && P.wPred0 > 0;
    int sub = budgetMs * P.predShare / 100;
    if (predict0) {  // 予測なしで動く相手(深さ 0)。時間は予測の分の半分
        Engine e = planSide(in, turn, P, !swap, 0, start, sub / 2);
        enemyEnd0 = e.endPositions();
    }
    if (predict) {
        Engine e = planSide(in, turn, P, !swap, depth - 1, start, sub);
        enemyEnd = e.endPositions();
    }
    Engine g(P);
    g.init(in, turn, swap);
    g.s1Attacks();
    g.s1bAddPaths();
    g.s2Spawns();
    g.s3Guards();
    g.s4Recycle();
    g.s5Capture();
    g.s6Leftover();
    g.buildUnits();
    if (predict) g.opPred = g.predictionOf(enemyEnd);
    if (predict0) g.opPred0 = g.predictionOf(enemyEnd0);
    g.s7Refine(start + chrono::milliseconds(budgetMs));
    return g;
}

// 1ターン分: S0 予測 → S1〜S7 → S8
static string decide(const Input &in, int turn, const Params &P) {
    auto start = chrono::steady_clock::now();
    int budget = turn == 1 ? 400 : P.searchMs;
    Engine g = planSide(in, turn, P, false, P.predDepth, start, budget);
    return g.commands();
}

}  // namespace top

// Silver 上位型の style(手順は top::decide)。params は Params の既定値からの変更
struct TopStyle {
    const char* name;
    const char* desc;
    vector<pair<string, int>> params;
};

static const vector<TopStyle> TOP_STYLES = {
    {"mimic_silver", "ArturBieniek・DomiKo 型: 使える三角形は全部 SPAWN、相手の動きを2段で予測、ターン15から ATTACK", {}},
    {"mimic_silver_noattack", "Arnaud.Net 型: mimic_silver と同じで ATTACK しない", {{"atkTurn", 0}}},
    {"mimic_silver_banker", "Shymohn 型: 持っている三角形が多いと SPAWN を控えて点を貯める。ATTACK しない",
     {{"atkTurn", 0}, {"spawnRule", 1}}},
    // Gold 上位型(v4 の Gold のランキング戦 249 試合をもとにした。sparring/README.md の「Gold 上位型」)
    {"mimic_gold", "Gold で v4 に勝つ相手の型: ターン8から ATTACK(相手4体以上の家)、リードしたら ADD_PATH、予測は1段(弱め)",
     {{"atkTurn", 8}, {"atkMin", 4}, {"atkMixed", 0}, {"addPath", 1}, {"addLead", 5}, {"addOwnedPct", 40}, {"addMax", 6},
      {"predDepth", 1}, {"wPred", 6}}},
    {"mimic_gold_saver", "mimic_gold で、ターン14から使える三角形の半分だけ SPAWN(SPAWN の総数を本物に合わせた版)",
     {{"atkTurn", 8}, {"atkMin", 4}, {"atkMixed", 0}, {"addPath", 1}, {"addLead", 5}, {"addOwnedPct", 40}, {"addMax", 6},
      {"predDepth", 1}, {"wPred", 6}, {"spawnLateTurn", 14}, {"spawnLatePct", 50}}},
    {"mimic_gold_strong", "mimic_gold の予測を Silver 上位型と同じ2段にした強い版(Gold の上の方の目安)",
     {{"atkTurn", 8}, {"atkMin", 4}, {"atkMixed", 0}, {"addPath", 1}, {"addLead", 5}, {"addOwnedPct", 40}, {"addMax", 6}}},
};

// --set NAME=VALUE で変えられる値の名前
static map<string, int*> topKnobs(top::Params& p) {
    return {{"spawnMinCorners", &p.spawnMinCorners}, {"atkTurn", &p.atkTurn}, {"atkMin", &p.atkMin}, {"atkPerTurn", &p.atkPerTurn}, {"atkMixed", &p.atkMixed}, {"spawnRule", &p.spawnRule},
            {"wTri", &p.wTri}, {"wReady", &p.wReady}, {"wHouse", &p.wHouse}, {"wKill", &p.wKill},
            {"wLoss", &p.wLoss}, {"wUnsafe", &p.wUnsafe}, {"wRisk", &p.wRisk}, {"wAtkr", &p.wAtkr},
            {"wNear", &p.wNear}, {"wDist", &p.wDist}, {"wStay", &p.wStay}, {"wPred", &p.wPred},
            {"searchMs", &p.searchMs}, {"predShare", &p.predShare}, {"predDepth", &p.predDepth}, {"wPred0", &p.wPred0}, {"maxStack", &p.maxStack},
            {"closeOut", &p.closeOut}, {"addPath", &p.addPath}, {"addMinUnits", &p.addMinUnits},
            {"addLead", &p.addLead}, {"addPerTurn", &p.addPerTurn}, {"addOwnedPct", &p.addOwnedPct},
            {"addMax", &p.addMax}, {"spawnLateTurn", &p.spawnLateTurn}, {"spawnLatePct", &p.spawnLatePct}};
}

int main(int argc, char** argv) {
    string name = "mimic_spawner";
    bool noAttack = false;          // --no-attack: ATTACK を出さない(リーグ1 = Bronze で使う)
    vector<string> sets;            // --set NAME=VALUE(Silver 上位型の調整用)
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "--style" && i + 1 < argc) name = argv[++i];
        else if (a == "--debug") g_debug = true;
        else if (a == "--no-attack") noAttack = true;
        else if (a == "--set" && i + 1 < argc) sets.push_back(argv[++i]);
        else if (a == "--list") {
            for (auto& s : STYLES) printf("%-22s %s\n", s.name, s.desc);
            for (auto& s : TOP_STYLES) printf("%-22s %s\n", s.name, s.desc);
            return 0;
        }
    }
    const Style* style = nullptr;
    for (auto& s : STYLES) if (name == s.name) style = &s;
    const TopStyle* topStyle = nullptr;
    for (auto& s : TOP_STYLES) if (name == s.name) topStyle = &s;
    if (!style && !topStyle) {
        fprintf(stderr, "unknown style: %s (--list で一覧)\n", name.c_str());
        return 2;
    }
    top::Params params;
    if (topStyle) {
        auto knobs = topKnobs(params);
        for (auto& kv : topStyle->params) *knobs.at(kv.first) = kv.second;
        for (auto& s : sets) {
            size_t eq = s.find('=');
            if (eq == string::npos || !knobs.count(s.substr(0, eq))) {
                fprintf(stderr, "unknown --set: %s\n", s.c_str());
                return 2;
            }
            *knobs[s.substr(0, eq)] = stoi(s.substr(eq + 1));
        }
        if (noAttack) params.atkTurn = 0;
    }
    ios::sync_with_stdio(false);
    int n;
    if (!(cin >> n)) return 0;
    for (int i = 0; i < n; i++) {
        int id, x, y;
        if (!(cin >> id >> x >> y)) return 0;
    }
    int addUsed = 0;  // Gold 上位型: この試合で出した ADD_PATH の数
    for (int turn = 1;; turn++) {
        State st;
        if (!readTurn(st, n, turn)) return 0;
        string out;
        try {
            if (topStyle) {
                top::Input in;
                in.n = n;
                in.mu = st.mu;
                in.ou = st.ou;
                in.adj = st.adj;
                in.linkable = st.linkable;
                in.addUsed = addUsed;
                for (auto& t : st.tris) in.tris.push_back({{t.c[0], t.c[1], t.c[2]}, t.owner, t.meCan ? 1 : 0, t.opCan ? 1 : 0});
                out = top::decide(in, turn, params);
            } else {
                out = decide(st, *style);
            }
        } catch (const exception& e) {  // 落ちるより動き続ける方を優先
            fprintf(stderr, "turn %d: strategy error: %s\n", turn, e.what());
            out = "WAIT";
        }
        if (g_debug) {
            int mu = 0, ou = 0, mt = 0, ot = 0;
            for (int h = 0; h < n; h++) { mu += st.mu[h]; ou += st.ou[h]; }
            for (auto& t : st.tris) { mt += t.owner == 0; ot += t.owner == 1; }
            fprintf(stderr, "turn %d units %d/%d tris %d/%d of %d\n", turn, mu, ou, mt, ot, (int)st.tris.size());
        }
        for (size_t k = out.find("ADD_PATH"); k != string::npos; k = out.find("ADD_PATH", k + 1)) addUsed++;
        cout << out << endl;
    }
}
