// 練習相手の bot(C++ 版)。シミュレーターでの対戦にはこちらを使う。
// 動きは Python 版(sparring.py / common.py / styles.py)と同じ考え方。Python 版は読む用。
//
// 使い方:
//   sparring.exe --style spawn_spam
//   sparring.exe --style random --seed 42
//   sparring.exe --list
//
// 標準入出力で審判(シミュレーター)とやりとりする。デバッグ表示は標準エラーへ。

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <iostream>
#include <map>
#include <queue>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

static const int INF = 1000000000;

// ---------------------------------------------------------------------------
// 盤面
// ---------------------------------------------------------------------------

// 三角形1つ分。owner: 0 = 自分、1 = 相手、-1 = なし
struct Tri {
    array<int, 3> c;
    int owner;
    bool meCan, opCan;
    bool has(int h) const { return c[0] == h || c[1] == h || c[2] == h; }
};

struct State {
    int n = 0, turn = 0, myScore = 0, opScore = 0;
    vector<int> mu, ou;            // 家ごとの自分 / 相手のユニット数
    vector<vector<int>> adj;       // 隣の家(番号順)
    vector<Tri> tris;
    vector<pair<int, int>> linkable;  // つけられる道(レベル3未満では空)
    vector<vector<int>> dist;      // 全点間の距離(BFS)
    vector<int> owners;            // 家の持ち主

    bool reachable(int a, int b) const { return dist[a][b] < INF; }

    void prepare() {
        for (auto& v : adj) sort(v.begin(), v.end());
        dist.assign(n, vector<int>(n, INF));
        for (int s = 0; s < n; s++) {
            auto& d = dist[s];
            d[s] = 0;
            queue<int> q;
            q.push(s);
            while (!q.empty()) {
                int u = q.front();
                q.pop();
                for (int v : adj[u])
                    if (d[v] == INF) { d[v] = d[u] + 1; q.push(v); }
            }
        }
        owners.resize(n);
        for (int h = 0; h < n; h++) owners[h] = ownerOf(h);
    }

    // 家の持ち主(ルールブック4章)
    int ownerOf(int h) const {
        const auto& nb = adj[h];
        if (!nb.empty() && all_of(nb.begin(), nb.end(), [&](int v) { return mu[v] > ou[v]; })) return 0;
        if (!nb.empty() && all_of(nb.begin(), nb.end(), [&](int v) { return ou[v] > mu[v]; })) return 1;
        if (mu[h] > ou[h]) return 0;
        if (ou[h] > mu[h]) return 1;
        return -1;
    }

    vector<int> myHouses() const {
        vector<int> r;
        for (int h = 0; h < n; h++) if (mu[h] > 0) r.push_back(h);
        return r;
    }
    vector<int> opHouses() const {
        vector<int> r;
        for (int h = 0; h < n; h++) if (ou[h] > 0) r.push_back(h);
        return r;
    }
    // 自分の三角形。入力で owner=0 なら、このターンに使える(ソースより)
    vector<Tri> myTris() const {
        vector<Tri> r;
        for (auto& t : tris) if (t.owner == 0) r.push_back(t);
        return r;
    }
    vector<Tri> opTris() const {
        vector<Tri> r;
        for (auto& t : tris) if (t.owner == 1) r.push_back(t);
        return r;
    }
    int totalMyUnits() const {
        int s = 0;
        for (int x : mu) s += x;
        return s;
    }
    // 家 h とその隣にいる相手ユニットの最大数
    int threat(int h) const {
        int m = ou[h];
        for (int v : adj[h]) m = max(m, ou[v]);
        return m;
    }
    // 三角形の角のどれかと隣り合う家(角も含む)。ATTACK の的になれる家
    set<int> triNeighbors(const Tri& t) const {
        set<int> r;
        for (int c : t.c) for (int v : adj[c]) r.insert(v);
        return r;
    }
    bool isAdj(int a, int b) const { return binary_search(adj[a].begin(), adj[a].end(), b); }
};

// 標準入力から読む。読めなければ false(終わり)
static bool readInit(int& n) {
    if (!(cin >> n)) return false;
    for (int i = 0; i < n; i++) {
        int id, x, y;
        if (!(cin >> id >> x >> y)) return false;
    }
    return true;
}

static bool readTurn(State& st, int n, int turn) {
    st = State();
    st.n = n;
    st.turn = turn;
    if (!(cin >> st.myScore >> st.opScore)) return false;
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
    st.prepare();
    return true;
}

// ---------------------------------------------------------------------------
// 注文帳: 審判に却下される形のコマンドは受け付けない
// ---------------------------------------------------------------------------

struct Orders {
    const State& st;
    vector<int> freeU;                      // まだ動かせるユニット数
    vector<pair<pair<int, int>, int>> moves;  // (from, to) -> 数(出した順)
    set<array<int, 3>> used;                // このターンに使った三角形
    vector<string> cmds;                    // MOVE 以外のコマンド
    string msg;

