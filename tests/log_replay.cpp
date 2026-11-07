// ゲームのログ(CodinGame のテストゲーム・ランキング戦、またはシミュレーターの --log / --log-dir)を、
// シミュレーターのエンジンで最初から再生し、各ターンの盤面と両者の手を 1ターン 1プレイヤー 1行の CSV にする。
// 集計は tests/log_stats.py が行う(このプログラムは直接使わなくてよい)。
//
// ビルド: シミュレーターのソースを #include でまとめてビルドする(シミュレーターは変更しない)。
//   tests/simlib.py の build_tool("log_replay", "tests/log_replay.cpp") が WSL でビルドする
// 使い方:
//   log_replay [--league N] [--shadow "CMD" --shadow-player P] <ログ or フォルダ> ... > out.csv
//   --league N        リーグを指定(既定: sim replay と同じくログから推定)
//   --boards          各ターン開始時の盤面(家ごとのユニット 自分/相手、三角形の持ち主)と両者の手を標準エラーに出す
//   --dump FILE       各ターン開始時の盤面を 1ターン1行の JSON にして FILE に書く(tests/board_study.py が使う)。
//                     file, game, league, turn, end_turn, result(プレイヤー 0 から見た win / loss / draw)、
//                     units([自分0, 相手1] の家ごと)、nb(家ごとの隣)、tri([a, b, c, owner, can0, can1])、score
//   --shadow CMD      各ターン、プレイヤー P(既定: 自分の側。無ければ 0)と同じ入力を bot CMD にも渡して応答時間を測る
//                     (bot の手は盤面に反映しない)。列 shadow_ms に入る
//   --shadow-stderr FILE  shadow の bot の標準エラーを FILE に書く(1行ずつ「ログのファイル名<TAB>ターン<TAB>行」。
//                     bot が出力の後に書いた行は次のターンの分に入ることがある。tests/timing.py が使う)
//
// 盤面は各ターンの入力を渡す直前(= ターン開始時)のもの。事件(captured / surrounded / spawned / attacked / エラー)は、
// そのターンの手を処理してから次のターンの入力までに summary に出たもの(ターン 0 = 最初の入力の前)。

#define NOMINMAX
#include "../simulator/src/cglog.cpp"
#include "../simulator/src/engine.cpp"
#include "../simulator/src/process.cpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

using namespace sim;

