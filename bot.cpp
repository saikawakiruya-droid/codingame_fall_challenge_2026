// Fall Challenge 2026 bot v2 (submitted language: C++).
// bot.py is the same logic in Python, kept as the readable reference:
// every function and numbered step below matches the same one in bot.py,
// and tie-breaks follow the same order, so both are meant to print the same commands.
//
// Steps of a turn:
//   1. choose triangles to SPAWN from (A-5)
//   2. choose houses to guard (A-1, A-2)
//   3. empty the corners of used triangles so they can be captured again (A-4)
//   4. go capture triangles (A-2)
//   5. move the leftover units
//   6. turn the plan into MOVE commands
//   7. SPAWN commands
#include <bits/stdc++.h>
using namespace std;

static const int INF = 1000000000;
static const int MAX_TURN = 200;
static const int SAFE_DIST = 2;      // a corner with an enemy unit this close is "in danger"
static const int RECYCLE_COST = 4;   // points lost until a used triangle is captured again (A-4)
static const int RISKY_COST = 8;     // same, for a triangle in danger (it may be taken meanwhile)
static const int UNIT_GAIN_DIV = 3;  // one unit earns about (remaining turns) / 3 points (A-5)
static const int DEMAND_MUL = 2;     // "enough units" = 2 * (capturable triangles + enemy units) (A-5)

struct Tri {
    int c[3];
    int owner, meCan, opCan;
};

struct Game {
    int n, turn;
    int myScore, opScore;
    vector<int> mu, ou;
    vector<vector<int>> adj;
    vector<Tri> tris;
    vector<vector<int>> dist, trisOf, pd;
    vector<int> opd;
    vector<bool> trap;
    // plan in progress
    vector<int> freeU, have;
    vector<bool> forbidden;
    vector<pair<int, int>> moves;
    vector<int> spawns;

    bool read(int n_, int turn_) {
        n = n_;
        turn = turn_;
        if (!(cin >> myScore >> opScore)) return false;
        mu.assign(n, 0);
        ou.assign(n, 0);
        for (int i = 0; i < n; i++) {
            int h, a, b;
            cin >> h >> a >> b;
            mu[h] = a;
            ou[h] = b;
        }
        adj.assign(n, {});
        int pathCount;
        cin >> pathCount;
        for (int i = 0; i < pathCount; i++) {
            int a, b;
            cin >> a >> b;
            adj[a].push_back(b);
            adj[b].push_back(a);
        }
        for (auto &l : adj) sort(l.begin(), l.end());  // neighbors in id order, like the referee
        int triCount;
        cin >> triCount;
        tris.resize(triCount);
        for (auto &t : tris) cin >> t.c[0] >> t.c[1] >> t.c[2] >> t.owner >> t.meCan >> t.opCan;
        int linkable;
        cin >> linkable;
        for (int i = 0; i < linkable; i++) {
            int a, b;
            cin >> a >> b;
        }

        // all-pairs BFS distances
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

        // triangles having each house as a corner
        trisOf.assign(n, {});
        for (int i = 0; i < (int)tris.size(); i++)
            for (int c : tris[i].c) trisOf[c].push_back(i);

        // distance to the nearest enemy unit
        opd.assign(n, INF);
        for (int h = 0; h < n; h++)
            for (int x = 0; x < n; x++)
                if (ou[x] > 0 && dist[h][x] < opd[h]) opd[h] = dist[h][x];

        // trap: every neighbor has more enemy units; units there get killed, so never go there
        trap.assign(n, false);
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
        return true;
    }

    // ---- small helpers ----