    explicit Orders(const State& s) : st(s), freeU(s.mu) {}

    // 家 h のユニットを k 体、このターン動かさない
    bool reserve(int h, int k = 1) {
        if (k <= 0) return true;
        if (freeU[h] < k) return false;
        freeU[h] -= k;
        return true;
    }

    // frm から to に向けて k 体。動かせた数を返す
    int move(int frm, int to, int k = 1) {
        if (frm == to || frm < 0 || to < 0 || frm >= st.n || to >= st.n) return 0;
        if (!st.reachable(frm, to)) return 0;
        k = min(k, freeU[frm]);
        if (k <= 0) return 0;
        freeU[frm] -= k;
        for (auto& m : moves)
            if (m.first == make_pair(frm, to)) { m.second += k; return k; }
        moves.push_back({{frm, to}, k});
        return k;
    }

    static array<int, 3> key(const Tri& t) {
        array<int, 3> k = t.c;
        sort(k.begin(), k.end());
        return k;
    }
    bool canUse(const Tri& t) const { return t.owner == 0 && !used.count(key(t)); }

    static void others(const Tri& t, int corner, int& o1, int& o2) {
        vector<int> o;
        for (int c : t.c) if (c != corner) o.push_back(c);
        o1 = o[0];
        o2 = o[1];
    }

    bool spawn(const Tri& t, int corner = -1) {
        if (!canUse(t)) return false;
        if (!t.has(corner)) corner = t.c[0];
        int o1, o2;
        others(t, corner, o1, o2);
        used.insert(key(t));
        cmds.push_back("SPAWN " + to_string(corner) + " " + to_string(o1) + " " + to_string(o2));
        return true;
    }

    // ATTACK などのため、3つの角のユニットを1体ずつ残す
    bool reserveCorners(const Tri& t) {
        for (int c : t.c) if (freeU[c] < 1) return false;
        for (int c : t.c) freeU[c]--;
        return true;
    }

    bool attack(const Tri& t, int target) {
        if (!canUse(t) || !st.triNeighbors(t).count(target)) return false;
        if (!reserveCorners(t)) return false;
        used.insert(key(t));
        cmds.push_back("ATTACK " + to_string(t.c[0]) + " " + to_string(t.c[1]) + " " + to_string(t.c[2]) + " " +
                       to_string(target));
        return true;
    }

    bool addPath(const Tri& t, int frm, int to) {
        if (!canUse(t) || !t.has(frm)) return false;
        bool ok = false;
        for (auto& l : st.linkable)
            if ((l.first == frm && l.second == to) || (l.first == to && l.second == frm)) ok = true;
        if (!ok || !reserveCorners(t)) return false;
        int o1, o2;
        others(t, frm, o1, o2);
        used.insert(key(t));
        cmds.push_back("ADD_PATH " + to_string(frm) + " " + to_string(o1) + " " + to_string(o2) + " " + to_string(to));
        return true;
    }

    bool removePath(const Tri& t, int frm, int to) {
        if (!canUse(t) || !t.has(frm) || t.has(to) || !st.isAdj(frm, to)) return false;
        if (!reserveCorners(t)) return false;
        int o1, o2;
        others(t, frm, o1, o2);
        used.insert(key(t));
        cmds.push_back("REMOVE_PATH " + to_string(frm) + " " + to_string(o1) + " " + to_string(o2) + " " +
                       to_string(to));
        return true;
    }

    string output() const {
        string s;
        auto add = [&](const string& x) {
            if (!s.empty()) s += ";";
            s += x;
        };
        for (auto& m : moves)
            add("MOVE " + to_string(m.first.first) + " " + to_string(m.first.second) + " " + to_string(m.second));
        for (auto& c : cmds) add(c);
        if (!msg.empty()) add("MSG " + msg);
        return s.empty() ? "WAIT" : s;
    }
};

// ---------------------------------------------------------------------------
// 共通の動き
// ---------------------------------------------------------------------------

typedef map<int, int> Pool;  // 家 -> 使ってよいユニット数

static Pool freePool(const Orders& o) {
    Pool p;
    for (int h = 0; h < (int)o.freeU.size(); h++) if (o.freeU[h] > 0) p[h] = o.freeU[h];
    return p;
}

// frm から一番近い家(届かないものは除く)。なければ -1
static int nearest(const State& st, int frm, const vector<int>& cand) {
    int best = -1;
    for (int c : cand) {
        if (!st.reachable(frm, c)) continue;
        if (best < 0 || st.dist[frm][c] < st.dist[frm][best] || (st.dist[frm][c] == st.dist[frm][best] && c < best))
            best = c;
    }
    return best;
}