namespace {

struct Snapshot {
    std::vector<std::array<int, 2>> units;    // 家ごと
    std::vector<int> owner;                    // 三角形ごと
    std::vector<std::array<int, 3>> corners;
    std::vector<std::array<int, 2>> canCap;   // 三角形ごと(プレイヤー 0 / 1 が取れるか)
    std::vector<std::vector<int>> nb;          // 家ごとの隣の家(道は ADD_PATH・REMOVE_PATH で変わる)
    int score[2] = {0, 0};
};

Snapshot snap(const Board& b) {
    Snapshot s;
    for (auto& n : b.nodes) s.units.push_back({n.units[0], n.units[1]});
    for (auto& t : b.triangles) {
        s.owner.push_back(t->owner);
        s.corners.push_back({t->n1, t->n2, t->n3});
        s.canCap.push_back({t->canCapture[0] ? 1 : 0, t->canCapture[1] ? 1 : 0});
    }
    for (auto& n : b.nodes) s.nb.push_back(n.nb);
    s.score[0] = b.score[0];
    s.score[1] = b.score[1];
    return s;
}

struct Turn {
    Snapshot s;
    std::string cmd[2];
    bool asked[2] = {false, false};
    double shadowMs = -1;
    std::string shadowErr;
};

// ログの手を返す。ターン開始時の盤面を記録し、shadow の bot があれば同じ入力を渡して時間を測る
class LogAgent : public Agent {
public:
    LogAgent(const CgLog& log, int index, Game& g, std::vector<Turn>& turns, BotProcess* shadow)
        : log_(log), index_(index), g_(g), turns_(turns), shadow_(shadow) {}
    bool play(int frame, const std::string& input, bool firstTurn, std::string& out, std::string&, double& ms) override {
        ms = 0;
        const LogFrame* f = log_.frame(frame);
        if (!f) return false;
        out = f->stdoutLine;
        if ((int)turns_.size() < g_.inputTurns) {
            turns_.push_back({});
            turns_.back().s = snap(g_.board);
        }
        Turn& t = turns_.back();
        t.cmd[index_] = out;
        t.asked[index_] = true;
        if (shadow_ && !shadowDead_) {
            std::string so, se;
            double sms = 0;
            if (!shadow_->play(frame, input, firstTurn, so, se, sms)) shadowDead_ = true;
            else {
                t.shadowMs = sms;
                t.shadowErr += se;
            }
        }
        return true;
    }

private:
    const CgLog& log_;
    int index_;
    Game& g_;
    std::vector<Turn>& turns_;
    BotProcess* shadow_;
    bool shadowDead_ = false;
};

struct Agents {
    std::string line[2];  // agents 行の名前の後ろ全部(「(me, agent_id -1)」など)
};

Agents readAgents(const std::string& path) {
    Agents a;
    std::ifstream f(std::filesystem::u8path(path));
    std::string line;
    bool in = false;
    while (std::getline(f, line)) {
        if (line.rfind("agents:", 0) == 0) { in = true; continue; }
        if (!in) continue;
        if (line.rfind("frame", 0) == 0) break;
        std::istringstream ls(line);
        int k;
        if (ls >> k && k >= 0 && k < 2) a.line[k] = line;
    }
    return a;
}

int detectLeague(const CgLog& log) {  // simulator/src/main.cpp と同じ
    bool advanced = false, attack = false;
    for (auto& f : log.frames) {
        std::string up = f.stdoutLine;
        for (auto& c : up) c = (char)toupper((unsigned char)c);
        if (up.find("ADD_PATH") != std::string::npos || up.find("REMOVE_PATH") != std::string::npos) advanced = true;
        if (up.find("ATTACK") != std::string::npos) attack = true;
        for (auto& s : f.summary) {
            if (s.find("not available in your league: ATTACK") != std::string::npos ||
                s.find("not available in your league: attack") != std::string::npos)
                return 1;
            if (s.find("not available in your league") != std::string::npos) return 2;
        }
    }
    return advanced ? 3 : attack ? 3 : 1;
}

struct CmdStats {
    int moves = 0, moveUnits = 0, move1 = 0, spawns = 0, attacks = 0, paths = 0, adds = 0, removes = 0, other = 0;
};

CmdStats parseCmds(const std::string& line) {
    CmdStats c;
    std::stringstream ss(line);
    std::string part;
    while (std::getline(ss, part, ';')) {
        std::istringstream ps(part);
        std::string op;
        if (!(ps >> op)) continue;
        for (auto& ch : op) ch = (char)toupper((unsigned char)ch);
        if (op == "MOVE") {
            int a, b, k;
            c.moves++;
            if (ps >> a >> b >> k) {
                c.moveUnits += k;
                c.move1 += k == 1;
            }
        } else if (op == "SPAWN") c.spawns++;
        else if (op == "ATTACK") c.attacks++;
        else if (op == "ADD_PATH") { c.paths++; c.adds++; }
        else if (op == "REMOVE_PATH") { c.paths++; c.removes++; }
        else if (op != "WAIT" && op != "MSG") c.other++;
    }
    return c;
}

std::string csvq(std::string s) {
    std::string o = "\"";
    for (char ch : s) {
        if (ch == '"') o += "\"\"";
        else o += ch;
    }
    return o + "\"";
}

}  // namespace

