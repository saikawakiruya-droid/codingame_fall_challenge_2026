// まね bot(C++ 版)。Bronze 上位プレイヤーの動きをまねた練習相手。提出用ではない。
// 読む用の Python 版は mimic.py(同じ手順・同じ番号)。もとにした調査: reports/2026-11-03_E21_top_bots_study.md
//
// 使い方:
//   mimic.exe --style mimic_spawner       GlobeMaster17・Arnaud.Net 型: 持っている三角形をほぼ全部 SPAWN
//   mimic.exe --style mimic_banker        Shymohn・orangebird 型: 序盤は SPAWN、持っている三角形が 8個以上で点を貯める
//   mimic.exe --style mimic_full_corner   metwesse 型: 角にユニットがいる三角形だけ SPAWN、ユニットは固めて置く
//   mimic.exe --list
//
// 1ターンの手順(Python 版と同じ番号):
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
#include <cstdio>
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

int main(int argc, char** argv) {
    string name = "mimic_spawner";

    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "--style" && i + 1 < argc) name = argv[++i];
        else if (a == "--debug") g_debug = true;
        else if (a == "--list") {
            for (auto& s : STYLES) printf("%-18s %s\n", s.name, s.desc);
            return 0;
        }
    }
    const Style* style = nullptr;
    for (auto& s : STYLES) if (name == s.name) style = &s;
    if (!style) {
        fprintf(stderr, "unknown style: %s (--list で一覧)\n", name.c_str());
        return 2;
    }
    ios::sync_with_stdio(false);
    int n;
    if (!(cin >> n)) return 0;
    for (int i = 0; i < n; i++) {
        int id, x, y;
        if (!(cin >> id >> x >> y)) return 0;
    }
    for (int turn = 1;; turn++) {
        State st;
        if (!readTurn(st, n, turn)) return 0;
        string out;
        try {
            out = decide(st, *style);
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
        cout << out << endl;
    }
}