    // house owner (same rule as the referee): 0 = me, 1 = opponent, -1 = nobody
    int owner(int h) {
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
    // most enemy units on h or a neighbor
    int threat(int h) {
        int t = ou[h];
        for (int v : adj[h]) t = max(t, ou[v]);
        return t;
    }
    // corners with an enemy unit within SAFE_DIST
    int danger(int i) {
        int k = 0;
        for (int c : tris[i].c)
            if (opd[c] <= SAFE_DIST) k++;
        return k;
    }
    // the enemy needs units on at least 2 corners to take a triangle (A-1)
    bool safe(int i) { return danger(i) < 2; }
    int needCap(int h) { return max({1, ou[h] + 1, threat(h)}); }
    int needGuard(int h) { return max(1, threat(h) + 1); }

    // used triangles (owner -1, meCan 0) to capture again, unless enemies are next to 2+ corners (A-4)
    vector<int> recycleCandidates() {
        vector<int> res;
        for (int i = 0; i < (int)tris.size(); i++) {
            const Tri &t = tris[i];
            if (t.owner == -1 && t.meCan == 0) {
                int close = 0;
                for (int c : t.c)
                    if (opd[c] <= 1) close++;
                if (close < 2) res.push_back(i);
            }
        }
        return res;
    }
    // house with free units nearest to c (lowest id on ties)
    int nearestFree(int c) {
        int best = -1;
        for (int h = 0; h < n; h++)
            if (freeU[h] > 0 && pd[c][h] < INF && (best == -1 || pd[c][h] < pd[c][best])) best = h;
        return best;
    }
    // plan k free units of h to be on c at the end of the turn
    void send(int h, int c, int k) {
        freeU[h] -= k;
        have[c] += k;
        for (int i = 0; i < k; i++)
            if (h != c) moves.push_back({h, c});
    }

    // ---- 1. choose triangles to SPAWN from (A-5) ----
    void step1ChooseSpawns() {
        int rem = MAX_TURN - turn;
        vector<bool> targetHouse(n, false);
        int capturable = 0;
        for (auto &t : tris)
            if (t.owner != 0 && t.meCan == 1) {
                capturable++;
                for (int c : t.c) targetHouse[c] = true;
            }
        int ouSum = 0, units = 0;
        for (int h = 0; h < n; h++) {
            ouSum += ou[h];
            units += mu[h];
        }
        int demand = DEMAND_MUL * (capturable + ouSum);

        vector<pair<int, int>> cands;  // (travel, triangle index)
        for (int i = 0; i < (int)tris.size(); i++) {
            if (tris[i].owner != 0) continue;
            int travel = INF;
            for (int c : tris[i].c)
                for (int x = 0; x < n; x++)
                    if (targetHouse[x] && dist[c][x] < travel) travel = dist[c][x];
            cands.push_back({travel, i});
        }
        sort(cands.begin(), cands.end());

        for (auto &[travel, i] : cands) {
            if (units + (int)spawns.size() >= demand) break;
            if (travel >= INF) continue;
            int gain = (rem - travel) / UNIT_GAIN_DIV;
            if (rem - travel < 0) gain = -((travel - rem + UNIT_GAIN_DIV - 1) / UNIT_GAIN_DIV);  // floor like Python
            int cost = safe(i) ? RECYCLE_COST : RISKY_COST;
            if (gain > cost) spawns.push_back(i);
        }
    }

    // ---- 2. choose houses to guard (A-1, A-2) ----
    void step2Guards() {
        int T = tris.size();
        vector<bool> spawned(T, false);
        for (int i : spawns) spawned[i] = true;
        vector<bool> recycleCorner(n, false);
        for (int i : recycleCandidates())
            for (int c : tris[i].c) recycleCorner[c] = true;

        vector<int> uncovered;
        for (int i = 0; i < T; i++)
            if (tris[i].owner == 0 && !spawned[i] && !safe(i)) uncovered.push_back(i);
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
                if (avail < need) continue;  // cannot gather enough units this turn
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
            placeGuard(best, needGuard(best));
            for (int i : trisOf[best]) covered[i] = true;
        }

        // triangles we could not staff: keep what we have on the corner with most units (not a trap)
        for (int i : uncovered) {
            if (covered[i]) continue;
            int cs[3] = {tris[i].c[0], tris[i].c[1], tris[i].c[2]};
            sort(cs, cs + 3);
            int g = -1;
            for (int c : cs)
                if (!trap[c] && (g == -1 || freeU[c] > freeU[g])) g = c;
            if (g == -1) continue;
            int k = min(freeU[g], needGuard(g));
            if (k > 0) {
                send(g, g, k);
                for (int j : trisOf[g]) covered[j] = true;
            }
        }
    }

