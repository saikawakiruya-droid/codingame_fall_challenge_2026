// まね bot の一致率を測る道具。
// CodinGame のログ(上位プレイヤーとの対戦)を、シミュレーターのエンジンで最初から再生する。
// 両者の手はログのとおりに進め、上位プレイヤーの番では、同じ入力をまね bot にも渡して、
// まね bot が出した手と、上位プレイヤーが実際に出した手を比べる(まね bot の手は盤面に反映しない)。
//
// ビルド(ゲームのフォルダから。シミュレーターのソースを #include でまとめてビルドする。シミュレーターは変更しない):
//   powershell -ExecutionPolicy Bypass -File simulator\build.ps1 -Bot ..\sparring\tests\mimic_compare.cpp -Out build\mimic_compare.exe
// 使い方:
//   simulator\build\mimic_compare.exe --bot "simulator\build\mimic.exe --style mimic_spawner" <ログ or フォルダ> ...
//   --players Shymohn,GlobeMaster17   名前で絞る(既定: 全員)
//   --max-turn N                      ターン N までだけ数える(既定: 全部)
//
// 上位プレイヤーの側は、agents 行に「(me」が付いていない方。
// 数える項目(ターンごとに比べて、プレイヤーごとに合計):
//   SPAWN の数: 1ターンの SPAWN の数が同じだった割合、1ターン平均(本物 / まね)
//   SPAWN の三角形: 持っている三角形 1つずつ「使った / 使わなかった」が一致した割合、
//                   使った三角形の一致(2 x 共通 / (本物 + まね))
//   MOVE の数: 1ターン平均の MOVE コマンドの数(本物 / まね)
//   1体 MOVE: 1回の MOVE で動かす数が 1 の割合(本物 / まね)
//   行き先: ユニット 1体ずつの (出発の家, 実際に進む隣の家) の一致(2 x 共通 / (本物 + まね))。
//           MOVE の行き先は遠い家でもよいので、審判と同じ規則で「1歩目の家」に直して比べる

#define NOMINMAX
#include "../../simulator/src/cglog.cpp"
#include "../../simulator/src/engine.cpp"
#include "../../simulator/src/process.cpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

using namespace sim;