// 取れる三角形を、安い順に取りに行く(v1 を簡単にしたもの)。
// maxTargets < 0 なら無制限。leftover が true なら、余りは自分のものでない一番近い家へ
static Pool greedyCapture(const State& st, Orders& o, Pool pool, int maxTargets = -1, bool leftover = true) {
    vector<int> have(st.n);
    for (int h = 0; h < st.n; h++) have[h] = st.mu[h] - (pool.count(h) ? pool[h] : 0);
    auto need = [&](int c) { return max(1, st.ou[c] + 1); };
    auto triCost = [&](const Tri& t) {
        long long cost = 0;
        for (int c : t.c) {
            int deficit = need(c) - have[c];
            if (deficit <= 0) continue;
            int best = INF;
            for (auto& p : pool) best = min(best, st.dist[p.first][c]);
            if (best >= INF) return (long long)INF;
            cost += (long long)deficit * (best + 1);
        }
        return cost;
    };
    vector<Tri> targets;
    for (auto& t : st.tris) if (t.owner != 0 && t.meCan) targets.push_back(t);
    int taken = 0;
    while (!pool.empty() && !targets.empty() && (maxTargets < 0 || taken < maxTargets)) {
        int bi = 0;
        long long bc = triCost(targets[0]);
        for (int i = 1; i < (int)targets.size(); i++) {
            long long c = triCost(targets[i]);
            if (c < bc) { bc = c; bi = i; }
        }
        Tri t = targets[bi];
        targets.erase(targets.begin() + bi);
        if (bc >= INF) break;
        taken++;
        for (int c : t.c) {
            while (have[c] < need(c) && !pool.empty()) {
                int h = -1;
                for (auto& p : pool)
                    if (h < 0 || st.dist[p.first][c] < st.dist[h][c]) h = p.first;
                if (st.dist[h][c] >= INF) break;
                if (--pool[h] == 0) pool.erase(h);
                have[c]++;
                if (h != c) o.move(h, c, 1);
                else o.reserve(h, 1);
            }
        }
    }
    if (leftover) {
        for (auto& p : Pool(pool)) {
            int h = p.first, best = -1;
            for (int x = 0; x < st.n; x++) {
                if (x == h || st.owners[x] == 0 || !st.reachable(h, x)) continue;
                if (best < 0 || make_pair(st.dist[h][x], st.ou[x]) < make_pair(st.dist[h][best], st.ou[best])) best = x;
            }
            if (best >= 0) o.move(h, best, p.second);
        }
    }
    return pool;
}

// 三角形の角のうち、goals に一番近い角。goals が空なら最初の角
static int spawnCornerToward(const State& st, const Tri& t, const vector<int>& goals) {
    if (goals.empty()) return t.c[0];
    int best = t.c[0], bd = INF + 1;
    for (int c : t.c) {
        int d = INF;
        for (int g : goals) d = min(d, st.dist[c][g]);
        if (d < bd || (d == bd && c < best)) { bd = d; best = c; }
    }
    return best;
}

static vector<int> notMine(const State& st) {
    vector<int> r;
    for (int h = 0; h < st.n; h++) if (st.owners[h] != 0) r.push_back(h);
    return r;
}

// 持っている三角形を全部 SPAWN に使う
static void spawnAll(const State& st, Orders& o, const vector<int>& goals) {
    for (auto& t : st.myTris()) o.spawn(t, spawnCornerToward(st, t, goals));
}
static void spawnAll(const State& st, Orders& o) { spawnAll(st, o, notMine(st)); }

// ---------------------------------------------------------------------------
// 行動の偏り(1関数 = 1種類)
// ---------------------------------------------------------------------------

struct Ctx {
    mt19937 rng;
    bool attack = false;  // --attack: まね bot が ATTACK も使う
};

// 1. SPAWN しない: MOVE だけで三角形を取りに行く。
//    取った三角形は角を離れても自分のままなので、相手が近い角だけ守り、残りは次の三角形へ
static void styleNoSpawn(const State& st, Orders& o, Ctx&) {
    for (auto& t : st.myTris())
        for (int c : t.c)
            if (st.threat(c) > 0) o.reserve(c, min(o.freeU[c], st.threat(c) + 1));
    greedyCapture(st, o, freePool(o));
}

// 2. MOVE しない: 最初の位置のまま SPAWN だけ
static void styleNoMove(const State& st, Orders& o, Ctx&) { spawnAll(st, o); }

// 3. 何もしない
static void styleWait(const State&, Orders&, Ctx&) {}

// 4. SPAWN ばかり: 全部 SPAWN し、角を空けて取り直す回転を最優先
static void styleSpawnSpam(const State& st, Orders& o, Ctx&) {
    // (1) 持っている三角形は全部 SPAWN
    spawnAll(st, o);
    // (2) 使ったあとの三角形(自分のものでなく、まだ取り直せない)の角を空ける
    vector<Tri> blocked;
    set<int> blockedCorners, capt;
    for (auto& t : st.tris) {
        if (t.owner != 0 && !t.meCan) {
            blocked.push_back(t);
            for (int c : t.c) blockedCorners.insert(c);
        }
        if (t.owner != 0 && t.meCan)
            for (int c : t.c) capt.insert(c);
    }
    for (auto& t : blocked) {
        for (int c : t.c) {
            if (o.freeU[c] <= 0) continue;
            vector<int> outs;
            for (int v : st.adj[c]) if (!blockedCorners.count(v)) outs.push_back(v);
            if (outs.empty())
                for (int v : st.adj[c]) if (!t.has(v)) outs.push_back(v);
            if (outs.empty()) continue;
            // 取れる三角形の角を優先、次に相手の少ない家
            int dest = *min_element(outs.begin(), outs.end(), [&](int a, int b) {
                return make_tuple(!capt.count(a), st.ou[a], a) < make_tuple(!capt.count(b), st.ou[b], b);
            });
            o.move(c, dest, o.freeU[c]);
        }
    }
    // (3) 残りで取れる三角形を取りに行く
    greedyCapture(st, o, freePool(o));
}

