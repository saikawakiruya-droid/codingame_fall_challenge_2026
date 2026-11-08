// 囲みで失ったユニットの診断(v10)。ゲームのログ(CodinGame のランキング戦・テストゲーム、シミュレーターのログ)を
// シミュレーターのエンジンで再生し、「自分」のユニットが囲まれて消えたターンごとに、そのターンの盤面で bot の予測を作り直して、
// 予測にその危険が見えていたかを調べる。集計は tests/surround_study.py が行う(このプログラムは直接使わなくてよい)。
//
// ビルド: シミュレーターのソースと bot のソース(fc_bot.cpp という名前で -I のフォルダに置く)を #include する。
//   tests/surround_study.py が WSL でビルドする。bot のソースは namespace fcbot の中に入れ、main は fcbot_main に名前を変える
//   (bot のソースは変更しない)
// 使い方:
//   surround_diag [--player P] [--scale S] [--league N] <ログ> ... > out.csv
//   --player P   「自分」の席(既定: ログの agents 行の「me」。無ければ 0)
//   --scale S    予測を作る時の bot の TIME_SCALE(既定 12 = CodinGame 相当の計算量。tests/evaluate.py --cg-compute と同じ)
//
// 1 行 = 自分のユニットが囲まれて消えた家 1 つ(そのターンのその家)。列:
//   file, turn, me, result(自分から見た win / loss / draw), end_turn, house, lost(消えた数), cls(下の分類), sub(補足),
//   pred_w(その家が囲まれる予測の盤面の重みの合計。予測の重みは WP0・WP1 = 30 ずつ), stays(相手が動かない盤面でも囲まれるか),
//   sur(W_SUR が数えるか = 相手がこのターンに実際に囲めるか、ホールの条件), escape(そのユニットに、実際の相手の手に対して
//   生き残る 1 歩があったか), replay_lost(同じ盤面で bot が選び直した手が、実際の相手の手で失うユニット), my_units, op_units,
//   op_spawn_need(相手の SPAWN 無しなら囲まれないか), op_attack_need(相手の ATTACK 無しなら囲まれないか)
// 分類:
//   c  = 逃げ道なし(その家に来たどのユニットにも、実際の相手の手に対して生き残る 1 歩が無い)
//   a1 = 予測の盤面(または相手が動かない盤面)で、その家が囲まれると見えていた(W_LOSS が付いていた)のに入った・残った
//   a2 = 予測では囲まれないが、W_SUR(相手が実際に囲める)は数えていた(1 点 / 体だけ)
//   b  = どれにも見えていなかった(相手の予測の外の手)
// sub(b のとき): spawn = 相手の SPAWN が無ければ囲まれない、attack = 相手の ATTACK が無ければ囲まれない、move = 相手の動きだけで囲んだ

#define NOMINMAX
#include "../simulator/src/cglog.cpp"
#include "../simulator/src/engine.cpp"
#include "../simulator/src/process.cpp"

#include <bits/stdc++.h>
#include <filesystem>

namespace fcbot {
#define main fcbot_main
#include <fc_bot.cpp>
#undef main
}  // namespace fcbot