int main(int argc, char** argv) {
    std::string shadowCmd;
    int shadowPlayer = -1, leagueOpt = 0;
    bool boards = false;
    std::string dumpPath, shadowErrPath;
    std::vector<std::string> paths;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--shadow" && i + 1 < argc) shadowCmd = argv[++i];
        else if (a == "--shadow-player" && i + 1 < argc) shadowPlayer = std::stoi(argv[++i]);
        else if (a == "--league" && i + 1 < argc) leagueOpt = std::stoi(argv[++i]);
        else if (a == "--boards") boards = true;
        else if (a == "--dump" && i + 1 < argc) dumpPath = argv[++i];
        else if (a == "--shadow-stderr" && i + 1 < argc) shadowErrPath = argv[++i];
        else paths.push_back(a);
    }
    if (paths.empty()) {
        fprintf(stderr, "usage: log_replay [--league N] [--shadow CMD --shadow-player P [--shadow-stderr FILE]] <log or folder> ...\n");
        return 2;
    }
    std::vector<std::string> files;
    namespace fs = std::filesystem;
    for (auto& p : paths) {
        if (fs::is_directory(fs::u8path(p))) {
            std::vector<std::string> v;
            for (auto& e : fs::directory_iterator(fs::u8path(p)))
                if (e.is_regular_file() && (e.path().extension() == ".log" || e.path().extension() == ".json"))
                    v.push_back(e.path().u8string());
            std::sort(v.begin(), v.end());
            files.insert(files.end(), v.begin(), v.end());
        } else {
            files.push_back(p);
        }
    }
    printf("file,game,league,player,name,me,opp_name,final_score,final_opp_score,result,end_turn,turn,"
           "units,opp_units,houses,max_stack,owned,opp_owned,triangles,score,"
           "moves,move_units,move1,spawns,attacks,paths,add_paths,remove_paths,other_cmds,"
           "captured,spawned,lost,killed,attacked_units,errors,"
           "new_owned,new_corner3,new_corner2,new_corner01,shadow_ms\n");
    int okFiles = 0;
    FILE* dump = dumpPath.empty() ? nullptr : fopen(dumpPath.c_str(), "w");
    FILE* shadowErr = shadowErrPath.empty() ? nullptr : fopen(shadowErrPath.c_str(), "w");
    for (auto& path : files) {
        CgLog log;
        std::string error;
        if (!readCgLog(path, log, error)) {
            fprintf(stderr, "skip %s: %s\n", path.c_str(), error.c_str());
            continue;
        }
        Agents ag = readAgents(path);
        int me = -1;
        for (int p = 0; p < 2; p++)
            if (ag.line[p].find("(me") != std::string::npos) me = p;
        std::unique_ptr<BotProcess> shadow;
        int sp = shadowPlayer >= 0 ? shadowPlayer : (me >= 0 ? me : 0);
        if (!shadowCmd.empty()) {
            shadow.reset(new BotProcess(shadowCmd, 0, 0));
            if (!shadow->start()) {
                fprintf(stderr, "cannot start %s\n", shadowCmd.c_str());
                return 1;
            }
        }
        Game g;
        g.board.loadFromParams(log.nodes, log.edges, log.units);
        g.league = leagueOpt ? leagueOpt : detectLeague(log);
        std::vector<Turn> turns;
        LogAgent a0(log, 0, g, turns, sp == 0 ? shadow.get() : nullptr);
        LogAgent a1(log, 1, g, turns, sp == 1 ? shadow.get() : nullptr);
        g.agents[0] = &a0;
        g.agents[1] = &a1;
        g.run();
        if (shadow) shadow->stop();
        if (shadowErr) {
            std::string fname = std::filesystem::u8path(path).filename().u8string();
            // 1 行が 2 ターンの読み取りに分かれることがあるので、全部をつないでから行に分ける(ターンは行の始まりの所)
            std::string all;
            std::vector<std::pair<size_t, int>> starts;  // (all の中の位置, ターン)
            for (size_t t = 0; t < turns.size(); t++) {
                starts.push_back({all.size(), (int)t + 1});
                all += turns[t].shadowErr;
            }
            size_t pos = 0, si = 0;
            while (pos < all.size()) {
                size_t e = all.find('\n', pos);
                if (e == std::string::npos) e = all.size();
                while (si + 1 < starts.size() && starts[si + 1].first <= pos) si++;
                fprintf(shadowErr, "%s\t%d\t%s\n", fname.c_str(), starts.empty() ? 0 : starts[si].second,
                        all.substr(pos, e - pos).c_str());
                pos = e + 1;
            }
        }
        Snapshot last = snap(g.board);
        int fs0 = log.hasScores ? log.scores[0] : g.board.score[0];
        int fs1 = log.hasScores ? log.scores[1] : g.board.score[1];
        if (log.hasScores && (fs0 != g.board.score[0] || fs1 != g.board.score[1]))
            fprintf(stderr, "warn %s: replayed scores %d %d differ from the log %d %d\n", path.c_str(),
                    g.board.score[0], g.board.score[1], fs0, fs1);

        // summary を「ターン」に振り分ける: 入力のあった記録 t から次の入力の記録の前まで
        int nt = (int)turns.size();
        std::vector<std::array<std::array<int, 6>, 2>> ev(nt + 1);  // captured, spawned, lost, killed, attacked, errors
        for (auto& e : ev) for (auto& x : e) x.fill(0);
        int cur = 0;
        std::regex re(R"(^\$(\d) (captured|surrounded|spawned|attacked) (\d+) )");
        std::regex reErr(R"(^\$(\d): )");
        for (auto& rec : g.turns) {
            if (!rec.agents.empty()) cur = std::min(cur + 1, nt);
            for (auto& s : rec.summary) {
                std::smatch m;
                if (std::regex_search(s, m, re)) {
                    int p = std::stoi(m[1]), k = std::stoi(m[3]);
                    std::string w = m[2];
                    if (w == "captured") ev[cur][p][0] += k;
                    else if (w == "spawned") ev[cur][p][1] += k;
                    else if (w == "surrounded") { ev[cur][1 - p][2] += k; ev[cur][p][3] += k; }
                    else if (w == "attacked") ev[cur][p][4] += k;
                } else if (std::regex_search(s, m, reErr)) {
                    ev[cur][std::stoi(m[1])][5]++;
                }
            }
        }
        std::string fname = fs::u8path(path).filename().u8string();
        int endTurn = nt;
        if (boards)
            for (int t = 0; t < nt; t++) {
                const Snapshot& s = turns[t].s;
                std::string line = "board " + fname + " T" + std::to_string(t + 1) + " score " +
                                   std::to_string(s.score[0]) + "-" + std::to_string(s.score[1]) + " units";
                for (size_t h = 0; h < s.units.size(); h++)
                    if (s.units[h][0] || s.units[h][1])
                        line += " " + std::to_string(h) + ":" + std::to_string(s.units[h][0]) + "/" +
                                std::to_string(s.units[h][1]);
                for (int p = 0; p < 2; p++) {
                    line += " | tri" + std::to_string(p);
                    for (size_t k = 0; k < s.owner.size(); k++)
                        if (s.owner[k] == p)
                            line += " " + std::to_string(s.corners[k][0]) + "-" + std::to_string(s.corners[k][1]) + "-" +
                                    std::to_string(s.corners[k][2]);
                }
                fprintf(stderr, "%s\n  cmd0: %s\n  cmd1: %s\n", line.c_str(), turns[t].cmd[0].c_str(),
                        turns[t].cmd[1].c_str());
            }
        if (dump)
            for (int t = 0; t < nt; t++) {
                const Snapshot& s = turns[t].s;
                std::string res = fs0 > fs1 ? "win" : fs0 < fs1 ? "loss" : "draw";
                std::string j = "{\"file\":" + csvq(fname) + ",\"game\":" + csvq(log.gameId) + ",\"league\":" +
                                std::to_string(g.league) + ",\"me\":" + std::to_string(me) + ",\"turn\":" +
                                std::to_string(t + 1) + ",\"end_turn\":" + std::to_string(nt) + ",\"result\":\"" + res +
                                "\",\"score\":[" + std::to_string(s.score[0]) + "," + std::to_string(s.score[1]) +
                                "],\"units\":[";
                for (size_t h = 0; h < s.units.size(); h++)
                    j += (h ? ",[" : "[") + std::to_string(s.units[h][0]) + "," + std::to_string(s.units[h][1]) + "]";
                j += "],\"nb\":[";
                for (size_t h = 0; h < s.nb.size(); h++) {
                    j += h ? ",[" : "[";
                    for (size_t k = 0; k < s.nb[h].size(); k++) j += (k ? "," : "") + std::to_string(s.nb[h][k]);
                    j += "]";
                }
                j += "],\"tri\":[";
                for (size_t k = 0; k < s.owner.size(); k++)
                    j += std::string(k ? ",[" : "[") + std::to_string(s.corners[k][0]) + "," + std::to_string(s.corners[k][1]) +
                         "," + std::to_string(s.corners[k][2]) + "," + std::to_string(s.owner[k]) + "," +
                         std::to_string(s.canCap[k][0]) + "," + std::to_string(s.canCap[k][1]) + "]";
                j += "]}";
                fprintf(dump, "%s\n", j.c_str());
            }
        for (int t = 0; t < nt; t++) {
            const Snapshot& s = turns[t].s;
            const Snapshot& nx = t + 1 < nt ? turns[t + 1].s : last;
            for (int p = 0; p < 2; p++) {
                int q = 1 - p;
                int units = 0, opp = 0, houses = 0, maxStack = 0, owned = 0, oppOwned = 0;
                for (auto& u : s.units) {
                    units += u[p];
                    opp += u[q];
                    houses += u[p] > 0;
                    maxStack = std::max(maxStack, u[p]);
                }
                for (int o : s.owner) { owned += o == p; oppOwned += o == q; }
                int newOwned = 0, c3 = 0, c2 = 0, c01 = 0;
                for (size_t k = 0; k < nx.owner.size() && k < s.owner.size(); k++) {
                    if (nx.owner[k] != p || s.owner[k] == p) continue;
                    newOwned++;
                    int c = 0;
                    for (int v : nx.corners[k]) c += nx.units[v][p] > 0;
                    if (c == 3) c3++;
                    else if (c == 2) c2++;
                    else c01++;
                }
                CmdStats cs = parseCmds(turns[t].cmd[p]);
                auto& e = ev[t + 1][p];
                int e0[6] = {0, 0, 0, 0, 0, 0};
                if (t == 0)
                    for (int k = 0; k < 6; k++) e0[k] = ev[0][p][k];  // 最初の入力の前の事件はターン 1 に入れる
                int fsP = p == 0 ? fs0 : fs1, fsQ = p == 0 ? fs1 : fs0;
                const char* result = fsP > fsQ ? "win" : fsP < fsQ ? "loss" : "draw";
                std::istringstream nl(ag.line[p]), ol(ag.line[q]);
                int dummy;
                std::string name, oname;
                nl >> dummy >> name;
                ol >> dummy >> oname;
                printf("%s,%s,%d,%d,%s,%d,%s,%d,%d,%s,%d,%d,", csvq(fname).c_str(), csvq(log.gameId).c_str(), g.league,
                       p, csvq(name).c_str(), me == p ? 1 : 0, csvq(oname).c_str(), fsP, fsQ, result, endTurn, t + 1);
                printf("%d,%d,%d,%d,%d,%d,%d,%d,", units, opp, houses, maxStack, owned, oppOwned, (int)s.owner.size(),
                       s.score[p]);
                printf("%d,%d,%d,%d,%d,%d,%d,%d,%d,", cs.moves, cs.moveUnits, cs.move1, cs.spawns, cs.attacks, cs.paths,
                       cs.adds, cs.removes, cs.other);
                printf("%d,%d,%d,%d,%d,%d,", e[0] + e0[0], e[1] + e0[1], e[2] + e0[2], e[3] + e0[3], e[4] + e0[4],
                       e[5] + e0[5]);
                printf("%d,%d,%d,%d,", newOwned, c3, c2, c01);
                if (p == sp && turns[t].shadowMs >= 0) printf("%.1f\n", turns[t].shadowMs);
                else printf("\n");
            }
        }
        okFiles++;
    }
    if (dump) fclose(dump);
    if (shadowErr) fclose(shadowErr);
    fprintf(stderr, "log_replay: %d / %d logs\n", okFiles, (int)files.size());
    return okFiles ? 0 : 1;
}