// 5. 突撃: ひとかたまりで相手へ一直線
static void styleRush(const State& st, Orders& o, Ctx&) {
    auto mine = st.myHouses();
    if (mine.empty()) { spawnAll(st, o); return; }
    int rally = mine[0];
    for (int h : mine) if (st.mu[h] > st.mu[rally]) rally = h;
    int target = -1;
    auto ops = st.opHouses();
    if (!ops.empty()) {
        for (int g : ops) {
            if (!st.reachable(rally, g)) continue;
            if (target < 0 || st.ou[g] > st.ou[target] ||
                (st.ou[g] == st.ou[target] && st.dist[rally][g] < st.dist[rally][target]))
                target = g;
        }
    } else {
        vector<int> corners;
        for (auto& t : st.opTris()) for (int c : t.c) corners.push_back(c);
        target = nearest(st, rally, corners);
    }
    if (target < 0) {
        for (int h = 0; h < st.n; h++)
            if (st.reachable(rally, h) && (target < 0 || st.dist[rally][h] > st.dist[rally][target])) target = h;
    }
    int total = st.totalMyUnits();
    bool gathered = st.mu[rally] * 10 >= total * 8;  // 8割集まったら出発
    for (int h : mine) {
        if (h == rally) continue;
        o.move(h, gathered ? target : rally, o.freeU[h]);
    }
    if (gathered && rally != target) o.move(rally, target, o.freeU[rally]);
    for (auto& t : st.myTris()) o.spawn(t, spawnCornerToward(st, t, {rally}));
    o.msg = "rush " + to_string(target);
}

// 6. 囲み狙い: 相手ユニットのいる家の隣を全部押さえる
static void styleSurround(const State& st, Orders& o, Ctx&) {
    Pool pool = freePool(o);
    int total = 0;
    for (auto& p : pool) total += p.second;
    // 候補: 囲むのに要る数が手持ち以下の家。(手間 - 3*相手の数) の小さい順
    int target = -1;
    long long bestScore = 0;
    for (int h : st.opHouses()) {
        if (st.adj[h].empty()) continue;
        long long needTotal = 0, cost = 0;
        bool ok = true;
        for (int v : st.adj[h]) {
            int need = max(0, st.ou[v] + 1 - st.mu[v]);
            needTotal += need;
            if (need) {
                int best = INF;
                for (auto& p : pool) best = min(best, st.dist[p.first][v]);
                if (best >= INF) { ok = false; break; }
                cost += (long long)need * (best + 1);
            }
        }
        if (!ok || needTotal > total) continue;
        long long score = cost - 3LL * st.ou[h];
        if (target < 0 || score < bestScore) { target = h; bestScore = score; }
    }
    vector<int> goals;
    if (target >= 0) {
        // 隣の家にすでにいる分は、そこに残す
        for (int v : st.adj[target]) {
            int keep = min(pool.count(v) ? pool[v] : 0, st.ou[v] + 1);
            if (keep) {
                o.reserve(v, keep);
                if ((pool[v] -= keep) == 0) pool.erase(v);
            }
        }
        vector<int> have = st.mu;
        for (int v : st.adj[target]) {
            while (have[v] <= st.ou[v] && !pool.empty()) {
                int p = -1;
                for (auto& q : pool) if (p < 0 || st.dist[q.first][v] < st.dist[p][v]) p = q.first;
                if (st.dist[p][v] >= INF) break;
                if (--pool[p] == 0) pool.erase(p);
                have[v]++;
                if (p != v) o.move(p, v, 1);
                else o.reserve(p, 1);
            }
        }
        // 余りも目標の隣へ
        for (auto& q : Pool(pool)) {
            if (st.isAdj(target, q.first)) continue;
            vector<int> nb;
            for (int v : st.adj[target]) if (v != q.first) nb.push_back(v);
            int dest = nearest(st, q.first, nb);
            if (dest >= 0) o.move(q.first, dest, q.second);
        }
        o.msg = "surround " + to_string(target);
        goals = st.adj[target];
    } else {
        // 数が足りない間は三角形を取って SPAWN で増やす。余りは相手の方へ
        greedyCapture(st, o, pool, -1, false);
        auto ops = st.opHouses();
        for (auto& q : freePool(o)) {
            vector<int> c;
            for (int h : ops) if (h != q.first) c.push_back(h);
            int dest = nearest(st, q.first, c);
            if (dest >= 0) o.move(q.first, dest, q.second);
        }
        goals = ops;
    }
    if (goals.empty()) spawnAll(st, o);
    else spawnAll(st, o, goals);
}