namespace {

struct Record {
    std::string input, real, mimic;
    bool first;
};

// 上位プレイヤーの番だけ、まね bot にも同じ入力を渡す。盤面はログの手で進める
class ShadowAgent : public Agent {
public:
    ShadowAgent(const CgLog& log, int index, BotProcess* bot) : log_(log), index_(index), bot_(bot) {}
    bool play(int frame, const std::string& input, bool firstTurn, std::string& out, std::string&, double& ms) override {
        ms = 0;
        const LogFrame* f = log_.frame(frame);
        if (!f) return false;
        out = f->stdoutLine;
        if (bot_) {
            std::string mo, me;
            double mms = 0;
            if (!botDead_ && !bot_->play(frame, input, firstTurn, mo, me, mms)) botDead_ = true;
            records.push_back({input, out, botDead_ ? "" : mo, firstTurn});
        }
        return true;
    }
    std::vector<Record> records;

private:
    const CgLog& log_;
    int index_;
    BotProcess* bot_;
    bool botDead_ = false;
};

// 入力から、家の数・隣・持っている三角形を読む
struct TurnInput {
    int n = 0;
    std::vector<std::vector<int>> adj;
    std::vector<std::array<int, 3>> mine;  // owner = 0 の三角形(角は小さい順)
    std::vector<std::vector<int>> dist;
    std::vector<int> mu, ou;  // 家ごとの自分 / 相手のユニット数
    int triCount = 0;
};

// n: 家の数(最初のターンの入力で読み、以後はそれを使う)
TurnInput parseInput(const std::string& input, bool first, int& n) {
    std::istringstream in(input);
    TurnInput t;
    if (first) {
        in >> n;
        for (int i = 0; i < n; i++) {
            int a, b, c;
            in >> a >> b >> c;
        }
    }
    int s0, s1;
    in >> s0 >> s1;
    std::vector<std::string> tok;
    std::string w;
    while (in >> w) tok.push_back(w);
    int houses = n;
    t.n = houses;
    t.mu.assign(n, 0);
    t.ou.assign(n, 0);
    for (int k = 0; k < n; k++) {
        int h = std::stoi(tok[3 * k]);
        t.mu[h] = std::stoi(tok[3 * k + 1]);
        t.ou[h] = std::stoi(tok[3 * k + 2]);
    }
    size_t i = 3 * (size_t)n;
    t.adj.assign(houses, {});
    int pc = std::stoi(tok[i++]);
    for (int k = 0; k < pc; k++) {
        int a = std::stoi(tok[i++]), b = std::stoi(tok[i++]);
        t.adj[a].push_back(b);
        t.adj[b].push_back(a);
    }
    int tc = std::stoi(tok[i++]);
    t.triCount = tc;
    for (int k = 0; k < tc; k++) {
        std::array<int, 3> c = {std::stoi(tok[i]), std::stoi(tok[i + 1]), std::stoi(tok[i + 2])};
        int owner = std::stoi(tok[i + 3]);
        i += 6;
        std::sort(c.begin(), c.end());
        if (owner == 0) t.mine.push_back(c);
    }
    t.dist.assign(houses, std::vector<int>(houses, 1 << 29));
    for (int s = 0; s < houses; s++) {
        std::vector<int> q = {s};
        t.dist[s][s] = 0;
        for (size_t k = 0; k < q.size(); k++)
            for (int v : t.adj[q[k]])
                if (t.dist[s][v] > t.dist[s][q[k]] + 1) { t.dist[s][v] = t.dist[s][q[k]] + 1; q.push_back(v); }
    }
    return t;
}

struct Cmds {
    std::map<std::pair<int, int>, int> steps;  // (出発, 1歩目の家) -> 体数
    std::vector<int> moveAmounts;              // MOVE 1回ごとの数
    std::multiset<std::array<int, 3>> spawns;
};

Cmds parseCmds(const std::string& line, const TurnInput& t) {
    Cmds c;
    std::stringstream ss(line);
    std::string part;
    while (std::getline(ss, part, ';')) {
        std::istringstream ps(part);
        std::string op;
        ps >> op;
        for (auto& ch : op) ch = (char)toupper((unsigned char)ch);
        if (op == "MOVE") {
            int a, b, k;
            if (!(ps >> a >> b >> k) || a < 0 || b < 0 || a >= t.n || b >= t.n || a == b || k <= 0) continue;
            if (t.dist[a][b] >= (1 << 29)) continue;
            int next = -1;  // 審判と同じ: 目的地までの距離が縮む隣の家のうち番号が最も小さい家
            std::vector<int> nb = t.adj[a];
            std::sort(nb.begin(), nb.end());
            for (int v : nb)
                if (t.dist[v][b] == t.dist[a][b] - 1) { next = v; break; }
            if (next < 0) continue;
            c.steps[{a, next}] += k;
            c.moveAmounts.push_back(k);
        } else if (op == "SPAWN") {
            std::array<int, 3> tri;
            if (!(ps >> tri[0] >> tri[1] >> tri[2])) continue;
            std::sort(tri.begin(), tri.end());
            c.spawns.insert(tri);
        }
    }
    return c;
}

struct Stats {
    int games = 0, turns = 0;
    int spawnCountSame = 0;
    long spawnReal = 0, spawnMimic = 0, spawnCommon = 0;
    long ownedTris = 0, ownedAgree = 0;
    long moveReal = 0, moveMimic = 0;
    long oneReal = 0, allReal = 0, oneMimic = 0, allMimic = 0;
    long unitsReal = 0, unitsMimic = 0, unitsCommon = 0;
    long destReal = 0, destMimic = 0, destCommon = 0;  // 1歩目の家だけ(出発は問わない)

