// Fall Challenge 2026 bot (submitted version).
// bot.py is the same logic in Python, kept as the readable reference:
// every numbered step below matches the same step in bot.py.
#include <bits/stdc++.h>
using namespace std;

static const int INF = 1000000000;

struct Tri {
    int c[3];
    int owner, meCan, opCan;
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
        int myScore, opScore;
        if (!(cin >> myScore >> opScore)) return 0;
        vector<int> mu(n), ou(n);
        for (int i = 0; i < n; i++) {
            int h, a, b;
            cin >> h >> a >> b;
            mu[h] = a;
            ou[h] = b;
        }
        vector<vector<int>> adj(n);
        int pathCount;
        cin >> pathCount;
        for (int i = 0; i < pathCount; i++) {
            int a, b;
            cin >> a >> b;
            adj[a].push_back(b);
            adj[b].push_back(a);
        }
        int triCount;
        cin >> triCount;
        vector<Tri> tris(triCount);
        for (auto &t : tris) cin >> t.c[0] >> t.c[1] >> t.c[2] >> t.owner >> t.meCan >> t.opCan;
        int linkable;
        cin >> linkable;
        for (int i = 0; i < linkable; i++) {
            int a, b;
            cin >> a >> b;
        }

        // all-pairs BFS distances
        vector<vector<int>> dist(n, vector<int>(n, INF));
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

        // house owner: 0 = me, 1 = opponent, -1 = nobody (same rule as the referee)
        auto owner = [&](int h) {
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
        };
        // most enemy units on h or a neighbor
        auto threat = [&](int h) {
            int t = ou[h];
            for (int v : adj[h]) t = max(t, ou[v]);
            return t;
        };

        // 1. keep units on corners of owned triangles
        vector<int> keep(n, 0);
        for (auto &t : tris)
            if (t.owner == 0)
                for (int c : t.c) keep[c] = max(keep[c], min(mu[c], max(1, threat(c) + 1)));

        // pool[h]: free units on h (iterated in increasing h, like the Python dict)
        vector<int> pool(n, 0);
        int poolTotal = 0;
        for (int h = 0; h < n; h++)
            if (mu[h] - keep[h] > 0) {
                pool[h] = mu[h] - keep[h];
                poolTotal += pool[h];
            }
        vector<int> have = keep;  // units committed to stay or arrive at each house
        vector<pair<int, int>> moves;

        auto need = [&](int c) { return max({1, ou[c] + 1, threat(c)}); };

        // 2. capture triangles, cheapest first
        auto triCost = [&](const Tri &t) {
            long long cost = 0;
            for (int c : t.c) {
                int deficit = need(c) - have[c];
                if (deficit <= 0) continue;
                int best = INF;
                for (int h = 0; h < n; h++)
                    if (pool[h] > 0) best = min(best, dist[h][c]);
                if (best >= INF) return (long long)INF;
                cost += (long long)deficit * (best + 1);
            }
            return cost;
        };

        vector<Tri> targets;
        for (auto &t : tris)
            if (t.owner != 0 && t.meCan == 1) targets.push_back(t);
        while (poolTotal > 0 && !targets.empty()) {
            vector<long long> costs(targets.size());
            for (size_t i = 0; i < targets.size(); i++) costs[i] = triCost(targets[i]);
            vector<size_t> order(targets.size());
            iota(order.begin(), order.end(), 0);
            stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return costs[a] < costs[b]; });
            vector<Tri> sorted;
            for (size_t i : order) sorted.push_back(targets[i]);
            targets = sorted;
            Tri t = targets.front();
            targets.erase(targets.begin());
            if (triCost(t) >= INF) break;
            for (int c : t.c) {
                while (have[c] < need(c) && poolTotal > 0) {
                    int h = -1;
                    for (int x = 0; x < n; x++)
                        if (pool[x] > 0 && (h == -1 || dist[x][c] < dist[h][c])) h = x;
                    if (dist[h][c] >= INF) break;
                    pool[h]--;
                    poolTotal--;
                    have[c]++;
                    if (h != c) moves.push_back({h, c});
                }
            }
        }

        // 3. leftover units: go to the nearest house not owned by me
        for (int h = 0; h < n; h++) {
            if (pool[h] <= 0) continue;
            int best = -1;
            for (int x = 0; x < n; x++) {
                if (x == h || owner(x) == 0 || dist[h][x] >= INF) continue;
                if (best == -1 || make_pair(dist[h][x], ou[x]) < make_pair(dist[h][best], ou[best])) best = x;
            }
            if (best != -1)
                for (int k = 0; k < pool[h]; k++) moves.push_back({h, best});
        }

        // merge identical moves, keeping first-seen order
        vector<string> cmds;
        vector<pair<pair<int, int>, int>> agg;
        map<pair<int, int>, int> index;
        for (auto &m : moves) {
            auto it = index.find(m);
            if (it == index.end()) {
                index[m] = agg.size();
                agg.push_back({m, 1});
            } else {
                agg[it->second].second++;
            }
        }
        for (auto &a : agg)
            cmds.push_back("MOVE " + to_string(a.first.first) + " " + to_string(a.first.second) + " " + to_string(a.second));

        // 4. spawn early with owned triangles, on the corner nearest to unowned houses
        if (turn <= 40) {
            for (auto &t : tris) {
                if (t.owner != 0) continue;
                int c = -1, cBest = INF;
                for (int x : t.c) {
                    int d = INF;
                    for (int y = 0; y < n; y++)
                        if (owner(y) != 0) d = min(d, dist[x][y]);
                    if (c == -1 || d < cBest) {
                        c = x;
                        cBest = d;
                    }
                }
                vector<int> others;
                for (int x : t.c)
                    if (x != c) others.push_back(x);
                cmds.push_back("SPAWN " + to_string(c) + " " + to_string(others[0]) + " " + to_string(others[1]));
                break;
            }
        }

        string out;
        for (size_t i = 0; i < cmds.size(); i++) out += (i ? ";" : "") + cmds[i];
        cout << (out.empty() ? "WAIT" : out) << endl;
    }
}