// 7. 守り一辺倒: 取った三角形の角に張り付く。SPAWN しない
static void styleDefend(const State& st, Orders& o, Ctx&) {
    auto mine = st.myTris();
    if (mine.empty()) {
        greedyCapture(st, o, freePool(o), 1, false);
        return;
    }
    set<int> cs;
    for (auto& t : mine) for (int c : t.c) cs.insert(c);
    vector<int> corners(cs.begin(), cs.end());
    for (int c : corners) o.reserve(c, o.freeU[c]);
    vector<int> have = st.mu;
    for (int h : st.myHouses()) {
        int k = o.freeU[h];
        for (int i = 0; i < k; i++) {
            int best = -1;
            for (int c : corners) {
                if (!st.reachable(h, c)) continue;
                // 一番危ない角(相手の脅威 - 自分の数 が大きい)、同じなら近い角
                if (best < 0 || make_pair(st.threat(c) - have[c], -st.dist[h][c]) >
                                    make_pair(st.threat(best) - have[best], -st.dist[h][best]))
                    best = c;
            }
            if (best < 0) break;
            o.move(h, best, 1);
            have[best]++;
        }
    }
}

// 8. ばらまき: 1体ずつ多くの家に散らす
static void styleScatter(const State& st, Orders& o, Ctx&) {
    set<int> claimed;
    for (int h = 0; h < st.n; h++) if (st.mu[h] > 0) claimed.insert(h);
    auto mine = st.myHouses();
    stable_sort(mine.begin(), mine.end(), [&](int a, int b) { return st.mu[a] > st.mu[b]; });
    for (int h : mine) {
        int extra = o.freeU[h] - 1;  // 1体は残す
        for (int i = 0; i < extra; i++) {
            vector<int> empty;
            for (int x = 0; x < st.n; x++) if (!claimed.count(x)) empty.push_back(x);
            int dest = nearest(st, h, empty);
            if (dest < 0) break;
            o.move(h, dest, 1);
            claimed.insert(dest);
        }
    }
    // 1体だけの家のユニットで、三角形を1つ取りに行く(取れば SPAWN で増える)
    Pool singles;
    for (int h = 0; h < st.n; h++) if (o.freeU[h] == 1 && st.mu[h] == 1) singles[h] = 1;
    if (!singles.empty()) greedyCapture(st, o, singles, 1, false);
    vector<int> empty;
    for (int x = 0; x < st.n; x++) if (!claimed.count(x)) empty.push_back(x);
    if (empty.empty()) spawnAll(st, o);
    else spawnAll(st, o, empty);
}

// 9. ランダム: 合法な MOVE と SPAWN をランダムに
static void styleRandom(const State& st, Orders& o, Ctx& ctx) {
    uniform_real_distribution<double> U(0.0, 1.0);
    for (int h : st.myHouses()) {
        int k = o.freeU[h];
        for (int i = 0; i < k; i++) {
            double r = U(ctx.rng);
            if (r < 0.4 || st.adj[h].empty()) continue;  // その場に残る
            int dest;
            if (r < 0.8) {
                dest = st.adj[h][ctx.rng() % st.adj[h].size()];  // 隣へ1歩
            } else {
                vector<int> cand;
                for (int x = 0; x < st.n; x++) if (x != h && st.reachable(h, x)) cand.push_back(x);
                if (cand.empty()) continue;
                dest = cand[ctx.rng() % cand.size()];  // 遠くの家に向けて1歩
            }
            o.move(h, dest, 1);
        }
    }
    for (auto& t : st.myTris())
        if (U(ctx.rng) < 0.5) o.spawn(t, t.c[ctx.rng() % 3]);
}

// 10〜12 は角から1体ずつ計3体を使う。最初の3体で使うと全滅するので、6体以上の時だけ使う
static const int MIN_UNITS_FOR_SPECIAL = 6;

static void growIfSmall(const State& st, Orders& o) {
    if (st.totalMyUnits() < MIN_UNITS_FOR_SPECIAL) spawnAll(st, o);
}

// 使えなかった三角形は、次のターンに使えるよう角に1体ずつ残す
static void keepCorners(const State& st, Orders& o) {
    for (auto& t : st.myTris())
        if (o.canUse(t))
            for (int c : t.c) o.reserve(c, 1);
}