    // gather `need` units on g: units already on g first, then neighbors in id order
    void placeGuard(int g, int need) {
        int k = min(freeU[g], need);
        send(g, g, k);
        need -= k;
        for (int v : adj[g]) {
            if (need == 0) break;
            k = min(freeU[v], need);
            if (k > 0) {
                send(v, g, k);
                need -= k;
            }
        }
    }

    // ---- 3. empty the corners of used triangles (A-4) ----
    void step3Recycle() {
        for (int i : recycleCandidates()) {
            const Tri &t = tris[i];
            bool guarded = false;
            for (int c : t.c)
                if (have[c] > 0) guarded = true;
            if (guarded) continue;  // a guarded corner cannot be emptied
            vector<int> added;
            for (int c : t.c)
                if (!forbidden[c]) {
                    forbidden[c] = true;
                    added.push_back(c);
                }
            if (!canLeaveAll())
                for (int c : added) forbidden[c] = false;  // some unit could not get out: give up this one
        }
        computePathDist();
    }

    // houses we must not enter this turn (emptied corners, traps)
    bool blocked(int h) { return forbidden[h] || trap[h]; }

    // can every unit on an emptied house step to a neighbor we may enter?
    bool canLeaveAll() {
        for (int h = 0; h < n; h++)
            if (forbidden[h] && mu[h] > 0) {
                bool ok = false;
                for (int v : adj[h])
                    if (!blocked(v)) ok = true;
                if (!ok) return false;
            }
        return true;
    }

    // pd[c][h]: steps from h to c without entering blocked houses (BFS from c; blocked houses are
    // reached but not expanded, because the starting house may itself be blocked)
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

    // ---- 4. go capture triangles (A-2) ----
    void step4Capture() {
        int T = tris.size();
        vector<bool> isTarget(T, false);
        for (int i = 0; i < T; i++) {
            const Tri &t = tris[i];
            bool forb = forbidden[t.c[0]] || forbidden[t.c[1]] || forbidden[t.c[2]];
            if (t.owner != 0 && t.meCan == 1 && !forb) isTarget[i] = true;
        }
        // triangles sharing a corner with i that are targets (including i, in index order)
        vector<vector<int>> nearT(T);
        for (int i = 0; i < T; i++) {
            vector<bool> mark(T, false);
            for (int c : tris[i].c)
                for (int j : trisOf[c]) mark[j] = true;
            for (int j = 0; j < T; j++)
                if (mark[j] && isTarget[j]) nearT[i].push_back(j);
        }

        auto secured = [&](int c) { return have[c] >= needCap(c); };
        vector<bool> picked(T, false);
        while (true) {
            int freeTotal = 0;
            for (int h = 0; h < n; h++) freeTotal += freeU[h];
            if (freeTotal <= 0) break;
            int best = -1;
            long long bestGain = 0, bestCost = 0;
            for (int i = 0; i < T; i++) {
                if (!isTarget[i] || picked[i]) continue;
                long long cost = captureCost(i);
                if (cost == 0 || cost >= INF) continue;  // already planned / unreachable
                long long gain = 0;
                const Tri &ti = tris[i];
                for (int j : nearT[i]) {
                    bool allAfter = true, allNow = true;
                    for (int c : tris[j].c) {
                        bool inI = c == ti.c[0] || c == ti.c[1] || c == ti.c[2];
                        if (!(secured(c) || inI)) allAfter = false;
                        if (!secured(c)) allNow = false;
                    }
                    if (allAfter && !allNow) gain += tris[j].owner == 1 ? 2 : 1;
                }
                // larger gain / cost; on ties smaller cost, then smaller index
                if (best == -1 || gain * bestCost > bestGain * cost ||
                    (gain * bestCost == bestGain * cost && cost < bestCost)) {
                    best = i;
                    bestGain = gain;
                    bestCost = cost;
                }
            }
            if (best == -1) break;
            picked[best] = true;
            for (int c : tris[best].c) {
                while (have[c] < needCap(c)) {
                    int h = nearestFree(c);
                    if (h == -1) break;
                    send(h, c, 1);
                }
            }
        }
    }

