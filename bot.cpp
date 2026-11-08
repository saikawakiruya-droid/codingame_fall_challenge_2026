// Fall Challenge 2026 bot v10 (submitted language: C++). v10 = v8 + W_SUR priced by real surround rates (see (v10)) + v10t's busy-machine guard (time only, see (v10t)).
// bot.py is the same logic in Python, kept as the readable reference:
// every function and numbered step below matches the same one in bot.py.
//
// Steps of a turn:
//   0. predict the enemy's moves (steps 0-7 run from the enemy's side). v4 uses prediction depth 3:
//      an enemy that does not predict, one that predicts us, and one that predicts our prediction
//   1. choose ATTACKs (Silver: league level 2)
//   2. choose triangles to SPAWN from
//   3. choose houses to guard
//   4. empty the corners of used triangles so they can be captured again
//   5. go capture triangles (a corner is taken by standing on it, or by holding all its neighbors)
//   6. spread the leftover units one by one
//   7. local search on each unit's step of this turn (and each SPAWN corner): score the end of the
//      turn with the referee's rules, against enemy units that stay and against the predicted moves
//   8. commands
// (v7) v5 with board terms of v6 added to the score of step 7 (on the board where the enemy stays): units the
// enemy can really surround this turn (W_SUR, Hall's condition), triangles whose 3 corners the enemy can all
// outnumber (W_TRISK), and the free stack size next to an enemy triangle that can ATTACK (ATKR_FREE). The new
// weights are in tenths of a point: a threat costs about (how often it really happens) x (what it costs).
// Adopted (local sweeps, tests/sweep.py): W_SUR 10 (1 point) in place of v5's W_RISK (now 0), W_ATKR 3 -> 1
// (v8) v7 with the same play and safer time: v7 timed out in 2 of 293 Gold ranked games (turns 9 and 12).
// v7 looked at its clock only every 8 units / 16 tries of the search (and not in the SPAWN corners or steps 1-6),
// so a slow turn (busy machine) could run on past its deadline. v8 keeps that search as it was (cutting it at
// every evaluation made the bot weaker: the small predictions need their few units of search) and adds a hard
// limit HARD_MS (42ms from the first input line) checked after every evaluation; the clock starts when the turn's
// first input line arrives (v7: after the whole input), no prediction gets a deadline past the turn's, and the
// budget is SEARCH_MS 38 (was 40). TIME_LOG (FC_TIME_LOG) also prints over_us and hard_cuts.
// (v10t) v8 still timed out once in 109 ranked games, and v7 in 5 of 348 (not 2: the 3 games in seat 0 were missed).
// All 6 came in the burst of games just after a submit (v7's 5 within 12 minutes), on light boards that replay in
// 38ms, and the bot's own clock never passes 39ms on CodinGame: the delay is the machine's, outside the bot. v10t
// watches for it: a gap of STALL_US (7ms) or more between two evaluations means the process was stopped. Then the
// turn's hard limit, and for STALL_TURNS turns also the budget, are lowered by the gap minus STALL_US (at most
// STALL_CAP_US). Without such a gap nothing changes (v8's play and time). Marked (v10t); TIME_LOG also prints stall_us
// and stall_cut.
// (v10) v8 with W_SUR priced by how often Gold players really surround such a house. In v7/v8's Gold ranked games
// (tests/surround_study.py), 88% of the units we lost to surrounding were not in the predictions (the level-k enemy
// plans with our own logic and does not go for surrounds), but every one of them was flagged by W_SUR (Hall's
// condition), which costs only 1 point per unit (about a 2% chance of losing it, with the predictions' weights).
// Of the houses W_SUR flags, Gold players really surround 8% (2% when the enemy needs all it has and 3+ neighbors
// still have to be taken, up to 29% when it has units to spare and no neighbor is missing). SUR_MODE 1 counts each
// such unit as a loss with that chance (SUR_P, from those games): W_LOSS x (the weights of all the boards) x chance
// (v5) CodinGame compiles C++ without optimization flags: this pragma makes the bot about 2.2x faster there
// (measured with TIME_LOG in a test game: 800 -> 1,800 evaluations in a 30ms turn)
#pragma GCC optimize("O3")
#include <bits/stdc++.h>
using namespace std;

static const int INF = 1000000000;
static const int MAX_TURN = 200;
static int SAFE_DIST = 2;      // a corner with an enemy unit this close is "in danger"
static int RECYCLE_COST = 2;   // points lost until a used triangle is captured again
static int RISKY_COST = 8;     // same, for a triangle in danger (it may be taken meanwhile)
static int UNIT_GAIN_DIV = 3;  // one unit earns about (remaining turns) / 3 points
static int DEMAND_MUL = 3;     // "enough units" = 3 * (capturable triangles + enemy units)
static const bool USE_ATTACK = true; // Silver (level 2) allows ATTACK
static int ATTACK_MIN = 4;     // attack a house worth at least this much (v5: enemy units on it)
// (v7, C-10) more value of an ATTACK than the enemy units it kills (0 = off):
static int ATK_THREAT = 0;  // (tested 1 and 2: worse) + this when the enemy stack outnumbers our units on a corner (next to it) of a triangle we hold
static int ATK_DISARM = 0;  // (tested 1: no clear gain) + this x (our units above ATKR_FREE next to it) when the stack is on a corner of an enemy
                            // triangle that could ATTACK our stacks next turn (killing it stops that ATTACK)
static int MAX_STACK = 3;      // leftover units: at most this many going to the same house
// weights of the end-of-turn score (step 7). Not const: a local test can override them, e.g. "W_RISK=0"
static int W_TRI = 10;    // a triangle we hold (minus one the enemy takes)
static int W_READY = 4;   // a used triangle whose corners are all empty (capturable again)
static int W_HOUSE = 1;   // a house we own
static int W_KILL = 5;    // an enemy unit surrounded
static int W_LOSS = 8;    // one of our units surrounded
static int RISK_MODE = 0;  // 0: one enemy group per neighbor, 1: all enemy units around (tested, not better)
static int W_RISK = 0;    // one of our units the enemy could surround with its moves of this turn
                          // (v5: 2. v7: 0, replaced by W_SUR, the exact test of the same threat)
static int W_ATKR = 1;    // one unit above ATKR_FREE in a house an enemy triangle could ATTACK next turn
                          // (v5: 3. v7: 1; in Gold ranked battles 11-14% of such units were really attacked)
static int W_NEAR = 1;    // a triangle we could take next turn (each corner ours or next to our unit)
static int NEAR_MISSING = 2;  // W_NEAR counts triangles with at most this many corners not ours yet
static int CAP_THREAT = 1;  // 1: units sent to a corner also match the enemy units next to it
static int W_DIST = 1;    // one step between a unit and its planned target
static int SEARCH_MS = 38;  // (v8) 40 -> 38: more room under the 50ms limit (HARD_MS below is the hard limit)
static int TIME_SCALE = 100;  // local tests: percent of every time budget (12 = about the compute of CodinGame)
// (B-9) prediction depth: depth 0 assumes the enemy stays; depth d predicts the enemy as a player of
// every depth k < d (the enemy of depth k predicts us with depth k - 1, and so on), and scores the end
// of the turn against each prediction with weight WPk (x10, against 10 for "the enemy stays")
static int PRED_DEPTH = 2;
// (v5) the best prediction depth depends on how much we can compute: depth 3 is stronger with a lot of
// search (local tests), depth 2 with the compute of CodinGame (about 1/8 of a local test).
// DEPTH_AUTO = 1: turn 1 uses PRED_DEPTH, then the depth is 3 when the evaluations of turn 1 scaled to a
// normal turn reach DEPTH3_EVALS, else 2
static int DEPTH_AUTO = 1;
static int DEPTH3_EVALS = 10000;
static int WP0 = 30, WP1 = 30, WP2 = 30;
// (v8) time log without editing the file: `#define FC_TIME_LOG 1` before this (tests/cg_test.py --time-log),
// or the argument TIME_LOG=1 (tests/evaluate.py --time-log, tests/timing.py)
#ifndef FC_TIME_LOG
#define FC_TIME_LOG 0
#endif
static int TIME_LOG = FC_TIME_LOG;   // local tests: print the time of each turn to stderr
static int PRED_SHARE = 30; // percent of the time budget used to predict the enemy
static int W_UNSAFE = 0;    // (G-24) a unit on a house with no neighbor that stays ours whatever the enemy does
static int UNSAFE_SPAWN = 1; // G-24: the worst case counts the SPAWNs of enemy triangles too
static int ATKR_PRED = 1;    // (B-6) also count W_ATKR on the predicted boards: our stacks next to an enemy triangle
                             // whose 3 corners hold predicted enemy units (it can ATTACK them next turn)