// 10. ATTACK ばかり(レベル2以上)
static void styleAttackSpam(const State& st, Orders& o, Ctx&) {
    growIfSmall(st, o);
    set<int> hit;
    if (st.totalMyUnits() >= MIN_UNITS_FOR_SPECIAL) {
        auto tris = st.myTris();
        sort(tris.begin(), tris.end(), [](const Tri& a, const Tri& b) { return a.c < b.c; });
        for (auto& t : tris) {
            if (st.totalMyUnits() - 3 * (int)hit.size() - 3 < 3) break;
            int target = -1;
            for (int h : st.triNeighbors(t)) {
                if (st.ou[h] <= 0 || hit.count(h)) continue;
                if (target < 0 || st.ou[h] > st.ou[target]) target = h;
            }
            if (target >= 0 && o.attack(t, target)) hit.insert(target);
        }
    }
    keepCorners(st, o);
    greedyCapture(st, o, freePool(o));
}

// 11. 道を消す(レベル3以上): 相手の三角形の辺になっている道を REMOVE_PATH
static void styleRemovePath(const State& st, Orders& o, Ctx&) {
    growIfSmall(st, o);
    if (st.totalMyUnits() >= MIN_UNITS_FOR_SPECIAL) {
        int bestScore = 0;
        Tri bt{};
        int ba = -1, bb = -1;
        for (auto& t : st.myTris()) {
            for (int a : t.c) {
                for (int b : st.adj[a]) {
                    if (t.has(b)) continue;
                    // 相手の三角形を壊せる道を最優先、次に相手が取れる三角形の道
                    int score = 0;
                    for (auto& x : st.tris) {
                        if (!x.has(a) || !x.has(b)) continue;
                        if (x.owner == 1) score += 2;
                        else if (x.owner == -1 && x.opCan) score += 1;
                    }
                    if (score > bestScore) { bestScore = score; bt = t; ba = a; bb = b; }
                }
            }
        }
        if (ba >= 0) o.removePath(bt, ba, bb);
    }
    keepCorners(st, o);
    greedyCapture(st, o, freePool(o), -1, false);
    // 余りは相手の三角形の方へ
    vector<int> opCorners;
    for (auto& t : st.opTris()) for (int c : t.c) opCorners.push_back(c);
    for (auto& q : freePool(o)) {
        vector<int> c;
        for (int h : opCorners) if (h != q.first) c.push_back(h);
        int dest = nearest(st, q.first, c);
        if (dest >= 0) o.move(q.first, dest, q.second);
    }
}

// 12. 道を足す(レベル3以上): ADD_PATH で新しい三角形を作る
static void styleAddPath(const State& st, Orders& o, Ctx&) {
    growIfSmall(st, o);
    if (st.totalMyUnits() >= MIN_UNITS_FOR_SPECIAL) {
        int bestScore = -1;
        Tri bt{};
        int ba = -1, bb = -1;
        for (auto& t : st.myTris()) {
            for (int a : t.c) {
                for (auto& l : st.linkable) {
                    if (l.first != a && l.second != a) continue;
                    int b = l.first == a ? l.second : l.first;
                    if (st.isAdj(a, b)) continue;
                    // 新しい道 a-b で三角形ができるか: a と b の両方につながる家がある
                    int commons = 0, commonsMine = 0;
                    for (int w : st.adj[a])
                        if (st.isAdj(b, w)) { commons++; if (st.mu[w] > 0) commonsMine++; }
                    if (!commons) continue;
                    int score = commons * 2 + (st.mu[b] > 0) + commonsMine;
                    if (score > bestScore) { bestScore = score; bt = t; ba = a; bb = b; }
                }
            }
        }
        if (ba >= 0) o.addPath(bt, ba, bb);
    }
    keepCorners(st, o);
    greedyCapture(st, o, freePool(o));
}

// ---------------------------------------------------------------------------
// 13・14. まね bot: Bronze 上位の動き(E-21 レポート 6章の「まね bot 用のルール」)
// ---------------------------------------------------------------------------
//  - SPAWN: mimic は持っている三角形をほぼ全部(ターン15まで全部、以降は半分)。
//           mimic_hold は持っている三角形が7個以下の間だけ全部、8個以上で使わない
//  - 使った三角形の角からは、すぐユニットを外へ出す(取り直しの回転)
//  - 三角形の取り方: 3つの角に立つか、2つの角に立って3つ目の角は「隣の家すべて」を押さえる
//  - 1回の MOVE は1体。余りは1体ずつ、まだ自分のものでない家へ散らす(1軒に2体まで)
//  - --attack を付けると、相手が3体以上いる隣の家を ATTACK する(リーグ2以上)

struct MimicPlan {
    const State& st;
    Orders& o;
    vector<int> have;        // ターンの終わりに家にいる予定の数(動かさない分 + 向かう分)
    vector<char> blocked;    // 入らない家(空けたい角)
    vector<vector<int>> pd;  // blocked を通らない距離 pd[目的地][出発]

    MimicPlan(const State& s, Orders& ord) : st(s), o(ord), have(s.n, 0), blocked(s.n, 0) {}