    // sum over corners of (missing units) * (distance from the nearest free unit + 1), as in v1
    long long captureCost(int i) {
        long long cost = 0;
        for (int c : tris[i].c) {
            if (trap[c]) return INF;  // never walk into a trap
            int deficit = needCap(c) - have[c];
            if (deficit <= 0) continue;
            int h = nearestFree(c);
            if (h == -1) return INF;
            cost += (long long)deficit * (pd[c][h] + 1);
        }
        return cost;
    }

    // ---- 5. move the leftover units ----
    void step5Leftover() {
        for (int h = 0; h < n; h++) {
            int k = freeU[h];
            if (k <= 0) continue;
            int best = -1;
            for (int x = 0; x < n; x++) {
                if (x == h || blocked(x) || owner(x) == 0 || pd[x][h] >= INF) continue;
                if (best == -1 || make_pair(pd[x][h], ou[x]) < make_pair(pd[best][h], ou[best])) best = x;
            }
            if (best == -1 && blocked(h)) {
                for (int v : adj[h])
                    if (!blocked(v)) {
                        best = v;
                        break;
                    }
            }
            if (best != -1) send(h, best, k);
        }
    }

    // ---- 6. turn the plan into MOVE commands ----
    // one step from h toward c, never entering blocked houses (we name the neighbor ourselves)
    int nextStep(int h, int c) {
        auto &d = pd[c];
        if (d[h] < INF)
            for (int v : adj[h])
                if (d[v] == d[h] - 1 && (v == c || !blocked(v))) return v;
        if (blocked(h))  // standing on a blocked house: step anywhere allowed
            for (int v : adj[h])
                if (!blocked(v)) return v;
        return -1;
    }

    vector<string> step6MoveCommands() {
        vector<string> cmds;
        vector<pair<pair<int, int>, int>> agg;  // first-seen order
        map<pair<int, int>, int> index;
        for (auto &m : moves) {
            int v = nextStep(m.first, m.second);
            if (v == -1) continue;
            pair<int, int> key = {m.first, v};
            auto it = index.find(key);
            if (it == index.end()) {
                index[key] = agg.size();
                agg.push_back({key, 1});
            } else {
                agg[it->second].second++;
            }
        }
        for (auto &a : agg)
            cmds.push_back("MOVE " + to_string(a.first.first) + " " + to_string(a.first.second) + " " +
                           to_string(a.second));
        return cmds;
    }

    // ---- 7. SPAWN commands ----
    // spawn on the corner nearest to a capturable triangle (skip emptied corners)
    vector<string> step7SpawnCommands() {
        vector<bool> targetHouse(n, false);
        for (auto &t : tris)
            if (t.owner != 0 && t.meCan == 1)
                for (int c : t.c) targetHouse[c] = true;
        vector<string> cmds;
        for (int i : spawns) {
            const Tri &t = tris[i];
            int cs[3] = {t.c[0], t.c[1], t.c[2]};
            sort(cs, cs + 3);
            int best = -1, bestD = INF;
            for (int c : cs) {
                if (forbidden[c]) continue;
                int d = INF;
                for (int x = 0; x < n; x++)
                    if (targetHouse[x] && dist[c][x] < d) d = dist[c][x];
                if (best == -1 || d < bestD) {
                    best = c;
                    bestD = d;
                }
            }
            if (best == -1) continue;
            vector<int> others;
            for (int c : t.c)
                if (c != best) others.push_back(c);
            cmds.push_back("SPAWN " + to_string(best) + " " + to_string(others[0]) + " " + to_string(others[1]));
        }
        return cmds;
    }
};

int main() {
    ios::sync_with_stdio(false);
    int n;
    cin >> n;
    for (int i = 0; i < n; i++) {
        int id, x, y;
        cin >> id >> x >> y;
    }
    int turn = 0;
    while (true) {
        turn++;
        Game g;
        if (!g.read(n, turn)) return 0;
        g.step1ChooseSpawns();
        g.step2Guards();
        g.step3Recycle();
        g.step4Capture();
        g.step5Leftover();
        vector<string> cmds = g.step6MoveCommands();
        for (auto &s : g.step7SpawnCommands()) cmds.push_back(s);
        string out;
        for (size_t i = 0; i < cmds.size(); i++) out += (i ? ";" : "") + cmds[i];
        cout << (out.empty() ? "WAIT" : out) << endl;
    }
}