    void add(const Record& r, const TurnInput& t) {
        Cmds a = parseCmds(r.real, t), b = parseCmds(r.mimic, t);
        turns++;
        spawnCountSame += a.spawns.size() == b.spawns.size();
        spawnReal += a.spawns.size();
        spawnMimic += b.spawns.size();
        for (auto& x : t.mine) {
            bool ra = a.spawns.count(x) > 0, rb = b.spawns.count(x) > 0;
            ownedTris++;
            ownedAgree += ra == rb;
            spawnCommon += ra && rb;
        }
        moveReal += a.moveAmounts.size();
        moveMimic += b.moveAmounts.size();
        for (int k : a.moveAmounts) { allReal++; oneReal += k == 1; }
        for (int k : b.moveAmounts) { allMimic++; oneMimic += k == 1; }
        std::map<int, int> da, db;
        for (auto& s : a.steps) { unitsReal += s.second; da[s.first.second] += s.second; }
        for (auto& s : b.steps) { unitsMimic += s.second; db[s.first.second] += s.second; }
        for (auto& s : a.steps) {
            auto it = b.steps.find(s.first);
            if (it != b.steps.end()) unitsCommon += std::min(s.second, it->second);
        }
        for (auto& d : da) { destReal += d.second; if (db.count(d.first)) destCommon += std::min(d.second, db[d.first]); }
        for (auto& d : db) destMimic += d.second;
    }
};

std::string pct(double x, double y) {
    char buf[32];
    snprintf(buf, sizeof buf, "%.0f%%", y > 0 ? 100.0 * x / y : 0.0);
    return buf;
}
std::string num(double x, double y) {
    char buf[32];
    snprintf(buf, sizeof buf, "%.1f", y > 0 ? x / y : 0.0);
    return buf;
}

// agents 行から、「(me」が付いていない側の番号と名前を探す
bool findTop(const std::string& path, int& idx, std::string& name) {
    std::ifstream f(std::filesystem::u8path(path));
    std::string line;
    bool inAgents = false;
    while (std::getline(f, line)) {
        if (line.rfind("agents:", 0) == 0) { inAgents = true; continue; }
        if (!inAgents) continue;
        if (line.rfind("frame", 0) == 0) break;
        std::istringstream ls(line);
        int k;
        std::string nm;
        if (ls >> k >> nm && line.find("(me") == std::string::npos) {
            idx = k;
            name = nm;
            return true;
        }
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    std::string bot;
    std::set<std::string> players;
    int maxTurn = 1 << 30;
    FILE* dump = nullptr;  // --dump FILE: 持っている三角形 1つずつの行(調査用の CSV)
    std::vector<std::string> paths;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--bot" && i + 1 < argc) bot = argv[++i];
        else if (a == "--players" && i + 1 < argc) {
            std::stringstream ss(argv[++i]);
            std::string p;
            while (std::getline(ss, p, ',')) players.insert(p);
        } else if (a == "--max-turn" && i + 1 < argc) {
            maxTurn = std::stoi(argv[++i]);
        } else if (a == "--dump" && i + 1 < argc) {
            dump = fopen(argv[++i], "w");
            if (dump) fprintf(dump, "player,game,turn,owned,tris,my_units,op_units,occupied,occupied_after,real,mimic\n");
        }
        else paths.push_back(a);
    }
    if (bot.empty() || paths.empty()) {
        fprintf(stderr, "usage: mimic_compare --bot \"<command>\" [--players a,b] [--max-turn N] <log or folder> ...\n");
        return 2;
    }
    std::vector<std::string> files;
    for (auto& p : paths) {
        namespace fs = std::filesystem;
        if (fs::is_directory(fs::u8path(p))) {
            std::vector<std::string> v;
            for (auto& e : fs::directory_iterator(fs::u8path(p)))
                if (e.is_regular_file() && e.path().extension() == ".log") v.push_back(e.path().u8string());
            std::sort(v.begin(), v.end());
            files.insert(files.end(), v.begin(), v.end());
        } else {
            files.push_back(p);
        }
    }
    std::map<std::string, Stats> by;
    for (auto& path : files) {
        int top;
        std::string name;
        if (!findTop(path, top, name)) continue;
        if (!players.empty() && !players.count(name)) continue;
        CgLog log;
        std::string error;
        if (!readCgLog(path, log, error)) {
            fprintf(stderr, "skip %s: %s\n", path.c_str(), error.c_str());
            continue;
        }
        BotProcess proc(bot, 0, 0);
        if (!proc.start()) {
            fprintf(stderr, "cannot start %s\n", bot.c_str());
            return 1;
        }
        Game g;
        g.board.loadFromParams(log.nodes, log.edges, log.units);
        g.league = 1;
        ShadowAgent a0(log, 0, top == 0 ? &proc : nullptr), a1(log, 1, top == 1 ? &proc : nullptr);
        g.agents[0] = &a0;
        g.agents[1] = &a1;
        g.run();
        proc.stop();
        auto& recs = top == 0 ? a0.records : a1.records;
        Stats& s = by[name];
        Stats& all = by["(all)"];
        s.games++;
        all.games++;
        int turn = 0, n = 0;
        for (auto& r : recs) {
            if (++turn > maxTurn) break;
            TurnInput t = parseInput(r.input, r.first, n);
            s.add(r, t);
            all.add(r, t);
            if (dump) {
                Cmds a = parseCmds(r.real, t), b = parseCmds(r.mimic, t);
                int mu = 0, ou = 0;
                for (int h = 0; h < t.n; h++) { mu += t.mu[h]; ou += t.ou[h]; }
                std::vector<int> after = t.mu;  // 本物の MOVE のあと
                for (auto& st : a.steps) { after[st.first.first] -= st.second; after[st.first.second] += st.second; }
                for (auto& x : t.mine) {
                    int occ = (t.mu[x[0]] > 0) + (t.mu[x[1]] > 0) + (t.mu[x[2]] > 0);
                    int occA = (after[x[0]] > 0) + (after[x[1]] > 0) + (after[x[2]] > 0);
                    fprintf(dump, "%s,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", name.c_str(), log.gameId.c_str(), turn,
                            (int)t.mine.size(), t.triCount, mu, ou, occ, occA, (int)a.spawns.count(x),
                            (int)b.spawns.count(x));
                }
            }
        }
    }
    if (dump) fclose(dump);
    printf("bot: %s\n", bot.c_str());
    printf("| player | games | turns | SPAWN count same | SPAWN/turn real / mimic | owned tri agree | spawned tri match |"
           " MOVE/turn real / mimic | 1-unit MOVE real / mimic | unit step match | dest house match |\n");
    printf("|---|---|---|---|---|---|---|---|---|---|---|\n");
    for (auto& kv : by) {
        const Stats& s = kv.second;
        printf("| %s | %d | %d | %s | %s / %s | %s | %s | %s / %s | %s / %s | %s | %s |\n", kv.first.c_str(), s.games,
               s.turns, pct(s.spawnCountSame, s.turns).c_str(), num(s.spawnReal, s.turns).c_str(),
               num(s.spawnMimic, s.turns).c_str(), pct(s.ownedAgree, s.ownedTris).c_str(),
               pct(2.0 * s.spawnCommon, s.spawnReal + s.spawnMimic).c_str(), num(s.moveReal, s.turns).c_str(),
               num(s.moveMimic, s.turns).c_str(), pct(s.oneReal, s.allReal).c_str(), pct(s.oneMimic, s.allMimic).c_str(),
               pct(2.0 * s.unitsCommon, s.unitsReal + s.unitsMimic).c_str(),
               pct(2.0 * s.destCommon, s.destReal + s.destMimic).c_str());
    }
    return 0;
}