// (v7) board terms of v6, scored on the board where the enemy stays. W_SUR and W_TRISK are in TENTHS of a point
static int W_SUR = 10;     // one of our units on a house the enemy can really surround this turn (surroundable)
static int SUR_SPAWN = 1;  // the enemy SPAWNs count in W_SUR / W_TRISK (one unit per enemy triangle, on one corner)
// (v10) SUR_MODE 0: v7's W_SUR (W_SUR tenths per unit). 1: a unit on a house the enemy can surround is lost with the
// chance SUR_P (per mille) x SUR_SCALE / 100, by the slack of Hall's condition without the enemy SPAWNs (the fewest
// enemy units to spare over all sets of neighbors; below 0: it needs SPAWNs) and the neighbors the enemy does not
// outnumber yet. W_SUR > 0 is still needed (W_SUR=0 turns both off)
static int SUR_MODE = 1;
static int SUR_SCALE = 100;
static const int SUR_P[4][4] = {
    // missing neighbors: 0, 1, 2, 3+         (Gold ranked games of v7 and v8: 50,011 houses, 4,114 surrounded)
    {10, 10, 10, 10},    // slack < 0 (needs SPAWNs): 0.8%
    {190, 70, 50, 20},   // slack 0
    {230, 120, 90, 40},  // slack 1-2
    {290, 190, 120, 70}, // slack 3+
};
static int W_TRISK = 0;    // a triangle we hold whose 3 corners the enemy can all outnumber this turn (opReach;
                          // tested 5 and 20, not better: 0)
static int ATKR_FREE = 2;  // W_ATKR counts the units above this many on a house an enemy triangle can ATTACK
static int CHECK_EVAL = 0;   // local tests: also compute the plain evaluate and report a different score
static int FAST_EVAL = 1;    // local tests: 0 uses only the plain evaluate (to compare the speed)

struct Tri {
    int c[3];
    int owner, meCan, opCan;
};

// one turn of input
struct Input {
    int n, myScore, opScore;
    vector<int> mu, ou;
    vector<vector<int>> adj;
    vector<Tri> tris;
    chrono::steady_clock::time_point arrived;  // (v8) when the turn's first input line was read

    bool read(int n_) {
        n = n_;
        if (!(cin >> myScore)) return false;
        arrived = chrono::steady_clock::now();  // (v8) the turn's clock starts here, before the rest is read
        if (!(cin >> opScore)) return false;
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
        return true;
    }
};

// (v8) the hard limit of the turn: the search keeps v7's own checks of its deadline (start + SEARCH_MS, looked at every
// 8 units / 16 tries, which leaves the search of v7 as it was), and on top of that stops at once, after any evaluation,
// when the turn reaches HARD_MS from its first input line (only the budget part is scaled by TIME_SCALE). A prediction not
// started yet by then is skipped. Normal turns never reach it; it bounds a slow turn (busy machine, big board)
static int HARD_MS = 42;
static chrono::steady_clock::time_point HARD_DEADLINE = chrono::steady_clock::time_point::max();
static long long HARD_CUTS = 0;  // TIME_LOG: how many times the hard limit stopped something this turn
static bool pastHard() {
    if (chrono::steady_clock::now() < HARD_DEADLINE) return false;
    HARD_CUTS++;
    return true;
}

// (v10t) busy-machine guard. An evaluation takes about 10us on CodinGame, so a long gap between two of them means the
// process was stopped (the machine is busy). The same kind of delay can also come before the turn's first input line is
// read or after the output, where the bot's clock cannot see it. v8 ends a turn at about 39ms, which leaves 11ms for
// such delays; a gap G of STALL_US (7ms) or more is taken as a warning that a delay of about G may come, so the turn's
// hard limit is lowered at once by G - STALL_US (ending the turn at about 49 - G ms), and the next STALL_TURNS turns
// start with the budget and the hard limit lowered by the same amount for the longest gap seen (at most STALL_CAP_US;
// scaled by TIME_SCALE like the budget). Turn 1 is not watched (1000ms limit, cold start). Normal turns never see such
// a gap (0 in the CodinGame test games), so their play and time stay v8's
static int STALL_US = 7000;
static int STALL_TURNS = 10;
static int STALL_CAP_US = 12000;
static bool STALL_ON = false;                       // watch this turn (turn 2 on)
static chrono::steady_clock::time_point LAST_EVAL;  // the last evaluation (reset when step 7 starts)
static chrono::steady_clock::time_point HARD_BASE;  // the hard limit before any cut
static long long STALL_MAX = 0;                     // the longest gap of this turn (us)
static long long STALL_CUT = 0;                     // us taken off this turn's hard limit
static long long STALL_MEM = 0;                     // the longest gap of the recent turns (us)
static int STALL_AGE = 1 << 20;                     // turns since the last gap
static long long stallCut(long long gap) { return min<long long>(STALL_CAP_US, max(0LL, gap - STALL_US)) * TIME_SCALE / 100; }
static bool pastHardEval() {  // pastHard() after an evaluation of step 7, also watching the gap since the last one
    auto now = chrono::steady_clock::now();
    long long gap = chrono::duration_cast<chrono::microseconds>(now - LAST_EVAL).count();
    LAST_EVAL = now;
    if (STALL_ON && gap >= STALL_US) {
        STALL_MAX = max(STALL_MAX, gap);
        long long c = stallCut(gap);
        if (c > STALL_CUT) {
            STALL_CUT = c;
            HARD_DEADLINE = HARD_BASE - chrono::microseconds(c);
        }
    }
    return pastHard();
}

struct Game {
    int n, turn;
    int myScore, opScore;
    vector<int> mu, ou;
    vector<vector<int>> adj;
    vector<Tri> tris;
    vector<vector<int>> dist, trisOf, pd;
    vector<int> opd;
    vector<bool> trap, danger;
    int myUnits, opUnits;
    // plan in progress
    vector<int> freeU, have;
    vector<bool> forbidden;
    vector<pair<int, int>> moves;
    vector<int> spawns;
    vector<bool> usedTri;
    vector<pair<int, int>> attacks;  // (triangle, target)