namespace {

// 三角形を別のオブジェクトにした盤面のコピー(タスクが三角形を書き換えるので)
sim::Board deepCopy(const sim::Board& b) {
    sim::Board c = b;
    for (auto& t : c.triangles) t = std::make_shared<sim::Triangle>(*t);
    c.gameSummary = nullptr;
    c.errors[0].clear();
    c.errors[1].clear();
    return c;
}

struct Outcome {
    std::vector<std::array<int, 2>> moved;  // ATTACK・MOVE・SPAWN・道の後(囲みの判定の前)
    std::vector<std::array<int, 2>> after;  // 囲みの判定・三角形の取得の後
};

// ターン開始時の盤面 b0 から、両者の手でターンを 1 つ進める(sim の Game::gameTurn と同じ順)
Outcome simulate(const sim::Board& b0, const std::string& c0, const std::string& c1, int league) {
    sim::Board b = deepCopy(b0);
    std::vector<std::string> summ;
    b.gameSummary = &summ;
    sim::TaskManager tm;
    tm.parseTasks(b, 0, c0, league);
    tm.parseTasks(b, 1, c1, league);
    b.popErrors(0);
    b.popErrors(1);
    if (tm.hasDebug(b)) tm.popTasks(b);
    int guard = 0;
    do {
        b.applyActions(tm);
    } while (tm.hasTasks(b) && ++guard < 100);
    Outcome o;
    for (auto& n : b.nodes) o.moved.push_back({n.units[0], n.units[1]});
    guard = 0;
    while (b.finalizeTurn(true) && ++guard < 100) {
    }
    for (auto& n : b.nodes) o.after.push_back({n.units[0], n.units[1]});
    return o;
}

// 手の中から、ある種類のコマンドを除く
std::string strip(const std::string& line, const std::string& word) {
    std::stringstream ss(line);
    std::string part, out;
    while (std::getline(ss, part, ';')) {
        std::istringstream ps(part);
        std::string op;
        ps >> op;
        for (auto& ch : op) ch = (char)toupper((unsigned char)ch);
        if (op == word) continue;
        out += (out.empty() ? "" : ";") + part;
    }
    return out.empty() ? "WAIT" : out;
}

// 盤面 my / op(家ごとのユニット)で、家 h の自分のユニットが囲まれるか(審判の surroundNodes と同じ)
bool dies(const std::vector<std::vector<int>>& nb, const std::vector<int>& my, const std::vector<int>& op, int h) {
    if (my[h] <= 0 || nb[h].empty()) return false;
    for (int v : nb[h])
        if (!(op[v] > my[v])) return false;
    return true;
}

// ホールの条件の余り: 家 h の隣それぞれに「自分の数 + 1」体の相手が要る時、隣の集合 S ごとの
// (S に届く相手のユニット + S に出せる SPAWN − S に要る数)の最小(負なら、このターンには囲めない)。
// 相手のユニットは今いる家かその隣で終われ、相手の三角形はそれぞれ角に 1 体 SPAWN できる(bot の surroundable と同じ数え方)
int hallSlack(const std::vector<std::vector<int>>& nb, const std::vector<int>& my, const std::vector<int>& op,
              const std::vector<int>& spawnOp, int h, bool withSpawn) {
    int k = nb[h].size();
    if (k == 0 || k > 12) return -99;
    int best = 1 << 20;
    for (int m = 1; m < (1 << k); m++) {
        std::set<int> src;
        int need = 0, sp = 0;
        for (int i = 0; i < k; i++)
            if (m >> i & 1) {
                int v = nb[h][i];
                need += my[v] + 1;
                if (withSpawn) sp += spawnOp[v];
                if (op[v] > 0) src.insert(v);
                for (int w : nb[v])
                    if (op[w] > 0) src.insert(w);
            }
        int sum = sp;
        for (int w : src) sum += op[w];
        best = std::min(best, sum - need);
    }
    return best;
}

struct Turn {
    sim::Board board;
    std::string cmd[2];
};

class LogAgent : public sim::Agent {
public:
    LogAgent(const sim::CgLog& log, int index, sim::Game& g, std::vector<Turn>& turns)
        : log_(log), index_(index), g_(g), turns_(turns) {}
    bool play(int frame, const std::string&, bool, std::string& out, std::string&, double& ms) override {
        ms = 0;
        const sim::LogFrame* f = log_.frame(frame);
        if (!f) return false;
        out = f->stdoutLine;
        if ((int)turns_.size() < g_.inputTurns) {
            turns_.push_back({});
            turns_.back().board = deepCopy(g_.board);
        }
        turns_.back().cmd[index_] = out;
        return true;
    }

private:
    const sim::CgLog& log_;
    int index_;
    sim::Game& g_;
    std::vector<Turn>& turns_;
};

int meOf(const std::string& path) {
    std::ifstream f(std::filesystem::u8path(path));
    std::string line;
    bool in = false;
    while (std::getline(f, line)) {
        if (line.rfind("agents:", 0) == 0) {
            in = true;
            continue;
        }
        if (!in) continue;
        if (line.rfind("frame", 0) == 0) break;
        std::istringstream ls(line);
        int k;
        if (ls >> k && k >= 0 && k < 2 && line.find("(me") != std::string::npos) return k;
    }
    return -1;
}

int detectLeague(const sim::CgLog& log) {  // log_replay.cpp と同じ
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

// bot の入力をそのまま作る(sim の getInput を bot の Input::read に読ませる)。Input は解放しない
// (bot は距離の表を Input のアドレスとターンで覚えるので、アドレスが使い回されないように)
fcbot::Input* makeInput(const sim::Board& b, int p) {
    std::istringstream is(b.getInput(false, p, false));
    auto old = std::cin.rdbuf(is.rdbuf());
    auto* in = new fcbot::Input();
    in->read((int)b.nodes.size());
    std::cin.rdbuf(old);
    return in;
}

// 自分の手から、家 h に来たユニットの出どころ(出発した家 → 数)と、h に出た SPAWN(三角形の角)
struct Origins {
    std::map<int, int> from;                    // 動いて / 残って h に来た(出発した家 -> 数)
    std::vector<std::array<int, 3>> spawnTris;  // h に出た SPAWN の三角形(先頭が h)
};

Origins originsOf(const sim::Board& b, const std::string& cmd, int me, int h, const std::vector<int>& myEnd) {
    Origins o;
    int in = 0;
    std::stringstream ss(cmd);
    std::string part;
    while (std::getline(ss, part, ';')) {
        std::istringstream ps(part);
        std::string op;
        ps >> op;
        for (auto& ch : op) ch = (char)toupper((unsigned char)ch);
        if (op == "MOVE") {
            int a, t, k;
            if (!(ps >> a >> t >> k) || a < 0 || t < 0 || a >= (int)b.nodes.size() || t >= (int)b.nodes.size()) continue;
            auto d = b.bfs(t);
            int next = -1;
            for (int v : b.nodes[a].nb)
                if (d[v] < d[a]) {
                    next = v;
                    break;
                }
            if (next == h) {
                k = std::min(k, b.nodes[a].units[me]);
                o.from[a] += k;
                in += k;
            }
        } else if (op == "SPAWN") {
            int x, y, z;
            if ((ps >> x >> y >> z) && x == h) {
                o.spawnTris.push_back({x, y, z});
                in++;
            }
        }
    }
    int stayed = myEnd[h] - in;
    if (stayed > 0) o.from[h] += stayed;
    return o;
}

}  // namespace

int main(int argc, char** argv) {
    int playerOpt = -1, scale = 12, leagueOpt = 0;
    bool features = false;
    std::vector<std::string> files;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--player" && i + 1 < argc) playerOpt = std::stoi(argv[++i]);
        else if (a == "--scale" && i + 1 < argc) scale = std::stoi(argv[++i]);
        else if (a == "--league" && i + 1 < argc) leagueOpt = std::stoi(argv[++i]);
        else if (a == "--features") features = true;
        else files.push_back(a);
    }
    fcbot::TIME_SCALE = scale;
    if (features)
        printf("file,turn,me,result,end_turn,house,units,k,slack,slack_ns,need,missing,op_near,my_units,op_units,died\n");
    else
        printf("file,turn,me,result,end_turn,house,lost,cls,sub,pred_w,stays,sur,escape,replay_lost,my_units,op_units,"
               "op_spawn_need,op_attack_need\n");
    int ok = 0, mismatch = 0;
    for (auto& path : files) {
        sim::CgLog log;
        std::string error;
        if (!sim::readCgLog(path, log, error)) {
            fprintf(stderr, "skip %s: %s\n", path.c_str(), error.c_str());
            continue;
        }
        int me = playerOpt >= 0 ? playerOpt : meOf(path);
        if (me < 0) me = 0;
        int op = 1 - me;
        sim::Game g;
        g.board.loadFromParams(log.nodes, log.edges, log.units);
        g.league = leagueOpt ? leagueOpt : detectLeague(log);
        std::vector<Turn> turns;
        LogAgent a0(log, 0, g, turns), a1(log, 1, g, turns);
        g.agents[0] = &a0;
        g.agents[1] = &a1;
        g.run();
        int fs[2] = {log.hasScores ? log.scores[0] : g.board.score[0], log.hasScores ? log.scores[1] : g.board.score[1]};
        std::string result = fs[me] > fs[op] ? "win" : fs[me] < fs[op] ? "loss" : "draw";
        std::string fname = std::filesystem::u8path(path).filename().u8string();
        int nt = (int)turns.size();
        for (int t = 0; t < nt; t++) {
            const sim::Board& b = turns[t].board;
            const std::string& cm = turns[t].cmd[me];
            const std::string& co = turns[t].cmd[op];
            if (cm.empty() && co.empty()) continue;
            std::string c0 = me == 0 ? cm : co, c1 = me == 0 ? co : cm;
            Outcome act = simulate(b, c0, c1, g.league);
            // 確認: 次のターンの盤面と一致するか
            if (t + 1 < nt) {
                const sim::Board& nx = turns[t + 1].board;
                for (size_t h = 0; h < nx.nodes.size(); h++)
                    if (nx.nodes[h].units[0] != act.after[h][0] || nx.nodes[h].units[1] != act.after[h][1]) {
                        mismatch++;
                        break;
                    }
            }
            int n = (int)b.nodes.size();
            std::vector<int> deadHouses;
            for (int h = 0; h < n; h++)
                if (act.moved[h][me] > 0 && act.after[h][me] == 0) deadHouses.push_back(h);
            std::vector<std::vector<int>> nb(n);
            for (int h = 0; h < n; h++) nb[h] = b.nodes[h].nb;
            if (features) {
                // --features: 自分のユニットがターンの終わりにいる家すべて(相手が動かない盤面で、相手が囲めるもの)の特徴と、
                // 実際に囲まれたか(相手が実際に囲む割合を、盤面の特徴ごとに見る)
                Outcome mine = simulate(b, me == 0 ? cm : "WAIT", me == 0 ? "WAIT" : cm, g.league);
                std::vector<int> myEnd(n), opStay(n), spawnOp(n, 0);
                for (int h = 0; h < n; h++) {
                    myEnd[h] = mine.moved[h][me];
                    opStay[h] = mine.moved[h][op];
                }
                for (auto& tr : b.triangles)
                    if (tr->owner == op) {
                        spawnOp[tr->n1]++;
                        spawnOp[tr->n2]++;
                        spawnOp[tr->n3]++;
                    }
                int myUnits = 0, opUnits = 0;
                for (int h = 0; h < n; h++) {
                    myUnits += b.nodes[h].units[me];
                    opUnits += b.nodes[h].units[op];
                }
                for (int h = 0; h < n; h++) {
                    if (myEnd[h] <= 0 || nb[h].empty()) continue;
                    int slack = hallSlack(nb, myEnd, opStay, spawnOp, h, true);
                    if (slack < 0) continue;
                    int slackNs = hallSlack(nb, myEnd, opStay, spawnOp, h, false);
                    int need = 0, missing = 0, near = 0;
                    std::set<int> src;
                    for (int v : nb[h]) {
                        need += myEnd[v] + 1;
                        if (!(opStay[v] > myEnd[v])) missing++;
                        if (opStay[v] > 0) src.insert(v);
                        for (int w : nb[v])
                            if (opStay[w] > 0) src.insert(w);
                    }
                    for (int w : src) near += opStay[w];
                    bool died = act.moved[h][me] > 0 && act.after[h][me] == 0;
                    printf("\"%s\",%d,%d,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", fname.c_str(), t + 1, me, result.c_str(), nt,
                           h, myEnd[h], (int)nb[h].size(), slack, slackNs, need, missing, near, myUnits, opUnits,
                           died ? 1 : 0);
                }
                continue;
            }
            if (deadHouses.empty()) continue;
            // 相手の手が無い時の自分の位置(= 自分の手だけ。相手の位置は「動かない、自分の ATTACK で倒された分を除く」)
            Outcome mine = simulate(b, me == 0 ? cm : "WAIT", me == 0 ? "WAIT" : cm, g.league);
            std::vector<int> myEnd(n), opStay(n), opAct(n);
            for (int h = 0; h < n; h++) {
                myEnd[h] = mine.moved[h][me];
                opStay[h] = mine.moved[h][op];
                opAct[h] = act.moved[h][op];
            }
            // 相手の SPAWN / ATTACK を除いた手での結果
            Outcome noSpawn = simulate(b, me == 0 ? cm : strip(co, "SPAWN"), me == 0 ? strip(co, "SPAWN") : cm, g.league);
            Outcome noAtk = simulate(b, me == 0 ? cm : strip(co, "ATTACK"), me == 0 ? strip(co, "ATTACK") : cm, g.league);
            // bot の予測を、この盤面で作り直す(CodinGame と同じ深さ 2。planSide が手順 0 で相手を予測し、その上で自分の手を選ぶ)
            fcbot::Input* in = makeInput(b, me);
            auto start = std::chrono::steady_clock::now();
            long long budget = (long long)fcbot::SEARCH_MS * 10 * fcbot::TIME_SCALE;
            fcbot::HARD_DEADLINE = std::chrono::steady_clock::time_point::max();
            fcbot::Game pg = fcbot::planSide(*in, t + 1, false, 2, start + std::chrono::microseconds(budget));
            // 選び直した手の、自分の終わりの位置
            std::vector<int> myRe(n, 0);
            for (auto& u : pg.units) myRe[u.at]++;
            for (size_t k = 0; k < pg.spawns.size(); k++) myRe[pg.tris[pg.spawns[k]].c[pg.spawnAt[k]]]++;
            int replayLost = 0;
            for (int h = 0; h < n; h++)
                if (dies(nb, myRe, opAct, h)) replayLost += myRe[h];
            int myUnits = 0, opUnits = 0;
            for (int h = 0; h < n; h++) {
                myUnits += b.nodes[h].units[me];
                opUnits += b.nodes[h].units[op];
            }
            for (int h : deadHouses) {
                int predW = 0;
                for (auto& [w, p] : pg.preds)
                    if (dies(nb, myEnd, p, h)) predW += w;
                bool stays = dies(nb, myEnd, opStay, h);
                bool sur = pg.surroundable(h, myEnd.data());
                // 逃げ道: h に来たユニット(出どころごと)を、ほかの 1 歩(出発した家かその隣、SPAWN なら別の角)に変えると、
                // 実際の相手の手に対して生き残るか
                Origins og = originsOf(b, cm, me, h, myEnd);
                bool escape = false;
                auto tryAt = [&](int k, int d) {
                    if (d == h) return false;
                    std::vector<int> m2 = myEnd;
                    m2[h] -= k;
                    m2[d] += k;
                    return !dies(nb, m2, opAct, d);
                };
                for (auto& [o, k] : og.from) {
                    if (k <= 0) continue;
                    if (tryAt(k, o)) escape = true;
                    for (int v : nb[o])
                        if (tryAt(k, v)) escape = true;
                }
                for (auto& tr : og.spawnTris)
                    for (int c : tr)
                        if (tryAt(1, c)) escape = true;
                bool spawnNeed = noSpawn.after[h][me] > 0 || noSpawn.moved[h][me] == 0;
                bool atkNeed = noAtk.after[h][me] > 0 || noAtk.moved[h][me] == 0;
                std::string cls, sub;
                if (!escape) cls = "c";
                else if (predW > 0 || stays) cls = "a1";
                else if (sur) cls = "a2";
                else cls = "b";
                if (cls == "b" || cls == "a2") sub = atkNeed ? "attack" : spawnNeed ? "spawn" : "move";
                printf("\"%s\",%d,%d,%s,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", fname.c_str(), t + 1, me,
                       result.c_str(), nt, h, act.moved[h][me], cls.c_str(), sub.c_str(), predW, stays ? 1 : 0,
                       sur ? 1 : 0, escape ? 1 : 0, replayLost, myUnits, opUnits, spawnNeed ? 1 : 0, atkNeed ? 1 : 0);
            }
        }
        ok++;
    }
    fprintf(stderr, "surround_diag: %d / %d logs, replay mismatches %d\n", ok, (int)files.size(), mismatch);
    return ok ? 0 : 1;
}