    void computeDist() {
        pd.assign(st.n, vector<int>(st.n, INF));
        for (int c = 0; c < st.n; c++) {
            auto& d = pd[c];
            d[c] = 0;
            queue<int> q;
            q.push(c);
            while (!q.empty()) {
                int u = q.front();
                q.pop();
                if (u != c && blocked[u]) continue;
                for (int v : st.adj[u])
                    if (d[v] == INF) { d[v] = d[u] + 1; q.push(v); }
            }
        }
    }
    // 目的地 c へ1歩。blocked な家は通らない(隣の家を直接指定する)
    int step(int h, int c) const {
        if (pd[c][h] >= INF) return -1;
        for (int v : st.adj[h])
            if (pd[c][v] == pd[c][h] - 1 && (v == c || !blocked[v])) return v;
        return -1;
    }
    int nearestFree(int c) const {
        int best = -1;
        for (int h = 0; h < st.n; h++)
            if (o.freeU[h] > 0 && pd[c][h] < INF && (best < 0 || pd[c][h] < pd[c][best])) best = h;
        return best;
    }
    // 1体を c へ(そのターンの終わりに c にいる予定として数える)
    bool sendOne(int c) {
        int h = nearestFree(c);
        if (h < 0) return false;
        if (h == c) {
            o.reserve(h, 1);
        } else {
            int v = step(h, c);
            if (v < 0) return false;
            o.move(h, v, 1);
        }
        have[c]++;
        return true;
    }
    int need(int h) const { return max(1, st.ou[h] + 1); }
    bool occ(int c) const { return have[c] >= need(c); }
    bool sur(int c) const {
        if (st.adj[c].empty()) return false;
        for (int v : st.adj[c]) if (have[v] < need(v)) return false;
        return true;
    }
    long long fillCost(int h) const {
        if (blocked[h]) return INF;
        int d = need(h) - have[h];
        if (d <= 0) return 0;
        int f = nearestFree(h);
        if (f < 0) return INF;
        return (long long)d * (pd[h][f] + 1);
    }
    // 三角形を取る手間と、隣を押さえて取る角(-1 ならすべての角に立つ)
    long long cost(const Tri& t, int& surK) const {
        long long oc[3];
        for (int k = 0; k < 3; k++) oc[k] = (occ(t.c[k]) || sur(t.c[k])) ? 0 : fillCost(t.c[k]);
        long long best = (oc[0] < INF && oc[1] < INF && oc[2] < INF) ? oc[0] + oc[1] + oc[2] : INF;
        surK = -1;
        for (int k = 0; k < 3; k++) {
            int a = (k + 1) % 3, b = (k + 2) % 3;
            if (oc[a] >= INF || oc[b] >= INF || oc[k] == 0) continue;
            long long s = 0;
            for (int v : st.adj[t.c[k]]) {
                if (v == t.c[a] || v == t.c[b]) continue;
                s += fillCost(v);
                if (s >= INF) break;
            }
            if (s >= INF) continue;
            if (oc[a] + oc[b] + s < best) { best = oc[a] + oc[b] + s; surK = k; }
        }
        return best;
    }
    void fill(int h) {
        while (have[h] < need(h))
            if (!sendOne(h)) break;
    }
};

static void styleMimicCommon(const State& st, Orders& o, Ctx& ctx, bool hold) {
    MimicPlan p(st, o);
    // (1) ATTACK(--attack の時): 相手が3体以上いる家を、隣の角を持つ三角形で
    if (ctx.attack) {
        set<int> hit;
        for (auto& t : st.myTris()) {
            int target = -1;
            for (int h : st.triNeighbors(t))
                if (st.ou[h] >= 3 && !hit.count(h) && (target < 0 || st.ou[h] > st.ou[target])) target = h;
            if (target >= 0 && o.attack(t, target)) hit.insert(target);
        }
    }
    // (2) SPAWN
    auto mine = st.myTris();
    int owned = mine.size();
    vector<int> goals = st.opHouses();
    if (goals.empty()) goals = notMine(st);
    int k = 0;
    for (auto& t : mine) {
        bool use;
        if (hold) use = owned <= 7;
        else use = st.turn <= 15 || (k++ % 2 == 0);
        if (use) o.spawn(t, spawnCornerToward(st, t, goals));
    }
    // (3) 使った三角形(今使ったものを含む)の角を空ける
    for (auto& t : st.tris) {
        bool used = (t.owner != 0 && !t.meCan) || o.used.count(Orders::key(t));
        if (!used) continue;
        int close = 0;
        for (int c : t.c) if (st.threat(c) > 0) close++;
        if (close >= 2) continue;  // 相手がすぐ隣にいる角が2つ以上なら空けない
        for (int c : t.c) p.blocked[c] = 1;
    }
    p.computeDist();
    for (int h = 0; h < st.n; h++) {
        if (!p.blocked[h] || o.freeU[h] <= 0) continue;
        vector<int> outs;
        for (int v : st.adj[h]) if (!p.blocked[v]) outs.push_back(v);
        for (int i = 0; o.freeU[h] > 0 && !outs.empty(); i++) {
            int v = outs[i % outs.size()];
            o.move(h, v, 1);
            p.have[v]++;
        }
    }
    // (4) 取れる三角形を、手間の小さい順に
    vector<Tri> targets;
    for (auto& t : st.tris)
        if (t.owner != 0 && t.meCan) targets.push_back(t);
    vector<char> done(targets.size(), 0);
    while (true) {
        int bi = -1, bk = -1;
        long long bc = INF;
        for (int i = 0; i < (int)targets.size(); i++) {
            if (done[i]) continue;
            int sk;
            long long c = p.cost(targets[i], sk);
            if (c < bc) { bc = c; bi = i; bk = sk; }
        }
        if (bi < 0 || bc >= INF) break;
        done[bi] = 1;
        const Tri& t = targets[bi];
        for (int kk = 0; kk < 3; kk++)
            if (kk != bk && !p.occ(t.c[kk]) && !p.sur(t.c[kk])) p.fill(t.c[kk]);
        if (bk >= 0 && !p.sur(t.c[bk]))
            for (int v : st.adj[t.c[bk]]) p.fill(v);
    }
    // (5) 余りは1体ずつ、まだ自分のものでない家へ(1軒に2体まで)
    for (int h = 0; h < st.n; h++) {
        while (o.freeU[h] > 0) {
            int best = -1;
            for (int x = 0; x < st.n; x++) {
                if (x == h || p.blocked[x] || st.owners[x] == 0 || p.pd[x][h] >= INF || p.have[x] >= 2) continue;
                if (best < 0 || make_pair(p.pd[x][h], p.have[x]) < make_pair(p.pd[best][h], p.have[best])) best = x;
            }
            if (best < 0) break;
            int v = p.step(h, best);
            if (v < 0) break;
            o.move(h, v, 1);
            p.have[best]++;
        }
    }
}

