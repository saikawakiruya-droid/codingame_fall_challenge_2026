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
//   --agent N                         自分(me)の agent_id が N のログだけ(Gold の v4 は 6849502)
//   --result win|loss                 上位プレイヤーの側が勝った / 負けたログだけ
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
        std::string mo;
        if (bot_) {
            std::string me;
            double mms = 0;
            if (!botDead_ && !bot_->play(frame, input, firstTurn, mo, me, mms)) botDead_ = true;
            if (botDead_) mo.clear();
        }
        records.push_back({input, out, mo, firstTurn});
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
    int myTris = 0, opTris = 0;  // 持っている三角形の数(自分 / 相手)
    std::vector<std::array<int, 3>> triC;  // 全三角形の角(入力の順)
    std::vector<int> triOwner;             // 全三角形の持ち主
    int myScore = 0, opScore = 0;

    // 家の持ち主(0 = 自分、1 = 相手、-1 = なし)。ルールブック4章
    int ownerOf(int h) const {
        if (!adj[h].empty()) {
            bool a0 = true, a1 = true;
            for (int v : adj[h]) {
                if (!(mu[v] > ou[v])) a0 = false;
                if (!(ou[v] > mu[v])) a1 = false;
            }
            if (a0) return 0;
            if (a1) return 1;
        }
        return mu[h] > ou[h] ? 0 : ou[h] > mu[h] ? 1 : -1;
    }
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
    in >> t.myScore >> t.opScore;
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
        t.triC.push_back(c);
        t.triOwner.push_back(owner);
        t.myTris += owner == 0;
        t.opTris += owner == 1;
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
    std::vector<int> attackTargets;            // ATTACK の的の家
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
        } else if (op == "ATTACK") {
            int a, b, d, target;
            if (ps >> a >> b >> d >> target) c.attackTargets.push_back(target);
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
    long atkReal = 0, atkMimic = 0, atkCommon = 0;     // ATTACK の数と、的の家の一致
    int atkTurnSame = 0;                               // ATTACK する / しないが同じだったターン

    void add(const Record& r, const TurnInput& t) {
        Cmds a = parseCmds(r.real, t), b = parseCmds(r.mimic, t);
        turns++;
        atkReal += a.attackTargets.size();
        atkMimic += b.attackTargets.size();
        atkTurnSame += a.attackTargets.empty() == b.attackTargets.empty();
        {
            std::multiset<int> ta(a.attackTargets.begin(), a.attackTargets.end());
            for (int x : b.attackTargets) {
                auto it = ta.find(x);
                if (it != ta.end()) { atkCommon++; ta.erase(it); }
            }
        }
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

// agents 行の「(me, agent_id N」の N(無ければ -1)。提出したリーグごとに変わる(Gold の v4 は 6849502)
long long meAgentId(const std::string& path) {
    std::ifstream f(std::filesystem::u8path(path));
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("frame", 0) == 0) break;
        size_t k = line.find("(me, agent_id ");
        if (k != std::string::npos) return std::atoll(line.c_str() + k + 14);
    }
    return -1;
}

// リーグの推定: ATTACK が通っていれば 2(Silver)、却下されていれば 1(Bronze)
int detectLeague(const CgLog& log) {
    for (auto& f : log.frames)
        for (auto& s : f.summary) {
            if (s.find("not available in your league") != std::string::npos) return 1;
            if (s.find(" attacked ") != std::string::npos) return 2;
        }
    return 1;
}

// summary の「$p <word> N」を数える(word = surrounded / attacked / captured / spawned)
int countEvent(const std::vector<std::string>& summary, int p, const std::string& word) {
    int total = 0;
    std::string head = "$" + std::to_string(p) + " " + word + " ";
    for (auto& s : summary) {
        size_t k = s.find(head);
        if (k != std::string::npos) total += std::atoi(s.c_str() + k + head.size());
    }
    return total;
}