    // set up from the input; swap = true looks at the board from the enemy's side
    // (used to predict the enemy's moves of this turn)
    void init(const Input &in, int turn_, bool swap) {
        n = in.n;
        turn = turn_;
        myScore = swap ? in.opScore : in.myScore;
        opScore = swap ? in.myScore : in.opScore;
        mu = swap ? in.ou : in.mu;
        ou = swap ? in.mu : in.ou;
        adj = in.adj;
        tris = in.tris;
        if (swap)
            for (auto &t : tris) {
                if (t.owner != -1) t.owner = 1 - t.owner;
                swap_(t.meCan, t.opCan);
            }

        // all-pairs BFS distances (v5: computed once per turn and shared by every plan of the turn)
        static vector<vector<int>> distCache;
        static const Input *distOf = nullptr;
        static int distTurn = -1;
        if (distOf != &in || distTurn != turn) {
            distCache.assign(n, vector<int>(n, INF));
            for (int s = 0; s < n; s++) {
                auto &d = distCache[s];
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
            distOf = &in;
            distTurn = turn;
        }
        dist = distCache;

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

        // trap: every neighbor already has more enemy units; units there die this turn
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
        attacks.clear();
        usedTri.assign(tris.size(), false);
    }
    static void swap_(int &a, int &b) {
        int t = a;
        a = b;
        b = t;
    }

    // ---- small helpers ----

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
    int threat(int h) {
        int t = ou[h];
        for (int v : adj[h]) t = max(t, ou[v]);
        return t;
    }
    int dangerCorners(int i) {
        int k = 0;
        for (int c : tris[i].c)
            if (opd[c] <= SAFE_DIST) k++;
        return k;
    }
    bool safe(int i) { return dangerCorners(i) < 2; }
    int needCap(int h) { return CAP_THREAT ? max({1, ou[h] + 1, threat(h)}) : max(1, ou[h] + 1); }
    int needSur(int h) { return max(1, ou[h] + 1); }  // a neighbor held while surrounding a corner
    int needGuard(int h) { return max(1, threat(h) + 1); }

    vector<int> recycleCandidates() {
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
    int nearestFree(int c) {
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

    // (v7, C-10) what killing the enemy units on house h is worth: the units, plus (ATK_THREAT) when they
    // outnumber our units on a corner of one of our triangles next to h (they can take it this turn), plus
    // (ATK_DISARM) when h is a corner of an enemy triangle with enemy units on its 3 corners, by our units
    // above ATKR_FREE on the houses that triangle could ATTACK next turn
    int attackValue(int h) {
        int val = ou[h];
        if (ATK_THREAT > 0) {
            bool thr = false;
            for (int v : adj[h]) {
                if (ou[h] <= mu[v]) continue;
                for (int i : trisOf[v])
                    if (tris[i].owner == 0) thr = true;
            }
            if (thr) val += ATK_THREAT;
        }
        if (ATK_DISARM > 0) {
            int best = 0;
            for (int i : trisOf[h]) {
                const Tri &t = tris[i];
                if (t.owner != 1 || ou[t.c[0]] < 1 || ou[t.c[1]] < 1 || ou[t.c[2]] < 1) continue;
                vector<bool> seen(n, false);
                int ex = 0;
                for (int c : t.c)
                    for (int v : adj[c])
                        if (!seen[v]) {
                            seen[v] = true;
                            if (mu[v] > ATKR_FREE) ex += mu[v] - ATKR_FREE;
                        }
                best = max(best, ex);
            }
            val += ATK_DISARM * best;
        }
        return val;
    }

    // ---- 1. choose ATTACKs ----
    // an owned triangle with an unmoved unit on each corner kills every enemy unit on a house
    // next to one of its corners; worth it when the house holds ATTACK_MIN enemy units or more
    void step1Attacks() {
        if (!USE_ATTACK) return;
        vector<bool> hit(n, false);
        while (true) {
            int bt = -1, bh = -1, bv = 0;
            for (int i = 0; i < (int)tris.size(); i++) {
                const Tri &t = tris[i];
                if (t.owner != 0 || usedTri[i]) continue;
                if (freeU[t.c[0]] < 1 || freeU[t.c[1]] < 1 || freeU[t.c[2]] < 1) continue;
                for (int h = 0; h < n; h++) {
                    if (hit[h] || ou[h] == 0) continue;
                    int val = attackValue(h);
                    if (val < ATTACK_MIN) continue;
                    bool near = false;
                    for (int c : t.c)
                        for (int v : adj[c])
                            if (v == h) near = true;
                    if (!near) continue;
                    if (val > bv) {
                        bt = i;
                        bh = h;
                        bv = val;
                    }
                }
            }
            if (bt == -1) break;
            usedTri[bt] = true;
            hit[bh] = true;
            for (int c : tris[bt].c) freeU[c]--;  // these units are spent by the attack
            attacks.push_back({bt, bh});
        }
    }

    // ---- 2. choose triangles to SPAWN from ----
    void step2ChooseSpawns() {
        int rem = MAX_TURN - turn;
        vector<bool> targetHouse(n, false);
        int capturable = 0;
        for (auto &t : tris)
            if (t.owner != 0 && t.meCan == 1) {
                capturable++;
                for (int c : t.c) targetHouse[c] = true;
            }
        int demand = DEMAND_MUL * (capturable + opUnits);

        vector<pair<int, int>> cands;
        for (int i = 0; i < (int)tris.size(); i++) {
            if (tris[i].owner != 0 || usedTri[i]) continue;
            int travel = INF;
            for (int c : tris[i].c)
                for (int x = 0; x < n; x++)
                    if (targetHouse[x] && dist[c][x] < travel) travel = dist[c][x];
            cands.push_back({travel, i});
        }
        sort(cands.begin(), cands.end());

        for (auto &[travel, i] : cands) {
            if (myUnits + (int)spawns.size() >= demand) break;
            if (travel >= INF) travel = 0;
            int gain = (rem - travel) / UNIT_GAIN_DIV;
            if (rem - travel < 0) gain = -((travel - rem + UNIT_GAIN_DIV - 1) / UNIT_GAIN_DIV);
            int cost = safe(i) ? RECYCLE_COST : RISKY_COST;
            if (gain > cost) {
                spawns.push_back(i);
                usedTri[i] = true;
            }
        }
    }

    // ---- 3. choose houses to guard ----
    void step3Guards() {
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
            placeGuard(best, needGuard(best));
            for (int i : trisOf[best]) covered[i] = true;
        }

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

    // ---- 4. empty the corners of used triangles ----
    // includes the triangles used this turn: their corners must be empty next turn anyway
    void step4Recycle() {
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

    bool blocked(int h) { return forbidden[h] || trap[h]; }

    bool canLeaveAll() {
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

    // ---- 5. go capture triangles ----
    // a corner is ours at the end of the turn if we stand on it with enough units,
    // or if every neighbor of it holds more of our units than enemy units
    bool securedOcc(int c) { return have[c] >= needCap(c); }
    bool securedSur(int c) {
        if (adj[c].empty()) return false;
        for (int v : adj[c])
            if (have[v] < needSur(v)) return false;
        return true;
    }
    bool secured(int c) { return securedOcc(c) || securedSur(c); }

    // cost of bringing units to house h so that it holds `need` units
    long long fillCost(int h, int need) {
        if (blocked(h)) return INF;
        int deficit = need - have[h];
        if (deficit <= 0) return 0;
        int f = nearestFree(h);
        if (f == -1) return INF;
        return (long long)deficit * (pd[h][f] + 1);
    }
    // cost of taking corner c by surrounding it; the houses in `skip` are paid for elsewhere
    long long surCost(int c, int s1, int s2) {
        if (adj[c].empty()) return INF;
        long long cost = 0;
        for (int v : adj[c]) {
            if (v == s1 || v == s2) continue;
            cost += fillCost(v, needSur(v));
            if (cost >= INF) return INF;
        }
        return cost;
    }
    // best way to take triangle i: returns cost; sur = corner index taken by surrounding (-1: none)
    long long captureCost(int i, int &sur) {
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

    void step5Capture() {
        int T = tris.size();
        vector<bool> isTarget(T, false);
        for (int i = 0; i < T; i++) {
            const Tri &t = tris[i];
            if (t.owner != 0 && t.meCan == 1) isTarget[i] = true;
        }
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

    // ---- 6. spread the leftover units one by one ----
    // each unit goes to the nearest house that is not ours yet, at most MAX_STACK units per house
    void step6Leftover() {
        vector<int> claimed(n, 0);
        for (int h = 0; h < n; h++) {
            while (freeU[h] > 0) {
                int best = -1;
                for (int x = 0; x < n; x++) {
                    if (x == h || blocked(x) || owner(x) == 0 || pd[x][h] >= INF) continue;
                    if (have[x] + claimed[x] >= MAX_STACK) continue;
                    if (best == -1 || make_tuple(pd[x][h], claimed[x], ou[x]) <
                                          make_tuple(pd[best][h], claimed[best], ou[best]))
                        best = x;
                }
                if (best == -1 && blocked(h)) {
                    for (int v : adj[h])
                        if (!blocked(v)) {
                            best = v;
                            break;
                        }
                }
                if (best == -1) {
                    send(h, h, freeU[h]);  // stay
                    break;
                }
                claimed[best]++;
                send(h, best, 1);
            }
        }
    }

    // ---- 7. improve the first step of every unit by local search ----
    // The plan above gives every unit a target. Here each unit picks its real step for this turn
    // (stay or a neighbor), and each SPAWN its corner, to maximize a score of the end of the turn
    // computed with the referee's rules (enemy units assumed to stay where they are):
    //   triangles we hold, used triangles that become capturable again, houses we own,
    //   enemy units we surround minus our units that get surrounded, units in danger next turn,
    //   and the distance of each unit to its planned target (to keep the long-range plan).
    struct Unit {
        int from, target, at;
    };
    vector<Unit> units;
    vector<int> spawnAt;  // corner index (0..2) of each SPAWN
    vector<int> spent;    // units used by ATTACKs on each house
    vector<bool> attacked;

    int nextStep(int h, int c) {
        auto &d = pd[c];
        if (d[h] < INF)
            for (int v : adj[h])
                if (d[v] == d[h] - 1 && (v == c || !blocked(v))) return v;
        if (blocked(h))
            for (int v : adj[h])
                if (!blocked(v)) return v;
        return -1;
    }

    // first guess of the SPAWN corner: the one nearest to a capturable triangle
    int spawnCornerFirst(int i) {
        vector<bool> targetHouse(n, false);
        for (auto &t : tris)
            if (t.owner != 0 && t.meCan == 1)
                for (int c : t.c) targetHouse[c] = true;
        int best = -1, bestD = INF;
        for (int k = 0; k < 3; k++) {
            int c = tris[i].c[k];
            if (trap[c]) continue;
            int d = INF;
            for (int x = 0; x < n; x++)
                if (targetHouse[x] && dist[c][x] < d) d = dist[c][x];
            if (best == -1 || d < bestD || (d == bestD && c < tris[i].c[best])) {
                best = k;
                bestD = d;
            }
        }
        return best == -1 ? 0 : best;
    }

    void buildUnits() {
        spent.assign(n, 0);
        attacked.assign(n, false);
        for (auto &[i, h] : attacks) {
            for (int c : tris[i].c) spent[c]++;
            attacked[h] = true;
        }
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

        // enemy reach of this turn (enemy units start where they are now, minus the ones we attack)
        vector<int> op(n);
        for (int h = 0; h < n; h++) op[h] = attacked[h] ? 0 : ou[h];
        reach.assign(n, 0);
        supply.assign(n, 0);
        for (int v = 0; v < n; v++) {
            reach[v] = op[v];
            for (int w : adj[v]) reach[v] += op[w];
        }
        vector<int> mark(n, -1);
        for (int h = 0; h < n; h++) {
            auto add = [&](int x) {
                if (mark[x] != h) {
                    mark[x] = h;
                    supply[h] += op[x];
                }
            };
            add(h);
            for (int v : adj[h]) {
                add(v);
                for (int w : adj[v]) add(w);
            }
        }
        // (G-24) the most enemy units that can stand on v at the end of this turn: the ones on v and on
        // its neighbors (all of them may step in), plus one per enemy triangle that can SPAWN on v
        worst.assign(n, 0);
        for (int v = 0; v < n; v++) worst[v] = reach[v];
        if (UNSAFE_SPAWN)
            for (auto &t : tris)
                if (t.owner == 1)
                    for (int c : t.c) worst[c]++;
        // (v7) what the enemy can do from where it is now: opReach[v] = the most enemy units that can stand on v
        // at the end of this turn (the ones on v and on its neighbors all step in, plus one SPAWN per enemy
        // triangle with a corner on v)
        op0 = op;
        spawnOp.assign(n, 0);
        if (SUR_SPAWN)
            for (auto &t : tris)
                if (t.owner == 1)
                    for (int c : t.c) spawnOp[c]++;
        opReach.assign(n, 0);
        for (int v = 0; v < n; v++) opReach[v] = reach[v] + spawnOp[v];
        // houses an enemy triangle could ATTACK next turn (enemy units on its 3 corners)
        attackable.assign(n, false);
        for (auto &t : tris) {
            if (t.owner != 1) continue;
            if (op[t.c[0]] < 1 || op[t.c[1]] < 1 || op[t.c[2]] < 1) continue;
            for (int c : t.c)
                for (int v : adj[c]) attackable[v] = true;
        }
        prepFast();
    }
    vector<int> reach, supply, worst;
    vector<int> op0, spawnOp, opReach;  // (v7)
    vector<bool> attackable;

    // score of the end of the turn (bigger is better): against enemy units that stay, plus (when we
    // have a prediction) against the predicted enemy moves
    vector<pair<int, vector<int>>> preds;  // (weight x10, predicted enemy units at the end of this turn)
    long long evaluate() {
        evalCount++;
        if (!fast) return evaluateRef();
        int my[64], op[64];
        long long base = 0;
        for (int h = 0; h < n; h++) {
            my[h] = 0;
            op[h] = attacked[h] ? 0 : ou[h];
        }
        for (auto &u : units) {
            my[u.at]++;
            base -= (long long)W_DIST * dist[u.at][u.target];
        }
        for (size_t k = 0; k < spawns.size(); k++) my[tris[spawns[k]].c[spawnAt[k]]]++;
        // weighted mean of the two, so the scale stays the same as with one board
        // (scaled by the sum of the weights instead of divided, to keep every point of difference)
        // (v7) the board terms in tenths of a point (`tenth`) only count on the board where the enemy stays,
        // which has the weight 10: so they are added once, as they are, next to s * 10
        long long riskPart = 0, tenth = 0;
        long long s = evalFast(my, op, true, &riskPart, 0, &tenth);
        long long res;
        if (preds.empty()) res = (base + s) * 10 + tenth;
        else {
            // predictions equal to "the enemy stays" (or to each other) are scored once (the same sum)
            long long r = s * 10 + tenth + (long long)wSame * (s - riskPart);
            for (size_t k = 0; k < distinctPreds.size(); k++)
                r += (long long)distinctPreds[k].first *
                     evalFast(my, distinctPreds[k].second.data(), false, nullptr, predAtk[k]);
            res = base * wsumPreds + r;
        }
        if (CHECK_EVAL) {
            long long ref = evaluateRef();
            if (ref != res) cerr << "CHECK_EVAL mismatch turn " << turn << " fast " << res << " ref " << ref << endl;
        }
        return res;
    }
    // the plain version of evaluate (the same score; checks the fast one, and is used on a map over 64 houses)
    long long evaluateRef() {
        vector<int> my(n, 0), op(n, 0);
        long long base = 0;
        for (auto &u : units) {
            my[u.at]++;
            base -= (long long)W_DIST * dist[u.at][u.target];
        }
        for (size_t k = 0; k < spawns.size(); k++) my[tris[spawns[k]].c[spawnAt[k]]]++;
        for (int h = 0; h < n; h++) op[h] = attacked[h] ? 0 : ou[h];
        long long tenth = 0;
        long long s = evalWith(my, op, true, &tenth);
        if (preds.empty()) return (base + s) * 10 + tenth;
        long long wsum = 10, r = s * 10 + tenth;
        for (auto &[w, p] : preds) {
            wsum += w;
            r += (long long)w * evalWith(my, p, false, nullptr);
        }
        return base * wsum + r;
    }

    // (v7, from v6) can the enemy surround our units on house h this turn? Every neighbor v of h needs my[v] + 1
    // enemy units at the end of the turn. An enemy unit on w can end on w or on a neighbor of w, and each
    // enemy triangle can SPAWN one unit on one of its corners. By Hall's condition it is possible when, for
    // every set S of neighbors, the enemy units that can reach S (plus the SPAWNs on S) are at least the
    // units S needs. (A triangle with 2 corners in S counts twice: a little too careful.)
    bool surroundable(int h, const int *my) {
        int k = adj[h].size();
        if (k == 0 || k > 12) return false;
        int need[12], sp[12];
        uint64_t src[12];  // houses (as bits, house % 64) of the enemy units that can reach each neighbor
        for (int i = 0; i < k; i++) {
            int v = adj[h][i];
            need[i] = my[v] + 1;
            sp[i] = spawnOp[v];
            src[i] = srcM[v];
            if (opReach[v] < need[i]) return false;  // one neighbor alone already fails (most cases)
        }
        static uint64_t uni[1 << 12];
        static int nd[1 << 12], spw[1 << 12];
        uni[0] = 0;
        nd[0] = spw[0] = 0;
        for (int m = 1; m < (1 << k); m++) {
            int i = __builtin_ctz(m), r = m & (m - 1);
            uni[m] = uni[r] | src[i];
            nd[m] = nd[r] + need[i];
            spw[m] = spw[r] + sp[i];
            if (r && sumOp(uni[m]) + spw[m] < nd[m]) return false;
        }
        return true;
    }
    // (v10) the chance (per mille, SUR_P) that the enemy really surrounds our units on house h this turn: 0 when it
    // cannot (the same Hall's condition as surroundable), else by the slack without SPAWNs and the missing neighbors
    int surChance(int h, const int *my) {
        int k = adj[h].size();
        if (k == 0 || k > 12) return 0;
        int need[12], sp[12], missing = 0;
        uint64_t src[12];
        for (int i = 0; i < k; i++) {
            int v = adj[h][i];
            need[i] = my[v] + 1;
            sp[i] = spawnOp[v];
            src[i] = srcM[v];
            if (opReach[v] < need[i]) return 0;
            if (!(op0[v] > my[v])) missing++;
        }
        static uint64_t uni[1 << 12];
        static int nd[1 << 12], spw[1 << 12];
        uni[0] = 0;
        nd[0] = spw[0] = 0;
        int slack = INF;
        for (int m = 1; m < (1 << k); m++) {
            int i = __builtin_ctz(m), r = m & (m - 1);
            uni[m] = uni[r] | src[i];
            nd[m] = nd[r] + need[i];
            spw[m] = spw[r] + sp[i];
            int have = sumOp(uni[m]);
            if (have + spw[m] < nd[m]) return 0;
            slack = min(slack, have - nd[m]);
        }
        int a = slack < 0 ? 0 : slack == 0 ? 1 : slack <= 2 ? 2 : 3;
        return SUR_P[a][min(missing, 3)];
    }
    // (v10) the cost (tenths, the scale of the summed boards) of surChance units: each lost with that chance, on the
    // board where the enemy stays and on every predicted board (W_LOSS x the sum of the weights)
    long long surCost(long long perMille) {
        return perMille * W_LOSS * wsumPreds * SUR_SCALE / 100000;
    }
    int sumOp(uint64_t m) {
        int s = 0;
        for (; m; m &= m - 1) s += opOfBit[__builtin_ctzll(m)];
        return s;
    }

    // (v5) the same score as evalWith, computed with 64-bit masks of houses (C++ only, for speed:
    // more local search in the same time)
    bool fast = false;
    vector<uint64_t> adjM, triM, srcM;
    int opOfBit[64];
    uint64_t hasAdjM = 0, attackM = 0;
    long long evalCount = 0;
    void prepFast() {
        // (v7) enemy units by house bit and, for each house, the houses whose enemy units can reach it this turn
        // (used by surroundable also in the plain evaluate; houses h and h + 64 would share a bit, but maps
        // have at most 50 houses)
        for (int b = 0; b < 64; b++) opOfBit[b] = 0;
        for (int v = 0; v < n; v++) opOfBit[v & 63] += op0[v];
        srcM.assign(n, 0);
        for (int v = 0; v < n; v++) {
            if (op0[v] > 0) srcM[v] |= 1ULL << (v & 63);
            for (int w : adj[v])
                if (op0[w] > 0) srcM[v] |= 1ULL << (w & 63);
        }
        fast = FAST_EVAL && n <= 64;
        if (!fast) return;
        adjM.assign(n, 0);
        hasAdjM = 0;
        for (int h = 0; h < n; h++) {
            for (int v : adj[h]) adjM[h] |= 1ULL << v;
            if (!adj[h].empty()) hasAdjM |= 1ULL << h;
        }
        triM.assign(tris.size(), 0);
        for (size_t i = 0; i < tris.size(); i++)
            for (int c : tris[i].c) triM[i] |= 1ULL << c;
        attackM = 0;
        for (int h = 0; h < n; h++)
            if (attackable[h]) attackM |= 1ULL << h;
    }
    // group the predicted boards: the ones equal to "the enemy stays" add their weight to wSame,
    // equal ones are merged (called once the predictions are added, before step 7)
    int wSame = 0;
    long long wsumPreds = 10;
    vector<pair<int, vector<int>>> distinctPreds;
    vector<uint64_t> predAtk;  // (B-6) houses an enemy triangle could ATTACK next turn, on each predicted board
    void groupPreds() {
        wSame = 0;
        wsumPreds = 10;
        distinctPreds.clear();
        predAtk.clear();
        vector<int> op(n);
        for (int h = 0; h < n; h++) op[h] = attacked[h] ? 0 : ou[h];
        for (auto &[w, p] : preds) {
            wsumPreds += w;
            if (p == op && !(ATKR_PRED && W_ATKR > 0)) {
                wSame += w;
                continue;
            }
            bool merged = false;
            for (auto &dp : distinctPreds)
                if (dp.second == p) {
                    dp.first += w;
                    merged = true;
                    break;
                }
            if (!merged) distinctPreds.push_back({w, p});
        }
        for (auto &dp : distinctPreds) {
            uint64_t m = 0;
            if (ATKR_PRED && fast)
                for (auto &t : tris) {
                    if (t.owner != 1) continue;
                    const vector<int> &q = dp.second;
                    if (q[t.c[0]] < 1 || q[t.c[1]] < 1 || q[t.c[2]] < 1) continue;
                    for (int c : t.c) m |= adjM[c];
                }
            predAtk.push_back(m);
        }
    }
    long long evalFast(const int *my, const int *op, bool withRisk, long long *riskOut, uint64_t atkMask = 0,
                       long long *tenthOut = nullptr) {
        // surrounded units die (once per turn)
        uint64_t advMe = 0, advOp = 0;
        for (int h = 0; h < n; h++) {
            if (my[h] > op[h]) advMe |= 1ULL << h;
            else if (op[h] > my[h]) advOp |= 1ULL << h;
        }
        int my2[64], op2[64];
        int lost = 0, killed = 0;
        for (int h = 0; h < n; h++) {
            my2[h] = my[h];
            op2[h] = op[h];
            if (!((hasAdjM >> h) & 1)) continue;
            uint64_t a = adjM[h];
            if (my[h] > 0 && (a & ~advOp) == 0) {
                lost += my[h];
                my2[h] = 0;
            }
            if (op[h] > 0 && (a & ~advMe) == 0) {
                killed += op[h];
                op2[h] = 0;
            }
        }
        // house owners after that
        uint64_t adv2Me = 0, adv2Op = 0, occMe = 0, occOp = 0;
        for (int h = 0; h < n; h++) {
            if (my2[h] > op2[h]) adv2Me |= 1ULL << h;
            else if (op2[h] > my2[h]) adv2Op |= 1ULL << h;
            if (my2[h] > 0) occMe |= 1ULL << h;
            if (op2[h] > 0) occOp |= 1ULL << h;
        }
        uint64_t own0 = 0, own1 = 0;
        for (int h = 0; h < n; h++) {
            uint64_t bit = 1ULL << h;
            if (hasAdjM & bit) {
                uint64_t a = adjM[h];
                if ((a & ~adv2Me) == 0) {
                    own0 |= bit;
                    continue;
                }
                if ((a & ~adv2Op) == 0) {
                    own1 |= bit;
                    continue;
                }
            }
            if (adv2Me & bit) own0 |= bit;
            else if (adv2Op & bit) own1 |= bit;
        }
        int houses = __builtin_popcountll(own0);
        // (v7) corners the enemy can outnumber this turn: opReach[c] > our units on c
        uint64_t contM = 0;
        if (withRisk && W_TRISK > 0)
            for (int h = 0; h < n; h++)
                if (opReach[h] > my2[h]) contM |= 1ULL << h;
        // triangles
        int held = 0, ready = 0, theirs = 0, nearTri = 0, triRisk = 0;
        for (int i = 0; i < (int)tris.size(); i++) {
            const Tri &t = tris[i];
            uint64_t tm = triM[i];
            int owner = usedTri[i] ? -1 : t.owner;
            bool meCan = usedTri[i] ? false : t.meCan == 1;
            bool emptyMe = (tm & occMe) == 0;
            bool emptyOp = (tm & occOp) == 0;
            bool canMe = owner != -1 ? owner != 0 : (meCan || emptyMe);
            bool canOp = owner != -1 ? owner != 1 : (t.opCan == 1 || emptyOp);
            int o = owner;
            if (canMe && (tm & ~own0) == 0) o = 0;
            if (canOp && (tm & ~own1) == 0) o = 1;
            if (o == 0) {
                held++;
                if (withRisk && W_TRISK > 0 && (tm & ~contM) == 0) triRisk++;
            } else if (o == 1) theirs++;
            else if (!meCan && emptyMe) ready++;
            // can we take it next turn? every corner ours already, or one of our units next to it
            if (W_NEAR > 0 && o != 0 && (canMe || emptyMe)) {
                bool near = true;
                int missing = 0;
                for (int c : t.c) {
                    if ((own0 >> c) & 1) continue;
                    if (++missing > NEAR_MISSING || (adjM[c] & occMe) == 0) {
                        near = false;
                        break;
                    }
                }
                if (near) nearTri++;
            }
        }
        // units the enemy could surround with its own moves of this turn (the same rule as evalWith)
        int risky = 0;
        if (withRisk && W_RISK > 0 && RISK_MODE == 0) {
            int mx[64];
            for (int v = 0; v < n; v++) {
                int m = 0;
                for (int w : adj[v]) m = max(m, op2[w]);
                mx[v] = m;
            }
            for (int h = 0; h < n; h++) {
                if (my2[h] == 0 || adj[h].empty()) continue;
                bool all = true;
                for (int v : adj[h])
                    if (!(op2[v] + mx[v] > my2[v])) {
                        all = false;
                        break;
                    }
                if (all) risky += my2[h];
            }
        }
        if (withRisk && W_RISK > 0 && RISK_MODE == 1)
            for (int h = 0; h < n; h++) {
                if (my2[h] == 0 || adj[h].empty()) continue;
                bool all = true;
                int demand = 0;
                for (int v : adj[h]) {
                    if (reach[v] <= my[v]) {
                        all = false;
                        break;
                    }
                    demand += my[v] + 1;
                }
                if (all && demand <= supply[h]) risky += my2[h];
            }
        // (G-24) units on a house where the enemy can surround them whatever we predict
        int unsafe = 0;
        if (withRisk && W_UNSAFE > 0)
            for (int h = 0; h < n; h++) {
                if (my[h] == 0 || adj[h].empty()) continue;
                bool ok = false;
                for (int v : adj[h])
                    if (my[v] >= worst[v]) {
                        ok = true;
                        break;
                    }
                if (!ok) unsafe += my[h];
            }
        // (v7) units the enemy can really surround this turn ((v10) SUR_MODE 1: each with its chance surChance)
        int sur = 0;
        long long surPm = 0;
        if (withRisk && W_SUR > 0)
            for (int h = 0; h < n; h++)
                if (my2[h] > 0) {
                    if (SUR_MODE == 0) {
                        if (surroundable(h, my)) sur += my2[h];
                    } else
                        surPm += (long long)my2[h] * surChance(h, my);
                }
        // ATTACK next turn: a stack next to an enemy triangle that can attack loses everything
        int exposed = 0;
        if (W_ATKR > 0 && (withRisk || atkMask))
            for (uint64_t m = withRisk ? attackM : atkMask; m; m &= m - 1) {
                int h = __builtin_ctzll(m);
                if (my2[h] > ATKR_FREE) exposed += my2[h] - ATKR_FREE;
            }
        long long riskTerms = -(long long)W_RISK * risky - (long long)W_ATKR * exposed - (long long)W_UNSAFE * unsafe;
        if (riskOut) *riskOut = riskTerms;
        if (tenthOut) *tenthOut = -(long long)W_SUR * sur - (long long)W_TRISK * triRisk - surCost(surPm);
        return (long long)W_TRI * (held - theirs) + (long long)W_READY * ready + (long long)W_HOUSE * houses +
               (long long)W_KILL * killed - (long long)W_LOSS * lost + (long long)W_NEAR * nearTri + riskTerms;
    }

    long long evalWith(const vector<int> &my, const vector<int> &op, bool withRisk, long long *tenthOut) {
        long long score = 0;
        // surrounded units die (once per turn)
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
        // house owners after that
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
        // triangles
        int held = 0, ready = 0, theirs = 0, nearTri = 0, triRisk = 0;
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
            if (o == 0) {
                held++;
                // (v7) the enemy can outnumber all 3 corners this turn
                if (withRisk && W_TRISK > 0 && opReach[t.c[0]] > my2[t.c[0]] && opReach[t.c[1]] > my2[t.c[1]] &&
                    opReach[t.c[2]] > my2[t.c[2]])
                    triRisk++;
            } else if (o == 1) theirs++;
            else if (!meCan && emptyMe) ready++;
            // can we take it next turn? every corner ours already, or one of our units next to it
            if (W_NEAR > 0 && o != 0 && (canMe || emptyMe)) {
                bool near = true;
                int missing = 0;
                for (int c : t.c) {
                    if (own[c] == 0) continue;
                    if (++missing > NEAR_MISSING) {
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
        // units the enemy could surround with its own moves of this turn: every neighbor v can get
        // more enemy units than ours (from v and its neighbors), and the enemy units around are enough
        // for all the neighbors together
        int risky = 0;
        if (withRisk && W_RISK > 0 && RISK_MODE == 0)
            for (int h = 0; h < n; h++) {
                if (my2[h] == 0 || adj[h].empty()) continue;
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
            }
        if (withRisk && W_RISK > 0 && RISK_MODE == 1)
            for (int h = 0; h < n; h++) {
                if (my2[h] == 0 || adj[h].empty()) continue;
                bool all = true;
                int demand = 0;
                for (int v : adj[h]) {
                    if (reach[v] <= my[v]) {
                        all = false;
                        break;
                    }
                    demand += my[v] + 1;
                }
                if (all && demand <= supply[h]) risky += my2[h];
            }
        // (G-24) units on a house where the enemy can surround them whatever we predict: no neighbor v
        // keeps at least as many of our units as the most enemy units that can reach v this turn
        int unsafe = 0;
        if (withRisk && W_UNSAFE > 0)
            for (int h = 0; h < n; h++) {
                if (my[h] == 0 || adj[h].empty()) continue;
                bool ok = false;
                for (int v : adj[h])
                    if (my[v] >= worst[v]) {
                        ok = true;
                        break;
                    }
                if (!ok) unsafe += my[h];
            }
        // (v7) units the enemy can really surround this turn ((v10) SUR_MODE 1: each with its chance surChance)
        int sur = 0;
        long long surPm = 0;
        if (withRisk && W_SUR > 0)
            for (int h = 0; h < n; h++)
                if (my2[h] > 0) {
                    if (SUR_MODE == 0) {
                        if (surroundable(h, my.data())) sur += my2[h];
                    } else
                        surPm += (long long)my2[h] * surChance(h, my.data());
                }
        if (tenthOut) *tenthOut = -(long long)W_SUR * sur - (long long)W_TRISK * triRisk - surCost(surPm);
        // ATTACK next turn: a stack next to an enemy triangle that can attack loses everything
        int exposed = 0;
        if (withRisk && W_ATKR > 0)
            for (int h = 0; h < n; h++)
                if (attackable[h] && my2[h] > ATKR_FREE) exposed += my2[h] - ATKR_FREE;
        score += (long long)W_TRI * (held - theirs) + (long long)W_READY * ready + (long long)W_HOUSE * houses +
                 (long long)W_KILL * killed - (long long)W_LOSS * lost - (long long)W_RISK * risky -
                 (long long)W_ATKR * exposed + (long long)W_NEAR * nearTri - (long long)W_UNSAFE * unsafe;
        return score;
    }

    void step7Refine(chrono::steady_clock::time_point deadline) {
        groupPreds();
        LAST_EVAL = chrono::steady_clock::now();  // (v10t) the gaps are measured between evaluations of step 7 only
        long long cur = sweep(deadline);
        // then, until the time is up: change 2 or 3 units at once (moves that only pay off together,
        // like holding all the neighbors of a corner); keep the change if the score goes up
        if (units.empty()) return;
        mt19937 rng(12345 + turn);
        int iter = 0;
        while (true) {
            if ((iter++ & 15) == 0 && chrono::steady_clock::now() >= deadline) break;
            if (pastHardEval()) break;  // (v8) the hard limit of the turn, every try ((v10t) and the gap)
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

    // single changes until none raises the score; returns the score
    long long sweep(chrono::steady_clock::time_point deadline) {
        long long cur = evaluate();
        bool improved = true;
        // (v5) units with the same start, target and step are interchangeable: once one of them found no
        // better step, the others would not either (until something changes), so they are skipped
        vector<array<int, 3>> tried;
        while (improved && chrono::steady_clock::now() < deadline) {
            improved = false;
            tried.clear();
            for (size_t k = 0; k < units.size(); k++) {
                Unit &u = units[k];
                array<int, 3> key{u.from, u.target, u.at};
                if (find(tried.begin(), tried.end(), key) != tried.end()) continue;
                int keep = u.at;
                int bestAt = keep;
                long long best = cur;
                vector<int> opts{u.from};
                for (int v : adj[u.from]) opts.push_back(v);
                bool late = false;
                for (int v : opts) {
                    if (v == keep) continue;
                    if (pastHardEval()) {  // (v8) the hard limit of the turn, after every evaluation ((v10t) and the gap)
                        late = true;
                        break;
                    }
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
                    tried.clear();
                } else {
                    tried.push_back(key);
                }
                if (late) break;
                if ((k & 7) == 7 && chrono::steady_clock::now() >= deadline) break;
            }
            for (size_t k = 0; k < spawns.size(); k++) {
                int keep = spawnAt[k], bestAt = keep;
                long long best = cur;
                bool late = false;
                for (int c = 0; c < 3; c++) {
                    if (c == keep) continue;
                    if (pastHardEval()) {  // (v8) the hard limit of the turn, also for the SPAWN corners ((v10t) and the gap)
                        late = true;
                        break;
                    }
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
                    tried.clear();
                }
                if (late) break;
            }
        }
        return cur;
    }

    // where this side's units will be at the end of the turn (for the enemy prediction):
    // units[k] with its start house, and the SPAWN corners
    vector<pair<int, int>> endPositions() {
        vector<pair<int, int>> r;
        for (auto &u : units) r.push_back({u.from, u.at});
        for (size_t k = 0; k < spawns.size(); k++) {
            int c = tris[spawns[k]].c[spawnAt[k]];
            r.push_back({-1, c});
        }
        return r;
    }
    // our ATTACKs kill the enemy units that start on the attacked houses
    void addPrediction(int w, const vector<pair<int, int>> &enemyEnd) {
        vector<int> p(n, 0);
        for (auto &[from, at] : enemyEnd)
            if (from < 0 || !attacked[from]) p[at]++;
        preds.push_back({w, p});
    }

    // ---- 8. commands ----
    vector<string> step8Commands() {
        vector<string> cmds;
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
        for (auto &a : agg)
            cmds.push_back("MOVE " + to_string(a.first.first) + " " + to_string(a.first.second) + " " +
                           to_string(a.second));
        for (auto &[i, h] : attacks) {
            const Tri &t = tris[i];
            cmds.push_back("ATTACK " + to_string(t.c[0]) + " " + to_string(t.c[1]) + " " + to_string(t.c[2]) + " " +
                           to_string(h));
        }
        for (size_t k = 0; k < spawns.size(); k++) {
            const Tri &t = tris[spawns[k]];
            int a = spawnAt[k];
            cmds.push_back("SPAWN " + to_string(t.c[a]) + " " + to_string(t.c[(a + 1) % 3]) + " " +
                           to_string(t.c[(a + 2) % 3]));
        }
        return cmds;
    }
};

static long long T_PLAN = 0, T_REFINE = 0, N_PLAN = 0;  // TIME_LOG: microseconds in steps 1-6 / step 7
static int predWeight(int k) { return k == 0 ? WP0 : k == 1 ? WP1 : k == 2 ? WP2 : 0; }

// plan one side's turn (swap = true: the enemy's side) with the given prediction depth, using the
// time until `deadline`. Depth d first plans the other side with every depth k < d that has a weight
// (step 0), each in its own share of the prediction time, then runs steps 1-7 against those predictions
static Game planSide(const Input &in, int turn, bool swap, int depth, chrono::steady_clock::time_point deadline) {
    auto now = chrono::steady_clock::now();
    long long total = max<long long>(0, chrono::duration_cast<chrono::microseconds>(deadline - now).count());
    vector<pair<int, vector<pair<int, int>>>> ends;  // (weight, the other side's end positions)
    vector<int> ks;
    for (int k = 0; k < depth; k++)
        if (predWeight(k) > 0) ks.push_back(k);
    if (!ks.empty()) {
        long long share = total * PRED_SHARE / 100 / (long long)ks.size();
        for (int k : ks) {
            if (pastHard()) break;  // (v8) no time left for this prediction
            // (v8) a prediction never gets a deadline past this side's own
            auto d = min(deadline, chrono::steady_clock::now() + chrono::microseconds(share));
            Game e = planSide(in, turn, !swap, k, d);
            ends.push_back({predWeight(k), e.endPositions()});
        }
    }
    auto t0 = chrono::steady_clock::now();
    Game g;
    g.init(in, turn, swap);
    g.step1Attacks();
    g.step2ChooseSpawns();
    g.step3Guards();
    g.step4Recycle();
    g.step5Capture();
    g.step6Leftover();
    g.buildUnits();
    for (auto &[w, e] : ends) g.addPrediction(w, e);
    auto t1 = chrono::steady_clock::now();
    g.step7Refine(deadline);
    if (TIME_LOG) {
        T_PLAN += chrono::duration_cast<chrono::microseconds>(t1 - t0).count();
        T_REFINE += chrono::duration_cast<chrono::microseconds>(chrono::steady_clock::now() - t1).count();
        N_PLAN++;
    }
    return g;
}

int main(int argc, char **argv) {
    ios::sync_with_stdio(false);
    // local tests only: NAME=VALUE overrides a weight (the submitted bot gets no arguments)
    map<string, int *> knobs = {{"W_TRI", &W_TRI},   {"W_READY", &W_READY}, {"W_HOUSE", &W_HOUSE},
                                {"W_KILL", &W_KILL}, {"W_LOSS", &W_LOSS},   {"W_RISK", &W_RISK},
                                {"W_DIST", &W_DIST}, {"SEARCH_MS", &SEARCH_MS}, {"TIME_SCALE", &TIME_SCALE}, {"W_ATKR", &W_ATKR}, {"RISK_MODE", &RISK_MODE},
                                {"RECYCLE_COST", &RECYCLE_COST}, {"RISKY_COST", &RISKY_COST}, {"UNIT_GAIN_DIV", &UNIT_GAIN_DIV},
                                {"DEMAND_MUL", &DEMAND_MUL}, {"ATTACK_MIN", &ATTACK_MIN}, {"MAX_STACK", &MAX_STACK}, {"W_NEAR", &W_NEAR}, {"CAP_THREAT", &CAP_THREAT},
                                {"PRED_SHARE", &PRED_SHARE}, {"TIME_LOG", &TIME_LOG}, {"NEAR_MISSING", &NEAR_MISSING},
                                {"W_UNSAFE", &W_UNSAFE}, {"UNSAFE_SPAWN", &UNSAFE_SPAWN},
                                {"PRED_DEPTH", &PRED_DEPTH}, {"DEPTH_AUTO", &DEPTH_AUTO}, {"DEPTH3_EVALS", &DEPTH3_EVALS}, {"SAFE_DIST", &SAFE_DIST}, {"CHECK_EVAL", &CHECK_EVAL}, {"ATKR_PRED", &ATKR_PRED}, {"FAST_EVAL", &FAST_EVAL}, {"WP0", &WP0}, {"WP1", &WP1}, {"WP2", &WP2},
                                {"HARD_MS", &HARD_MS}, {"ATK_THREAT", &ATK_THREAT}, {"ATK_DISARM", &ATK_DISARM}, {"W_SUR", &W_SUR}, {"SUR_SPAWN", &SUR_SPAWN}, {"W_TRISK", &W_TRISK}, {"ATKR_FREE", &ATKR_FREE},
                                {"SUR_MODE", &SUR_MODE}, {"SUR_SCALE", &SUR_SCALE}};
    knobs["STALL_US"] = &STALL_US;  // (v10t)
    knobs["STALL_TURNS"] = &STALL_TURNS;
    knobs["STALL_CAP_US"] = &STALL_CAP_US;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        size_t eq = a.find('=');
        if (eq != string::npos && knobs.count(a.substr(0, eq))) *knobs[a.substr(0, eq)] = stoi(a.substr(eq + 1));
    }
    int n;
    cin >> n;
    for (int i = 0; i < n; i++) {
        int id, x, y;
        cin >> id >> x >> y;
    }
    int turn = 0;
    int depth = PRED_DEPTH;
    while (true) {
        turn++;
        Input in;
        if (!in.read(n)) return 0;
        auto start = in.arrived;  // (v8) v7 started the clock after reading the whole input
        long long budget = (long long)(turn == 1 ? 400 : SEARCH_MS) * 10 * TIME_SCALE;  // microseconds
        // (v8) the hard limit: HARD_MS - SEARCH_MS after the budget (turn 1: 400 + that, of the 1000ms limit). The
        // margin is not scaled by TIME_SCALE: it is for wall-clock delays, which do not shrink with the compute
        HARD_DEADLINE = start + chrono::microseconds(budget + (long long)(HARD_MS - SEARCH_MS) * 1000);
        HARD_CUTS = 0;
        // (v10t) a gap in the recent turns lowers the budget and the hard limit of this turn from the start
        STALL_ON = turn >= 2;
        STALL_MAX = 0;
        HARD_BASE = HARD_DEADLINE;
        STALL_CUT = STALL_ON && STALL_AGE < STALL_TURNS ? stallCut(STALL_MEM) : 0;
        budget -= STALL_CUT;
        HARD_DEADLINE = HARD_BASE - chrono::microseconds(STALL_CUT);
        // 0-7. predict the enemy (step 0, inside planSide), then plan our turn
        Game g = planSide(in, turn, false, depth, start + chrono::microseconds(budget));
        if (turn == 1 && DEPTH_AUTO) {
            // evaluations a normal turn would get (turn 1 has 400ms instead of SEARCH_MS)
            long long est = g.evalCount * SEARCH_MS / 400;
            depth = est >= DEPTH3_EVALS ? 3 : 2;
            if (TIME_LOG) cerr << "depth " << depth << " est " << est << endl;
        }
        vector<string> cmds = g.step8Commands();
        string out;
        for (size_t i = 0; i < cmds.size(); i++) out += (i ? ";" : "") + cmds[i];
        auto end = chrono::steady_clock::now();  // (v8) TIME_LOG: the time the output is written
        cout << (out.empty() ? "WAIT" : out) << endl;
        // (v10t) remember the longest gap of this turn for the next STALL_TURNS turns
        if (STALL_MAX >= STALL_US) {
            STALL_MEM = STALL_AGE < STALL_TURNS ? max(STALL_MEM, STALL_MAX) : STALL_MAX;
            STALL_AGE = 0;
        } else if (STALL_AGE < (1 << 20)) {
            STALL_AGE++;
        }
        if (TIME_LOG) {
            auto plan = chrono::duration_cast<chrono::milliseconds>(end - start).count();
            // (v8) over_us: how far past the deadline the output was written (negative: before it)
            long long over = chrono::duration_cast<chrono::microseconds>(end - start).count() - budget;
            cerr << "turn " << turn << " ms " << plan << " units " << g.units.size() << " evals " << g.evalCount << " plan_us " << T_PLAN << " refine_us " << T_REFINE << " plans " << N_PLAN << " over_us " << over << " hard_cuts " << HARD_CUTS << " stall_us " << STALL_MAX << " stall_cut " << STALL_CUT << endl;  // (v10t)
            T_PLAN = T_REFINE = N_PLAN = 0;
        }
    }
}