static void styleMimic(const State& st, Orders& o, Ctx& ctx) { styleMimicCommon(st, o, ctx, false); }
static void styleMimicHold(const State& st, Orders& o, Ctx& ctx) { styleMimicCommon(st, o, ctx, true); }

// ---------------------------------------------------------------------------
// 本体
// ---------------------------------------------------------------------------

typedef void (*StyleFn)(const State&, Orders&, Ctx&);
struct StyleDef {
    const char* name;
    StyleFn fn;
    const char* desc;
};
static const StyleDef STYLES[] = {
    {"no_spawn", styleNoSpawn, "SPAWN しない。MOVE だけで三角形を取る"},
    {"no_move", styleNoMove, "MOVE しない。最初の位置のまま SPAWN だけ"},
    {"wait", styleWait, "何もしない。毎ターン WAIT"},
    {"spawn_spam", styleSpawnSpam, "毎ターン全部 SPAWN し、角を空けて取り直す"},
    {"rush", styleRush, "ひとかたまりで相手へ突撃"},
    {"surround", styleSurround, "相手ユニットのいる家を囲んで倒す"},
    {"defend", styleDefend, "取った三角形の角に張り付く"},
    {"scatter", styleScatter, "1体ずつ多くの家に散らす"},
    {"random", styleRandom, "合法な MOVE と SPAWN をランダムに(--seed で再現)"},
    {"attack_spam", styleAttackSpam, "[レベル2以上] ATTACK ばかり"},
    {"remove_path", styleRemovePath, "[レベル3以上] 相手の三角形の道を REMOVE_PATH で消す"},
    {"add_path", styleAddPath, "[レベル3以上] ADD_PATH で自分の三角形を作る"},
    {"mimic", styleMimic, "まね bot(GlobeMaster17・Arnaud.Net 型): ほぼ全部 SPAWN、1体ずつ散らす"},
    {"mimic_hold", styleMimicHold, "まね bot(Shymohn 型): 三角形8個までは全部 SPAWN、以降は貯める"},
};

int main(int argc, char** argv) {
    string style = "wait";
    unsigned seed = 0;
    bool attack = false;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "--style" && i + 1 < argc) style = argv[++i];
        else if (a == "--seed" && i + 1 < argc) seed = (unsigned)stoul(argv[++i]);
        else if (a == "--attack") attack = true;
        else if (a == "--list") {
            for (auto& s : STYLES) printf("%-12s %s\n", s.name, s.desc);
            return 0;
        }
    }
    StyleFn fn = nullptr;
    for (auto& s : STYLES) if (style == s.name) fn = s.fn;
    if (!fn) {
        fprintf(stderr, "unknown style: %s (--list で一覧)\n", style.c_str());
        return 2;
    }
    Ctx ctx{mt19937(seed), attack};
    ios::sync_with_stdio(false);
    int n;
    if (!readInit(n)) return 0;
    for (int turn = 1;; turn++) {
        State st;
        if (!readTurn(st, n, turn)) return 0;
        Orders o(st);
        try {
            fn(st, o, ctx);
        } catch (const exception& e) {  // 落ちるより動き続ける方を優先
            fprintf(stderr, "turn %d: strategy error: %s\n", turn, e.what());
        }
        cout << o.output() << endl;
    }
}