void printStats(const std::map<std::string, Stats>& by) {
    printf("| player | games | turns | SPAWN count same | SPAWN/turn real / mimic | owned tri agree | spawned tri match |"
           " MOVE/turn real / mimic | 1-unit MOVE real / mimic | unit step match | dest house match |"
           " ATTACK turn same | ATTACK/100 turns real / mimic | ATTACK target match |\n");
    printf("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|\n");
    for (auto& kv : by) {
        const Stats& s = kv.second;
        printf("| %s | %d | %d | %s | %s / %s | %s | %s | %s / %s | %s / %s | %s | %s | %s | %s / %s | %s |\n",
               kv.first.c_str(), s.games, s.turns, pct(s.spawnCountSame, s.turns).c_str(),
               num(s.spawnReal, s.turns).c_str(), num(s.spawnMimic, s.turns).c_str(),
               pct(s.ownedAgree, s.ownedTris).c_str(), pct(2.0 * s.spawnCommon, s.spawnReal + s.spawnMimic).c_str(),
               num(s.moveReal, s.turns).c_str(), num(s.moveMimic, s.turns).c_str(), pct(s.oneReal, s.allReal).c_str(),
               pct(s.oneMimic, s.allMimic).c_str(), pct(2.0 * s.unitsCommon, s.unitsReal + s.unitsMimic).c_str(),
               pct(2.0 * s.destCommon, s.destReal + s.destMimic).c_str(), pct(s.atkTurnSame, s.turns).c_str(),
               num(100.0 * s.atkReal, s.turns).c_str(), num(100.0 * s.atkMimic, s.turns).c_str(),
               pct(2.0 * s.atkCommon, s.atkReal + s.atkMimic).c_str());
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string bot;
    std::set<std::string> players;
    int minTurn = 1, maxTurn = 1 << 30;
    int leagueOverride = 0;
    long long sinceGame = 0;  // --since ID: game_id がこれ以上のログだけ
    long long untilGame = 0;  // --until ID: game_id がこれ以下のログだけ
    int onlyLeague = 0;       // --only-league N: 推定したリーグが N のログだけ
    bool trace = false;       // --trace: ターンごとの両者の数字(まね bot なしでも使える)
    bool traceAvg = false;    // --trace-avg: --trace の数字を、全試合のターンごとの平均で出す(試合ごとの表は出さない)
    // 平均用: ターン -> 項目ごとの合計。項目は TRACE_COLS の順
    static const char* TRACE_COLS[] = {"units top", "units me", "tris top", "tris me", "captured top", "captured me",
                                       "SPAWN top", "SPAWN me", "moved top", "ATTACK top", "ATTACK me", "killed by top ATTACK",
                                       "surrounded by top", "surrounded by me", "contact", "dist top"};
    const int NCOL = 16;
    std::map<int, std::vector<double>> avg;
    // 取得の中身(--trace-avg、ターン 6〜15): [0 = 上位, 1 = 相手] ごとに
    //   数 / 相手の三角形を奪った / 前にも自分が取った三角形(回転)/ 角にいる自分のユニット 0〜3 / 一番近い相手のユニットまでの距離 0,1,2,3+
    long capN[2] = {0, 0}, capSteal[2] = {0, 0}, capAgain[2] = {0, 0}, capOcc[2][4] = {}, capDist[2][4] = {};
    // ユニットの置き方(ターン 6〜15): [0 = 上位, 1 = 相手][相手と接していない / 接している][1体 / 2体 / 3体 / 4体以上の家にいるユニット数]
    long stackHist[2][2][4] = {};
    std::map<int, int> avgN;
    std::vector<int> splits;  // --split 5,15: ターンの区切りごとに表を分ける
    std::string topName;      // --top-name S: 名前(起動コマンド)に S を含む座席を上位として扱う
    int topSeat = -1;         // --top N: 上位プレイヤーの座席を指定(シミュレーターのログ用。名前は起動コマンド)
    long long agentFilter = 0;  // --agent N: 自分(me)の agent_id が N のログだけ
    std::string result;         // --result win|loss: 上位プレイヤーの側が勝った / 負けたログだけ(スコアで判定)
    std::string prefix;       // --prefix test_: ファイル名がこれで始まるログだけ(フォルダを渡したとき)
    FILE* dump = nullptr;     // --dump FILE: 持っている三角形 1つずつの行(調査用の CSV)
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
        } else if (a == "--min-turn" && i + 1 < argc) {
            minTurn = std::stoi(argv[++i]);
        } else if (a == "--league" && i + 1 < argc) {
            leagueOverride = std::stoi(argv[++i]);
        } else if (a == "--only-league" && i + 1 < argc) {
            onlyLeague = std::stoi(argv[++i]);
        } else if (a == "--since" && i + 1 < argc) {
            sinceGame = std::stoll(argv[++i]);
        } else if (a == "--until" && i + 1 < argc) {
            untilGame = std::stoll(argv[++i]);
        } else if (a == "--agent" && i + 1 < argc) {
            agentFilter = std::stoll(argv[++i]);
        } else if (a == "--result" && i + 1 < argc) {
            result = argv[++i];
        } else if (a == "--prefix" && i + 1 < argc) {
            prefix = argv[++i];
        } else if (a == "--top" && i + 1 < argc) {
            topSeat = std::stoi(argv[++i]);
        } else if (a == "--top-name" && i + 1 < argc) {
            topName = argv[++i];
        } else if (a == "--trace") {
            trace = true;
        } else if (a == "--trace-avg") {
            trace = traceAvg = true;
        } else if (a == "--split" && i + 1 < argc) {
            std::stringstream ss(argv[++i]);
            std::string p;
            while (std::getline(ss, p, ',')) splits.push_back(std::stoi(p));
        } else if (a == "--dump" && i + 1 < argc) {
            dump = fopen(argv[++i], "w");
            if (dump) fprintf(dump, "player,game,turn,owned,tris,my_units,op_units,occupied,occupied_after,real,mimic\n");
        } else
            paths.push_back(a);
    }
    if ((bot.empty() && !trace) || paths.empty()) {
        fprintf(stderr,
                "usage: mimic_compare --bot \"<command>\" [--players a,b] [--min-turn N] [--max-turn N] [--split 5,15]\n"
                "                     [--league N] [--only-league N] [--since GAME_ID] [--until GAME_ID] [--prefix P] [--top N] [--trace] <log or folder> ...\n");
        return 2;
    }
    std::vector<std::string> files;
    for (auto& p : paths) {
        namespace fs = std::filesystem;
        if (fs::is_directory(fs::u8path(p))) {
            std::vector<std::string> v;
            for (auto& e : fs::directory_iterator(fs::u8path(p)))
                if (e.is_regular_file() && e.path().extension() == ".log" &&
                    e.path().filename().u8string().rfind(prefix, 0) == 0)
                    v.push_back(e.path().u8string());
            std::sort(v.begin(), v.end());
            files.insert(files.end(), v.begin(), v.end());
        } else {
            files.push_back(p);
        }
    }
    // ターンの区切り: [minTurn, s1], [s1+1, s2], ..., [sk+1, maxTurn]。区切りがなければ1つ
    std::vector<std::pair<int, int>> ranges;
    {
        int lo = minTurn;
        for (int x : splits) {
            ranges.push_back({lo, x});
            lo = x + 1;
        }
        ranges.push_back({lo, maxTurn});
    }
    std::vector<std::map<std::string, Stats>> byRange(ranges.size());
    for (auto& path : files) {
        int top = 0;
        std::string name;
        if (topSeat < 0 && topName.empty() && !findTop(path, top, name)) continue;
        if (agentFilter > 0 && meAgentId(path) != agentFilter) continue;
        CgLog log;
        std::string error;
        if (!readCgLog(path, log, error)) {
            fprintf(stderr, "skip %s: %s\n", path.c_str(), error.c_str());
            continue;
        }
        if (!topName.empty()) {
            if (log.agentNames[0].find(topName) != std::string::npos) top = 0;
            else if (log.agentNames[1].find(topName) != std::string::npos) top = 1;
            else continue;
            name = log.agentNames[top];
        } else if (topSeat >= 0) {
            top = topSeat;
            name = log.agentNames[top];
        }
        if (!players.empty() && !players.count(name)) continue;
        if (sinceGame > 0 && std::atoll(log.gameId.c_str()) < sinceGame) continue;
        if (untilGame > 0 && std::atoll(log.gameId.c_str()) > untilGame) continue;
        if (!result.empty() && (log.scores[top] > log.scores[1 - top]) != (result == "win")) continue;
        int league = leagueOverride > 0 ? leagueOverride : detectLeague(log);
        if (onlyLeague > 0 && league != onlyLeague) continue;
        BotProcess proc(bot.empty() ? std::string("none") : bot, 0, 0);
        BotProcess* bp = bot.empty() ? nullptr : &proc;
        if (bp && !proc.start()) {
            fprintf(stderr, "cannot start %s\n", bot.c_str());
            return 1;
        }
        Game g;
        g.board.loadFromParams(log.nodes, log.edges, log.units);
        g.league = league;
        ShadowAgent a0(log, 0, top == 0 ? bp : nullptr), a1(log, 1, top == 1 ? bp : nullptr);
        g.agents[0] = &a0;
        g.agents[1] = &a1;
        g.run();
        if (bp) proc.stop();
        auto& recs = top == 0 ? a0.records : a1.records;
        auto& other = top == 0 ? a1.records : a0.records;
        if (trace) {
            // 入力のあるターンごとに、そのあとの summary(囲み・ATTACK・取得)をまとめる
            std::vector<std::vector<std::string>> sums;
            for (auto& tr : g.turns) {
                if (!tr.agents.empty()) sums.push_back({});
                if (!sums.empty()) sums.back().insert(sums.back().end(), tr.summary.begin(), tr.summary.end());
            }
            int me = 1 - top;
            if (!traceAvg) printf("== game %s league %d: top = %s (player %d)  scores %d - %d (top - me)\n", log.gameId.c_str(), league,
                   name.c_str(), top, log.scores[top], log.scores[me]);
            if (!traceAvg) printf("turn | units top/me | tris top/me (all) | houses top/me | captured top/me | SPAWN top/me |"
                   " MOVE top (1-unit) | ATTACK top/me (killed) | surrounded by top/me | contact\n");
            int n = 0, n2 = 0;
            std::vector<int> prevOwner;
            std::map<std::array<int, 3>, int> capturedBefore[2];
            for (size_t k = 0; k < recs.size(); k++) {
                TurnInput t = parseInput(recs[k].input, recs[k].first, n);
                if (!prevOwner.empty() && prevOwner.size() == t.triOwner.size()) {
                    for (size_t i = 0; i < t.triOwner.size(); i++) {
                        int o = t.triOwner[i];
                        if (o < 0 || o == prevOwner[i]) continue;
                        int side = o;  // 0 = 上位, 1 = 相手
                        const auto& c = t.triC[i];
                        bool inRange = (int)k >= 6 && (int)k <= 15;  // ターン k の終わりに取った
                        if (inRange) {
                            const auto& own = side == 0 ? t.mu : t.ou;
                            const auto& opp = side == 0 ? t.ou : t.mu;
                            capN[side]++;
                            capSteal[side] += prevOwner[i] == 1 - side;
                            capAgain[side] += capturedBefore[side][c] > 0;
                            capOcc[side][(own[c[0]] > 0) + (own[c[1]] > 0) + (own[c[2]] > 0)]++;
                            int d = 1 << 29;
                            for (int x : c)
                                for (int h = 0; h < t.n; h++)
                                    if (opp[h] > 0) d = std::min(d, t.dist[x][h]);
                            capDist[side][std::min(d, 3)]++;
                        }
                        capturedBefore[side][c]++;
                    }
                }
                prevOwner = t.triOwner;
                if ((int)k + 1 >= 6 && (int)k + 1 <= 15) {
                    // 家ごとのユニット数(ターン開始時)。相手と接している家 / いない家に分けて [side][contact][1,2,3,4+]
                    for (int side = 0; side < 2; side++) {
                        const auto& own = side == 0 ? t.mu : t.ou;
                        const auto& opp = side == 0 ? t.ou : t.mu;
                        for (int h = 0; h < t.n; h++) {
                            if (own[h] == 0) continue;
                            bool c = opp[h] > 0;
                            for (int v : t.adj[h]) c = c || opp[v] > 0;
                            stackHist[side][c][std::min(own[h], 4) - 1] += own[h];
                        }
                    }
                }
                Cmds a = parseCmds(recs[k].real, t);
                Cmds b;
                if (k < other.size()) {
                    TurnInput t2 = parseInput(other[k].input, other[k].first, n2);
                    b = parseCmds(other[k].real, t2);
                }
                int mu = 0, ou = 0, hm = 0, ho = 0, contact = 0;
                for (int h = 0; h < t.n; h++) {
                    mu += t.mu[h];
                    ou += t.ou[h];
                    int o = t.ownerOf(h);
                    hm += o == 0;
                    ho += o == 1;
                    // 接している家: 上位のユニットがいて、その家か隣の家に相手のユニットがいる
                    if (t.mu[h] > 0) {
                        bool c = t.ou[h] > 0;
                        for (int v : t.adj[h]) c = c || t.ou[v] > 0;
                        contact += c;
                    }
                }
                int one = 0, moved = 0, maxStack = 0, nearSum = 0, toward = 0, away = 0;
                for (int x : a.moveAmounts) one += x == 1;
                for (auto& st : a.steps) {
                    moved += st.second;
                    // 相手のユニットに近づく / 遠ざかる 1歩
                    int d0 = 1 << 29, d1 = 1 << 29;
                    for (int h = 0; h < t.n; h++)
                        if (t.ou[h] > 0) {
                            d0 = std::min(d0, t.dist[st.first.first][h]);
                            d1 = std::min(d1, t.dist[st.first.second][h]);
                        }
                    if (d1 < d0) toward += st.second;
                    else if (d1 > d0) away += st.second;
                }
                for (int h = 0; h < t.n; h++) {
                    maxStack = std::max(maxStack, t.mu[h]);
                    if (t.mu[h] == 0) continue;
                    int d = 1 << 29;
                    for (int g2 = 0; g2 < t.n; g2++)
                        if (t.ou[g2] > 0) d = std::min(d, t.dist[h][g2]);
                    if (d < (1 << 29)) nearSum += d * t.mu[h];
                }
                static const std::vector<std::string> none;
                const auto& sm = k < sums.size() ? sums[k] : none;
                if (traceAvg) {
                    double v[] = {(double)mu, (double)ou, (double)t.myTris, (double)t.opTris,
                                  (double)countEvent(sm, top, "captured"), (double)countEvent(sm, me, "captured"),
                                  (double)a.spawns.size(), (double)b.spawns.size(), (double)moved,
                                  (double)a.attackTargets.size(), (double)b.attackTargets.size(),
                                  (double)countEvent(sm, top, "attacked"), (double)countEvent(sm, top, "surrounded"),
                                  (double)countEvent(sm, me, "surrounded"), (double)contact,
                                  mu > 0 ? (double)nearSum / mu : 0.0};
                    auto& acc = avg[(int)k + 1];
                    acc.resize(NCOL, 0.0);
                    for (int c = 0; c < NCOL; c++) acc[c] += v[c];
                    avgN[(int)k + 1]++;
                    if ((int)k + 1 >= maxTurn) break;
                    continue;
                }
                printf("%3zu | %3d / %3d | %2d / %2d (%d) | %2d / %2d | %d / %d | %2zu / %2zu | %2zu (%d) | %zu / %zu (%d / %d) |"
                       " %d / %d | %d | moved %d (to %d / away %d) | stack %d | dist %.1f\n",
                       k + 1, mu, ou, t.myTris, t.opTris, t.triCount, hm, ho, countEvent(sm, top, "captured"),
                       countEvent(sm, me, "captured"), a.spawns.size(), b.spawns.size(), a.moveAmounts.size(), one,
                       a.attackTargets.size(), b.attackTargets.size(), countEvent(sm, top, "attacked"),
                       countEvent(sm, me, "attacked"), countEvent(sm, top, "surrounded"), countEvent(sm, me, "surrounded"),
                       contact, moved, toward, away, maxStack, mu > 0 ? (double)nearSum / mu : 0.0);
                if ((int)k + 1 >= maxTurn) break;
            }
            if (!bp) continue;
        }
        for (size_t ri = 0; ri < ranges.size(); ri++) {
            byRange[ri][name].games++;
            byRange[ri]["(all)"].games++;
        }
        int turn = 0, n = 0;
        for (auto& r : recs) {
            ++turn;
            TurnInput t = parseInput(r.input, r.first, n);  // 1ターン目は家の数を読むので、範囲外でも読む
            if (turn > maxTurn) break;
            if (turn < minTurn) continue;
            size_t ri = 0;
            while (ri + 1 < ranges.size() && turn > ranges[ri].second) ri++;
            byRange[ri][name].add(r, t);
            byRange[ri]["(all)"].add(r, t);
            if (dump) {
                Cmds a = parseCmds(r.real, t), b = parseCmds(r.mimic, t);
                int mu = 0, ou = 0;
                for (int h = 0; h < t.n; h++) {
                    mu += t.mu[h];
                    ou += t.ou[h];
                }
                std::vector<int> after = t.mu;  // 本物の MOVE のあと
                for (auto& st : a.steps) {
                    after[st.first.first] -= st.second;
                    after[st.first.second] += st.second;
                }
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
    if (traceAvg) {
        // 試合が終わったターンは、それ以降の平均に入らない(続いている試合だけの平均)
        printf("turn | games");
        for (int c = 0; c < NCOL; c++) printf(" | %s", TRACE_COLS[c]);
        printf("\n");
        for (auto& kv : avg) {
            printf("%3d | %2d", kv.first, avgN[kv.first]);
            for (int c = 0; c < NCOL; c++) printf(" | %.1f", kv.second[c] / avgN[kv.first]);
            printf("\n");
        }
        printf("\ncaptures in turns 6-15 | count | stolen | again (rotation) | own units on corners 0/1/2/3 |"
               " nearest enemy unit 0/1/2/3+\n");
        for (int side = 0; side < 2; side++) {
            double N = capN[side] > 0 ? (double)capN[side] : 1.0;
            printf("%s | %ld | %.0f%% | %.0f%% | %.0f%% / %.0f%% / %.0f%% / %.0f%% | %.0f%% / %.0f%% / %.0f%% / %.0f%%\n",
                   side == 0 ? "top" : "me", capN[side], 100 * capSteal[side] / N, 100 * capAgain[side] / N,
                   100 * capOcc[side][0] / N, 100 * capOcc[side][1] / N, 100 * capOcc[side][2] / N,
                   100 * capOcc[side][3] / N, 100 * capDist[side][0] / N, 100 * capDist[side][1] / N,
                   100 * capDist[side][2] / N, 100 * capDist[side][3] / N);
        }
        printf("\nunits in turns 6-15 by house size 1/2/3/4+ | not in contact | in contact (enemy on or next to the house)\n");
        for (int side = 0; side < 2; side++) {
            printf("%s", side == 0 ? "top" : "me");
            for (int c = 0; c < 2; c++) {
                double N = 0;
                for (int k = 0; k < 4; k++) N += stackHist[side][c][k];
                if (N == 0) N = 1;
                printf(" | %.0f units: %.0f%% / %.0f%% / %.0f%% / %.0f%%", N, 100 * stackHist[side][c][0] / N,
                       100 * stackHist[side][c][1] / N, 100 * stackHist[side][c][2] / N, 100 * stackHist[side][c][3] / N);
            }
            printf("\n");
        }
    }
    if (bot.empty()) return 0;
    printf("bot: %s\n", bot.c_str());
    for (size_t ri = 0; ri < ranges.size(); ri++) {
        if (ranges.size() > 1 || minTurn > 1 || maxTurn < (1 << 30)) {
            if (ranges[ri].second >= (1 << 30))
                printf("\nturns %d-\n", ranges[ri].first);
            else
                printf("\nturns %d-%d\n", ranges[ri].first, ranges[ri].second);
        }
        printStats(byRange[ri]);
    }
    return 0;
}
