// See engine.hpp. Each function names the Java method it ports.
#include "engine.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

#include "java_random.hpp"

namespace sim {

namespace {

std::string tok(int player) { return "$" + std::to_string(player); }  // getNicknameToken()

bool contains(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }

std::vector<std::string> splitStr(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else
            cur += c;
    }
    out.push_back(cur);
    return out;
}

// String.split(String regex) with a single literal char: trailing empty strings are removed.
std::vector<std::string> javaSplit(const std::string& s, char sep) {
    if (s.find(sep) == std::string::npos) return {s};
    std::vector<std::string> out = splitStr(s, sep);
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

bool isJavaSpace(char c) {  // regex \s
    return c == ' ' || c == '\t' || c == '\n' || c == '\x0B' || c == '\f' || c == '\r';
}

std::string javaTrim(const std::string& s) {  // String.trim(): strips chars <= ' '
    size_t b = 0, e = s.size();
    while (b < e && (unsigned char)s[b] <= ' ') b++;
    while (e > b && (unsigned char)s[e - 1] <= ' ') e--;
    return s.substr(b, e - b);
}

std::string upper(std::string s) {
    for (auto& c : s)
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    return s;
}

struct ParseOverflow {};  // NumberFormatException from Integer.parseInt

int parseInt(const std::string& s) {
    long long v = 0;
    size_t i = 0;
    bool neg = false;
    if (i < s.size() && s[i] == '-') {
        neg = true;
        i++;
    }
    for (; i < s.size(); i++) {
        v = v * 10 + (s[i] - '0');
        if (v > 2147483648LL) throw ParseOverflow();
    }
    if (neg) v = -v;
    if (v > 2147483647LL || v < -2147483648LL) throw ParseOverflow();
    return (int)v;
}

bool isDigits(const std::string& s, bool allowNeg) {
    size_t i = 0;
    if (allowNeg && i < s.size() && s[i] == '-') i++;
    if (i >= s.size()) return false;
    for (; i < s.size(); i++)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

// Matches "^\s*WORD(\s+ARG){n}\s*$" (case-insensitive word, ARG = \d+ or -?\d+).
bool matchCommand(const std::string& cmd, const char* word, const std::vector<bool>& negAllowed,
                  std::vector<std::string>& args) {
    std::vector<std::string> toks;
    std::string cur;
    for (char c : cmd) {
        if (isJavaSpace(c)) {
            if (!cur.empty()) toks.push_back(cur);
            cur.clear();
        } else
            cur += c;
    }
    if (!cur.empty()) toks.push_back(cur);
    if (toks.size() != negAllowed.size() + 1) return false;
    if (upper(toks[0]) != word) return false;
    for (size_t i = 0; i < negAllowed.size(); i++)
        if (!isDigits(toks[i + 1], negAllowed[i])) return false;
    args.assign(toks.begin() + 1, toks.end());
    return true;
}

// TEXT x y text  ("^\s*TEXT\s+(-?\d+)\s+(-?\d+)\s+(.+)\s*$")
bool matchText(const std::string& cmd, std::vector<std::string>& args) {
    size_t i = 0, n = cmd.size();
    auto skipWs = [&]() {
        size_t s = i;
        while (i < n && isJavaSpace(cmd[i])) i++;
        return i - s;
    };
    auto readNum = [&](std::string& out) {
        size_t s = i;
        if (i < n && cmd[i] == '-') i++;
        size_t d = i;
        while (i < n && cmd[i] >= '0' && cmd[i] <= '9') i++;
        if (i == d) return false;
        out = cmd.substr(s, i - s);
        return true;
    };
    skipWs();
    if (n - i < 4 || upper(cmd.substr(i, 4)) != "TEXT") return false;
    i += 4;
    std::string x, y;
    if (skipWs() == 0 || !readNum(x)) return false;
    if (skipWs() == 0 || !readNum(y)) return false;
    if (i >= n || !isJavaSpace(cmd[i])) return false;
    std::string rest = cmd.substr(i + 1);
    bool any = false;
    for (char c : rest)
        if (c != '\n' && c != '\r') any = true;
    if (!any) return false;
    args = {x, y, rest};
    return true;
}

int32_t javaHash(const std::string& s) {
    uint32_t h = 0;
    for (unsigned char c : s) h = 31 * h + c;
    return (int32_t)h;
}

}  // namespace

// ---------------------------------------------------------------- Task (priorities, leagues)
int Task::priority() const {
    switch (kind) {
        case TaskKind::Debug: return -1;
        case TaskKind::Attack: return 0;
        case TaskKind::Move: return 1;
        case TaskKind::Spawn: return 2;
        case TaskKind::AddPath: return 3;
        case TaskKind::RemovePath: return 4;
    }
    return 0;
}
bool Task::allowMultiplePerFrame() const {
    return kind == TaskKind::Move || kind == TaskKind::Spawn || kind == TaskKind::Debug;
}
int Task::requiredLeague() const {
    switch (kind) {
        case TaskKind::Attack: return 2;
        case TaskKind::AddPath:
        case TaskKind::RemovePath: return 3;
        default: return 1;
    }
}

// ---------------------------------------------------------------- SummaryMap
void SummaryMap::add(const std::string& key, int amount) {
    for (auto& e : entries_)
        if (e.first == key) {
            e.second += amount;
            return;
        }
    entries_.push_back({key, amount});
    if ((double)entries_.size() > capacity_ * 0.75) capacity_ *= 2;  // HashMap.resize (never shrinks)
}

std::vector<std::pair<std::string, int>> SummaryMap::ordered() const {
    std::vector<std::pair<int, size_t>> idx;
    for (size_t i = 0; i < entries_.size(); i++) {
        uint32_t h = (uint32_t)javaHash(entries_[i].first);
        h ^= (h >> 16);
        idx.push_back({(int)(h & (uint32_t)(capacity_ - 1)), i});
    }
    std::stable_sort(idx.begin(), idx.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<std::pair<std::string, int>> out;
    for (auto& p : idx) out.push_back(entries_[p.second]);
    return out;
}

// ---------------------------------------------------------------- geometry (Node / Edge)
int Board::dist2(int a, int b) const {
    int dx = nodes[a].x - nodes[b].x, dy = nodes[a].y - nodes[b].y;
    return dx * dx + dy * dy;
}
double Board::dist(int a, int b) const { return std::sqrt((double)dist2(a, b)); }

bool Board::ccw(int a, int b, int c) const {  // Edge.ccw
    const Node &A = nodes[a], &B = nodes[b], &C = nodes[c];
    return (C.y - A.y) * (B.x - A.x) > (B.y - A.y) * (C.x - A.x);
}

bool Board::isCrossing(int a, int b, int c, int d) const {  // Edge.isCrossing: this=(a,b), edge=(c,d)
    if (a == b) return false;
    if (a == c || b == c || a == d || b == d) return false;
    return ccw(a, c, d) != ccw(b, c, d) && ccw(a, b, c) != ccw(a, b, d);
}

bool Board::isBlocked(int a, int b, const std::vector<std::pair<int, int>>& edges) const {  // Edge.isBlocked
    if (dist(a, b) > MAX_PATH_LENGTH) return true;
    for (auto& e : edges)
        if (isCrossing(a, b, e.first, e.second)) return true;
    return false;
}

std::vector<std::pair<int, int>> Board::currentEdges() const {
    std::vector<std::pair<int, int>> edges;
    for (auto& n1 : nodes)
        for (int n2 : n1.nb)
            if (n2 > n1.id) edges.push_back({n1.id, n2});
    return edges;
}

bool Board::canConnect(int from, int to) const {  // Board.canConnect
    if (from < 0 || to < 0) return false;          // Java would throw a NullPointerException here
    return !isBlocked(from, to, currentEdges());
}

void Board::addNeighbor(int a, int b) {  // Node.addNeighbor
    Node& n = nodes[a];
    if (contains(n.nb, b)) return;
    n.nb.push_back(b);
    std::stable_sort(n.nb.begin(), n.nb.end());
    addNeighbor(b, a);
}

void Board::removeNeighbor(int a, int b) {  // Node.removeNeighbor
    auto& v1 = nodes[a].nb;
    auto it = std::find(v1.begin(), v1.end(), b);
    if (it != v1.end()) v1.erase(it);
    auto& v2 = nodes[b].nb;
    it = std::find(v2.begin(), v2.end(), a);
    if (it != v2.end()) v2.erase(it);
}

std::vector<int> Board::bfs(int start, int blocked) const {  // Node.bfs
    int size = std::max(NODE_COUNT, (int)nodes.size());
    std::vector<int> d(size, size);
    d[start] = 0;
    std::vector<int> q{start};
    for (size_t qi = 0; qi < q.size(); qi++) {
        int cur = q[qi];
        for (int next : nodes[cur].nb) {
            if (d[next] < size || next == blocked) continue;
            d[next] = 1 + d[cur];
            q.push_back(next);
        }
    }
    return d;
}

int Board::ownerOf(int id) const {  // Node.getOwner
    const Node& n = nodes[id];
    if (!n.nb.empty()) {
        bool all0 = true, all1 = true;
        for (int v : n.nb) {
            if (!(nodes[v].units[0] > nodes[v].units[1])) all0 = false;
            if (!(nodes[v].units[1] > nodes[v].units[0])) all1 = false;
        }
        if (all0) return 0;
        if (all1) return 1;
    }
    if (n.units[0] > n.units[1]) return 0;
    if (n.units[1] > n.units[0]) return 1;
    return -1;
}

void Board::connect(int a, int b) {
    addNeighbor(a, b);
    updateTriangles();
}
void Board::disconnect(int a, int b) {
    removeNeighbor(a, b);
    updateTriangles();
}

// ---------------------------------------------------------------- triangles
bool Board::isInside(int n, int a, int b, int c) const {
    if (n == a || n == b || n == c) return false;
    bool c1 = ccw(n, a, b), c2 = ccw(n, b, c), c3 = ccw(n, c, a);
    bool hasNeg = !c1 || !c2 || !c3;
    bool hasPos = c1 || c2 || c3;
    return !(hasNeg && hasPos);
}

std::vector<TriP> Board::findTriangles() const {
    std::vector<TriP> result;
    for (auto& node1 : nodes)
        for (int node2 : node1.nb)
            for (int node3 : nodes[node2].nb) {
                if (node1.id < node2 && node2 < node3 && contains(node1.nb, node3)) {
                    bool inside = false;
                    for (auto& n : nodes)
                        if (isInside(n.id, node1.id, node2, node3)) {
                            inside = true;
                            break;
                        }
                    if (!inside) {
                        auto t = std::make_shared<Triangle>();
                        t->n1 = node1.id;
                        t->n2 = node2;
                        t->n3 = node3;
                        result.push_back(t);
                    }
                }
            }
    return result;
}

void Board::updateTriangles() {  // keeps the old Triangle object (owner etc.) when it still exists
    std::vector<TriP> old = triangles;
    std::vector<TriP> found = findTriangles();
    triangles.clear();
    for (auto& t : found) {
        TriP keep;
        for (auto& t2 : old)
            if (t2->hasNode(t->n1) && t2->hasNode(t->n2) && t2->hasNode(t->n3)) keep = t2;
        triangles.push_back(keep ? keep : t);
    }
}

bool Board::canUse(const Triangle& t, int p, int units) const {
    return t.owner == p && t.initialOwner == p && nodes[t.n1].remaining[p] >= units &&
           nodes[t.n2].remaining[p] >= units && nodes[t.n3].remaining[p] >= units;
}

void Board::use(Triangle& t, int units) {
    int o = t.owner;
    for (int id : {t.n1, t.n2, t.n3}) {
        int take = std::min(units, nodes[id].units[o]);
        nodes[id].units[o] -= take;
        nodes[id].remaining[o] -= take;
    }
    t.canCapture[o] = false;
    t.owner = -1;
}

bool Board::hasNeighbor(const Triangle& t, int node) const {
    return contains(nodes[t.n1].nb, node) || contains(nodes[t.n2].nb, node) || contains(nodes[t.n3].nb, node);
}

bool Board::capture(Triangle& t) {
    int old = t.owner;
    if (t.canCapture[0] && ownerOf(t.n1) == 0 && ownerOf(t.n2) == 0 && ownerOf(t.n3) == 0) t.owner = 0;
    if (t.canCapture[1] && ownerOf(t.n1) == 1 && ownerOf(t.n2) == 1 && ownerOf(t.n3) == 1) t.owner = 1;
    return t.owner != old;
}

void Board::updateAllowedCaptures(Triangle& t) {
    for (int i = 0; i < 2; i++) {
        if (t.owner != -1)
            t.canCapture[i] = t.owner != i;
        else
            t.canCapture[i] |= nodes[t.n1].units[i] == 0 && nodes[t.n2].units[i] == 0 && nodes[t.n3].units[i] == 0;
    }
}

// ---------------------------------------------------------------- map setup
void Board::loadFromParams(const std::string& nodeStr, const std::string& edgeStr, const std::string& unitStr) {
    nodes.clear();
    triangles.clear();
    for (auto& s : javaSplit(nodeStr, '_')) {
        auto parts = javaSplit(s, ',');
        Node n;
        n.id = (int)nodes.size();
        n.x = std::stoi(parts.at(0));
        n.y = std::stoi(parts.at(1));
        nodes.push_back(n);
    }
    for (auto& s : javaSplit(edgeStr, '_')) {
        auto parts = javaSplit(s, ',');
        if (parts.size() < 2) continue;
        addNeighbor(std::stoi(parts[0]), std::stoi(parts[1]));
    }
    int id = 0;
    for (auto& s : javaSplit(unitStr, '_')) {
        auto parts = javaSplit(s, ',');
        if (id >= (int)nodes.size() || parts.size() < 2) break;
        nodes[id].units[0] = std::stoi(parts[0]);
        nodes[id].units[1] = std::stoi(parts[1]);
        id++;
    }
    updateTriangles();
    while (finalizeTurn(false)) {
    }
}

bool Board::isStronglyConnected() const {
    int n = (int)nodes.size();
    for (auto& blocked : nodes) {
        int start = 0;
        if (start == blocked.id) start = 1;
        auto d = bfs(start, blocked.id);
        int unreachable = 0;
        for (int i = 0; i < n; i++)
            if (d[i] == (int)d.size()) unreachable++;
        if (unreachable > 1) return false;
    }
    return true;
}

// Board.obtuseAngle. pts = existing nodes + the 2 new ones (last). Triples made only of old
// nodes were already checked (and passed) when those nodes were added, so only triples with a
// new node are checked here; the boolean result is the same as the referee's full scan.
bool Board::obtuseAngle(const std::vector<std::pair<int, int>>& pts, int newCount) const {
    int n = (int)pts.size();
    int firstNew = n - newCount;
    auto d = [&](int i, int j) {
        int dx = pts[i].first - pts[j].first, dy = pts[i].second - pts[j].second;
        return std::sqrt((double)(dx * dx + dy * dy));
    };
    const double R2D = 57.29577951308232;  // Math.toDegrees
    for (int i1 = 0; i1 < n; i1++)
        for (int i2 = i1 + 1; i2 < n; i2++)
            for (int i3 = std::max(i2 + 1, firstNew); i3 < n; i3++) {
                double a = d(i1, i2), b = d(i1, i3), c = d(i2, i3);
                if (a > MAX_PATH_LENGTH || b > MAX_PATH_LENGTH || c > MAX_PATH_LENGTH) continue;
                double alpha = std::acos((b * b + c * c - a * a) / (2 * b * c)) * R2D;
                double beta = std::acos((a * a + c * c - b * b) / (2 * a * c)) * R2D;
                double gamma = std::acos((a * a + b * b - c * c) / (2 * a * b)) * R2D;
                if (alpha > MAX_ANGLE || beta > MAX_ANGLE || gamma > MAX_ANGLE) return true;
            }
    return false;
}

void Board::generate(int64_t seed) {
    JavaRandom random(seed);
    std::vector<std::pair<int, int>> existing;
    auto d2 = [](int x1, int y1, int x2, int y2) { return (x1 - x2) * (x1 - x2) + (y1 - y2) * (y1 - y2); };
    while (true) {
        int tries = 0;
        nodes.clear();
        triangles.clear();
        std::unordered_set<int> nodeDistances;
        while ((int)nodes.size() < NODE_COUNT && tries++ < 10000) {
            int x = SIDE_BORDER + random.nextInt(WIDTH);
            int y = TOP_BORDER + random.nextInt(HEIGHT);
            int mx = WIDTH - 1 - (x - SIDE_BORDER) + SIDE_BORDER;
            int my = HEIGHT - 1 - (y - TOP_BORDER) + TOP_BORDER;
            bool reject = false;
            for (auto& n : nodes)
                if (std::sqrt((double)d2(n.x, n.y, x, y)) < NODE_MIN_DIST) reject = true;
            if (!reject && std::sqrt((double)d2(x, y, mx, my)) < NODE_MIN_DIST) reject = true;
            if (!reject && nodeDistances.count(d2(x, y, mx, my))) reject = true;
            if (!reject)
                for (auto& n : nodes)
                    if (nodeDistances.count(d2(n.x, n.y, x, y))) reject = true;
            if (reject) continue;
            std::vector<std::pair<int, int>> pts;
            for (auto& n : nodes) pts.push_back({n.x, n.y});
            pts.push_back({x, y});
            pts.push_back({mx, my});
            if (obtuseAngle(pts, 2)) continue;
            nodeDistances.insert(d2(x, y, mx, my));
            for (auto& n : nodes) nodeDistances.insert(d2(n.x, n.y, x, y));
            Node n1, n2;
            n1.id = (int)nodes.size();
            n1.x = x;
            n1.y = y;
            n2.id = n1.id + 1;
            n2.x = mx;
            n2.y = my;
            nodes.push_back(n1);
            nodes.push_back(n2);
        }

        std::vector<std::pair<int, int>> edges;
        for (int i = 0; i < (int)nodes.size(); i++)
            for (int j = i + 1; j < (int)nodes.size(); j++) edges.push_back({i, j});
        std::stable_sort(edges.begin(), edges.end(), [&](const std::pair<int, int>& a, const std::pair<int, int>& b) {
            return dist(a.first, a.second) < dist(b.first, b.second);
        });
        existing.clear();
        for (auto& e : edges) {
            if (isBlocked(e.first, e.second, existing)) continue;
            addNeighbor(e.first, e.second);
            existing.push_back(e);
        }
        updateTriangles();
        if (isStronglyConnected() && (int)triangles.size() >= MIN_TRIANGLE_COUNT) break;
    }

    auto mirror = [&](int id) { return id % 2 == 0 ? id + 1 : id - 1; };
    std::set<std::pair<int, int>> tested;
    int removeEdgeCount =
        (int)((double)existing.size() * (random.nextDouble() * (SPARSE_MAX - SPARSE_MIN) + SPARSE_MIN));
    while (removeEdgeCount > 0) {
        removeEdgeCount -= 2;
        auto toDisconnect = existing[random.nextInt((int)existing.size())];
        if (tested.count(toDisconnect)) continue;
        int m1 = mirror(toDisconnect.first), m2 = mirror(toDisconnect.second);
        std::pair<int, int> partner{-1, -1};
        for (auto& e : existing)
            if ((e.first == m1 && e.second == m2) || (e.first == m2 && e.second == m1)) partner = e;
        if (partner.first < 0) throw std::runtime_error("map generation: mirror edge not found");
        tested.insert(toDisconnect);
        tested.insert(partner);
        updateTriangles();
        removeNeighbor(toDisconnect.first, toDisconnect.second);
        removeNeighbor(partner.first, partner.second);
        updateTriangles();
        if ((int)triangles.size() >= MIN_TRIANGLE_COUNT && isStronglyConnected()) {
            auto it = std::find(existing.begin(), existing.end(), toDisconnect);
            if (it != existing.end()) existing.erase(it);
            it = std::find(existing.begin(), existing.end(), partner);
            if (it != existing.end()) existing.erase(it);
        } else {
            addNeighbor(toDisconnect.first, toDisconnect.second);
            addNeighbor(partner.first, partner.second);
        }
    }

    std::vector<int> byX;
    for (auto& n : nodes) byX.push_back(n.id);
    std::stable_sort(byX.begin(), byX.end(), [&](int a, int b) { return nodes[a].x < nodes[b].x; });
    for (int i = 0; i < 3; i++) {
        nodes[byX[i]].units[0] = 1;
        nodes[mirror(byX[i])].units[1] = 1;
    }
    updateTriangles();
    while (finalizeTurn(false)) {
    }
}

std::string Board::paramNodes() const {
    std::string s;
    for (auto& n : nodes) s += (s.empty() ? "" : "_") + std::to_string(n.x) + "," + std::to_string(n.y);
    return s;
}
std::string Board::paramEdges() const {
    std::string s;
    for (auto& e : currentEdges()) s += (s.empty() ? "" : "_") + std::to_string(e.first) + "," + std::to_string(e.second);
    return s;
}
std::string Board::paramUnits() const {
    std::string s;
    for (auto& n : nodes)
        s += (s.empty() ? "" : "_") + std::to_string(n.units[0]) + "," + std::to_string(n.units[1]);
    return s;
}

// ---------------------------------------------------------------- turn processing
void Board::makeStats() {
    for (int p = 0; p < 2; p++) {
        statTriangles[p] = statUnits[p] = statNodes[p] = 0;
        for (auto& n : nodes) {
            statUnits[p] += n.units[p];
            if (ownerOf(n.id) == p) statNodes[p]++;
        }
        for (auto& t : triangles)
            if (t->owner == p) statTriangles[p]++;
    }
}

void Board::summarizeTurn(bool withManager) {
    if (withManager && gameSummary) {
        for (auto& kv : turnSummary_.ordered()) {
            std::string key = kv.first;
            size_t pos = key.find("%d");
            std::string msg = key.substr(0, pos) + std::to_string(kv.second) + key.substr(pos + 2);
            if (kv.second != 1) msg += "s";
            gameSummary->push_back(msg);
        }
    }
    turnSummary_.clear();
}

bool Board::surroundNodes() {
    if (killedSurrounded_) return false;
    killedSurrounded_ = true;
    std::vector<char> adv[2];
    for (int i = 0; i < 2; i++) {
        adv[i].assign(nodes.size(), 0);
        for (auto& n : nodes)
            if (n.units[i] > n.units[(i + 1) % 2]) adv[i][n.id] = 1;
    }
    bool surrounded = false;
    for (int i = 0; i < 2; i++) {
        int opp = (i + 1) % 2;
        for (auto& n : nodes) {
            if (n.units[i] > 0 && !n.nb.empty() &&
                std::all_of(n.nb.begin(), n.nb.end(), [&](int v) { return adv[opp][v] != 0; })) {
                addSummary(tok(opp) + " surrounded %d unit", n.units[i]);
                n.units[i] = 0;
                surrounded = true;
            }
        }
    }
    return surrounded;
}

bool Board::captureTriangles() {
    bool result = false;
    for (auto& t : triangles) {
        bool c = capture(*t);
        result |= c;
        if (c) addSummary(tok(t->owner) + " captured %d triangle", 1);
    }
    return result;
}

bool Board::finalizeTurn(bool withManager) {
    for (auto& n : nodes) {
        n.remaining[0] = n.units[0];
        n.remaining[1] = n.units[1];
    }
    for (auto& t : triangles) updateAllowedCaptures(*t);
    if (surroundNodes() || captureTriangles()) {
        makeStats();
        summarizeTurn(withManager);
        return true;
    }
    for (auto& t : triangles) {
        if (t->owner != -1) score[t->owner]++;
        t->initialOwner = t->owner;
    }
    makeStats();
    summarizeTurn(withManager);
    return false;
}

std::string Board::getInput(bool initial, int player, bool allowNewEdges) const {
    int opp = 1 - player;
    std::string sb;
    sb.reserve(8192);
    if (initial) {
        sb += std::to_string(nodes.size()) + "\n";
        for (auto& n : nodes) sb += std::to_string(n.id) + " " + std::to_string(n.x) + " " + std::to_string(n.y) + "\n";
    }
    auto edges = currentEdges();
    std::vector<std::pair<int, int>> canLink;
    if (allowNewEdges) {
        for (auto& n1 : nodes)
            for (auto& n2 : nodes)
                if (n1.id < n2.id && !contains(n1.nb, n2.id) && !isBlocked(n1.id, n2.id, edges))
                    canLink.push_back({n1.id, n2.id});
    }
    sb += std::to_string(score[player]) + " " + std::to_string(score[opp]) + "\n";
    for (auto& n : nodes)
        sb += std::to_string(n.id) + " " + std::to_string(n.units[player]) + " " + std::to_string(n.units[opp]) + "\n";
    sb += std::to_string(edges.size()) + "\n";
    for (auto& e : edges) sb += std::to_string(e.first) + " " + std::to_string(e.second) + "\n";
    sb += std::to_string(triangles.size()) + "\n";
    for (auto& t : triangles) {
        int ownerId = t->owner == player ? 0 : (t->owner != -1 ? 1 : -1);
        sb += std::to_string(t->n1) + " " + std::to_string(t->n2) + " " + std::to_string(t->n3) + " " +
              std::to_string(ownerId) + " " + (t->canCapture[player] ? "1" : "0") + " " +
              (t->canCapture[opp] ? "1" : "0") + "\n";
    }
    sb += std::to_string(canLink.size()) + "\n";
    for (auto& e : canLink) sb += std::to_string(e.first) + " " + std::to_string(e.second) + "\n";
    return sb;
}

std::vector<InputError> Board::popErrors(int player) {  // Player.popErrors
    std::vector<InputError> result;
    auto& errs = errors[player];
    while (!errs.empty()) {
        int code = errs[0].code;
        std::vector<InputError> ofType, rest;
        for (auto& e : errs) (e.code == code ? ofType : rest).push_back(e);
        errs = rest;
        if (ofType.size() <= 3)
            result.insert(result.end(), ofType.begin(), ofType.end());
        else {
            result.push_back(ofType[0]);
            result.push_back(ofType[1]);
            result.push_back({std::to_string(ofType.size() - 2) + " more errors of that type", code, ofType[0].critical});
        }
    }
    return result;
}

// ---------------------------------------------------------------- tasks: canApply / apply
int64_t Board::taskCost(const Task& t) const {
    if (t.kind == TaskKind::AddPath && t.from >= 0 && t.to >= 0) return dist2(t.from, t.to);
    return 0;
}

bool Board::canApply(const Task& t, bool strict) const {
    int p = t.player;
    switch (t.kind) {
        case TaskKind::Debug: return true;
        case TaskKind::Move: {
            if (!strict) return true;
            if (t.failedParsing) return false;
            // Node.canMoveTo
            if (t.from == t.to) return false;
            if (nodes[t.from].remaining[p] <= 0) return false;
            return bfs(t.to)[t.from] > 0;
        }
        case TaskKind::Spawn: return !t.failedParsing && canUse(*t.triangle, p, 0);
        case TaskKind::Attack:
            if (!strict) return true;
            return !t.failedParsing && canUse(*t.triangle, p, 1) && hasNeighbor(*t.triangle, t.target);
        case TaskKind::AddPath: {
            bool valid = !t.failedParsing && canUse(*t.triangle, p, 1) && !contains(nodes[t.from].nb, t.to);
            if (!strict) valid = true;
            valid &= canConnect(t.from, t.to);
            return valid;
        }
        case TaskKind::RemovePath:
            if (!strict) return true;
            return !t.failedParsing && canUse(*t.triangle, p, 1) && contains(nodes[t.from].nb, t.to) &&
                   !t.triangle->hasNode(t.to);
    }
    return false;
}

void Board::apply(Task& t) {
    int p = t.player;
    switch (t.kind) {
        case TaskKind::Debug: break;
        case TaskKind::Move: {
            Node& from = nodes[t.from];
            t.amount = std::min(t.amount, from.remaining[p]);  // getMoveAmount
            // Node.moveTo
            if (t.from == t.to) break;
            int amount = std::min(t.amount, from.remaining[p]);
            if (amount <= 0) break;
            auto d = bfs(t.to);
            for (int next : from.nb) {
                if (d[next] < d[t.from]) {
                    from.units[p] -= amount;
                    from.remaining[p] -= amount;
                    nodes[next].units[p] += amount;
                    break;
                }
            }
            break;
        }
        case TaskKind::Spawn:
            use(*t.triangle, 0);
            nodes[t.from].units[p]++;
            break;
        case TaskKind::Attack: {
            use(*t.triangle, 1);
            int opp = 1 - p;
            t.amount = nodes[t.target].units[opp];
            nodes[t.target].units[opp] = 0;
            nodes[t.target].remaining[opp] = 0;
            break;
        }
        case TaskKind::AddPath:
            use(*t.triangle, 1);
            connect(t.from, t.to);
            break;
        case TaskKind::RemovePath:
            use(*t.triangle, 1);
            disconnect(t.from, t.to);
            break;
    }
}

void Board::applyActions(TaskManager& tm) {
    killedSurrounded_ = false;
    auto tasks = tm.popTasks(*this);
    std::vector<TaskP> toApply;
    for (int p = 0; p < 2; p++) {
        while (!tasks[p].empty()) {
            TaskP t = tasks[p].front();
            tasks[p].erase(tasks[p].begin());
            if (!canApply(*t, true)) continue;
            toApply.push_back(t);
            if (!t->allowMultiplePerFrame()) break;
        }
    }
    std::stable_sort(toApply.begin(), toApply.end(),
                     [&](const TaskP& a, const TaskP& b) { return taskCost(*a) < taskCost(*b); });
    for (auto& t : toApply) {
        if (!canApply(*t, false)) continue;
        if (t->allowMultiplePerFrame() && !canApply(*t, true)) continue;
        if (t->kind == TaskKind::Spawn) addSummary(tok(t->player) + " spawned %d unit", 1);
        if (t->kind == TaskKind::AddPath) addSummary(tok(t->player) + " added %d path", 1);
        if (t->kind == TaskKind::RemovePath) addSummary(tok(t->player) + " removed %d path", 1);
        apply(*t);
        if (t->kind == TaskKind::Attack) addSummary(tok(t->player) + " attacked %d unit", t->amount);
    }
    tm.returnTasks(tasks);
    makeStats();
    if (!tm.hasTasks(*this)) summarizeTurn(true);
}

// ---------------------------------------------------------------- parsing (Task.parseTask)
namespace {
struct Parser {
    Board& board;
    Task& task;
    void error(const std::string& msg, int code, bool critical) {  // addParsingError
        if (task.failedParsing) return;
        task.failedParsing = true;
        board.addError(task.player, msg, code, critical);
    }
    int getNode(const std::string& s) {
        int id = parseInt(s);
        if (id < 0 || id >= (int)board.nodes.size()) {
            error("Invalid node: " + s, INVALID_NODE, false);
            return -1;
        }
        return id;
    }
    TriP getTriangle(int a, int b, int c) {
        if (a < 0 || b < 0 || c < 0) return nullptr;
        for (auto& t : board.triangles)
            if (t->hasNode(a) && t->hasNode(b) && t->hasNode(c)) return t;
        error("Invalid triangle: " + std::to_string(a) + " " + std::to_string(b) + " " + std::to_string(c),
              INVALID_TRIANGLE, false);
        return nullptr;
    }
};
}  // namespace

TaskP parseTask(Board& board, int player, const std::string& command, int league) {
    std::string tr = javaTrim(command);
    if (tr.empty()) return nullptr;
    if (upper(tr) == "WAIT") return nullptr;
    TaskP task;
    std::vector<std::string> a;
    const std::vector<bool> N3(3, false), N4(4, false);
    try {
        if (matchCommand(command, "MOVE", {false, false, true}, a)) {
            task = std::make_shared<Task>(Task{TaskKind::Move, player});
            Parser ps{board, *task};
            task->from = ps.getNode(a[0]);
            task->to = ps.getNode(a[1]);
            task->amount = parseInt(a[2]);
            if (task->amount <= 0) ps.error("Amount of units to move must be positive", POSITIVE_AMOUNT, false);
        } else if (matchCommand(command, "SPAWN", N3, a)) {
            task = std::make_shared<Task>(Task{TaskKind::Spawn, player});
            Parser ps{board, *task};
            task->from = ps.getNode(a[0]);
            int n2 = ps.getNode(a[1]);
            int n3 = ps.getNode(a[2]);
            task->triangle = ps.getTriangle(task->from, n2, n3);
        } else if (matchCommand(command, "ATTACK", N4, a)) {
            task = std::make_shared<Task>(Task{TaskKind::Attack, player});
            Parser ps{board, *task};
            int n1 = ps.getNode(a[0]);
            int n2 = ps.getNode(a[1]);
            int n3 = ps.getNode(a[2]);
            task->target = ps.getNode(a[3]);
            task->triangle = ps.getTriangle(n1, n2, n3);
            if (!task->failedParsing && !board.hasNeighbor(*task->triangle, task->target))
                ps.error("Can't attack house " + std::to_string(task->target) + " from given triangle", NOT_NEAR_TRIANGLE,
                         false);
        } else if (matchCommand(command, "ADD_PATH", N4, a) || matchCommand(command, "REMOVE_PATH", N4, a)) {
            bool add = matchCommand(command, "ADD_PATH", N4, a);
            task = std::make_shared<Task>(Task{add ? TaskKind::AddPath : TaskKind::RemovePath, player});
            Parser ps{board, *task};
            task->from = ps.getNode(a[0]);
            int n2 = ps.getNode(a[1]);
            int n3 = ps.getNode(a[2]);
            task->to = ps.getNode(a[3]);
            task->triangle = ps.getTriangle(task->from, n2, n3);
            if (add) {
                if (!task->failedParsing && !board.canConnect(task->from, task->to))
                    ps.error("Can't connect houses " + std::to_string(task->from) + " and " + std::to_string(task->to),
                             CANT_ADD_PATH, false);
            } else {
                if (!task->failedParsing && !board.hasNeighbor(*task->triangle, task->to))
                    ps.error("House " + std::to_string(task->to) + " isn't connected to given triangle",
                             NOT_NEAR_TRIANGLE, false);
            }
        } else if (matchCommand(command, "LINE", std::vector<bool>(4, true), a) ||
                   matchCommand(command, "RECT", std::vector<bool>(4, true), a) ||
                   matchCommand(command, "CIRCLE", std::vector<bool>(3, true), a)) {
            for (auto& s : a) parseInt(s);
            task = std::make_shared<Task>(Task{TaskKind::Debug, player});
        } else if (matchText(command, a)) {
            parseInt(a[0]);
            parseInt(a[1]);
            task = std::make_shared<Task>(Task{TaskKind::Debug, player});
        }
    } catch (ParseOverflow&) {
        board.addError(player, "Unknown command: " + command, UNKNOWN_COMMAND, true);
        return nullptr;
    }
    if (!task) {
        board.addError(player, "Unknown command: " + command, UNKNOWN_COMMAND, true);
        return nullptr;
    }
    Parser ps{board, *task};
    if (task->requiredLeague() > league) {
        ps.error("Command not available in your league: " + command, NOT_AVAILABLE, false);
        return nullptr;
    }
    if (!board.canApply(*task, true)) ps.error("Task can't be applied: " + command, CANT_BE_APPLIED, false);
    return task;
}

// ---------------------------------------------------------------- TaskManager
void TaskManager::parseTasks(Board& board, int player, const std::string& command, int league) {
    for (auto& comm : javaSplit(command, ';')) {
        if (upper(comm).rfind("MSG ", 0) == 0) continue;  // player.setMessage(...)
        TaskP t = parseTask(board, player, comm, league);
        if (t) tasks.push_back(t);
    }
}

std::vector<TaskP> TaskManager::peekTasks(Board& board) {
    for (int i = (int)tasks.size() - 1; i >= 0; i--)
        if (!board.canApply(*tasks[i], true)) tasks.erase(tasks.begin() + i);
    std::vector<TaskP> result;
    for (auto& t : tasks) {
        if (!result.empty() && result[0]->priority() > t->priority()) result.clear();
        if (result.empty() || t->priority() == result[0]->priority()) result.push_back(t);
    }
    std::stable_sort(result.begin(), result.end(),
                     [&](const TaskP& a, const TaskP& b) { return board.taskCost(*a) < board.taskCost(*b); });
    return result;
}

bool TaskManager::hasDebug(Board& board) {
    if (!hasTasks(board)) return false;
    return peekTasks(board)[0]->priority() == -1;
}

std::array<std::vector<TaskP>, 2> TaskManager::popTasks(Board& board) {
    auto pop = peekTasks(board);
    for (auto& t : pop) {
        auto it = std::find(tasks.begin(), tasks.end(), t);
        if (it != tasks.end()) tasks.erase(it);
    }
    std::array<std::vector<TaskP>, 2> result;
    for (auto& t : pop) result[t->player].push_back(t);
    return result;
}

void TaskManager::returnTasks(std::array<std::vector<TaskP>, 2>& t) {
    for (auto& v : t) tasks.insert(tasks.end(), v.begin(), v.end());
}

// ---------------------------------------------------------------- Referee
void Game::killPlayer(int p, const std::string& msg, TurnRecord& rec, std::vector<std::string>& pendingTips) {
    if (!active[p]) return;
    rec.summary.push_back(tok(p) + ": " + msg);
    active[p] = false;
    board.score[p] = -1;
    ended = true;  // gameManager.endGame()
    if (loser < 0) {
        loser = p;
        endReason = msg;
    }
    pendingTips.push_back(tok(p) + " " + msg + "!");
}

void Game::gameTurn(int turn, TurnRecord& rec) {
    std::vector<std::string> tips;
    board.gameSummary = &rec.summary;
    if (!tm.hasTasks(board)) {
        if (board.finalizeTurn(true)) {
            maxTurns++;
            return;
        }
        inputTurns++;
        std::vector<int> act;
        for (int p = 0; p < 2; p++)
            if (active[p]) act.push_back(p);
        bool ok[2] = {false, false};
        std::string outs[2];
        for (int p : act) {
            int opp = 1 - p;
            if (board.statUnits[p] == 0 && board.statTriangles[p] == 0) {
                killPlayer(p, "no units or triangles left", rec, tips);
                continue;
            }
            if (board.statUnits[p] == 1 && board.statTriangles[p] == 0 && board.score[p] < board.score[opp]) {
                killPlayer(p, "can't score any more points", rec, tips);
                continue;
            }
            if ((double)board.statTriangles[opp] >= (double)board.triangles.size() * 0.8) {
                killPlayer(p, "is dominated", rec, tips);
                continue;
            }
            std::string input = board.getInput(turn == 1, p, league >= 3);
            std::string out, err;
            double ms = 0;
            int frame = rec.firstFrame + (int)rec.agents.size();
            ok[p] = agents[p]->play(frame, input, turn == 1, out, err, ms);
            outs[p] = out;
            rec.agents.push_back(p);
            rec.stdouts.push_back(out);
            rec.stderrs.push_back(err);
            rec.times.push_back(ms);
        }
        for (int p = 0; p < 2; p++) {
            if (!active[p]) continue;
            if (!ok[p])
                killPlayer(p, "timeout", rec, tips);
            else
                tm.parseTasks(board, p, outs[p], league);
            for (auto& e : board.popErrors(p)) {
                if (e.critical)
                    killPlayer(p, e.message, rec, tips);
                else
                    rec.summary.push_back(tok(p) + ": " + e.message);
            }
        }
        if (tm.hasDebug(board)) tm.popTasks(board);  // Board.applyDebug
    } else {
        maxTurns++;
    }
    board.applyActions(tm);
    for (auto& t : tips) tooltips.push_back("frame " + std::to_string(rec.lastFrame()) + ": " + t);
}

void Game::run() {
    for (int turn = 1; turn <= maxTurns; turn++) {
        TurnRecord rec;
        rec.firstFrame = frameCount() + 1;
        gameTurn(turn, rec);
        turns.push_back(rec);
        if (ended) break;
    }
    board.gameSummary = nullptr;
    for (int p = 0; p < 2; p++)
        if (agents[p]) agents[p]->stop();
}

}  // namespace sim
