// Command line front-end of the local simulator. See ../README.md.
//   sim play    --p0 CMD --p1 CMD [--seed S | --map LOG] [--league N] [--log FILE]
//   sim match   --a CMD --b CMD [-n N] [--seed S] [--threads T] [--log-dir DIR] [--csv FILE] [--no-swap]
//   sim replay  LOG... [--league N] [-v]
//   sim genmap  --seed S
//   sim findseed LOG...
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "cglog.hpp"
#include "engine.hpp"
#include "java_random.hpp"
#include "process.hpp"

using namespace sim;

namespace {

struct Args {
    std::map<std::string, std::string> opt;
    std::vector<std::string> pos;
    std::string get(const std::string& k, const std::string& def = "") const {
        auto it = opt.find(k);
        return it == opt.end() ? def : it->second;
    }
    bool has(const std::string& k) const { return opt.count(k) > 0; }
};

Args parseArgs(int argc, char** argv, int start) {
    static const char* flags[] = {"-v", "--no-swap", "--stderr", "--quiet", "--cg-time"};
    Args a;
    for (int i = start; i < argc; i++) {
        std::string s = argv[i];
        bool isFlag = std::find(std::begin(flags), std::end(flags), s) != std::end(flags);
        if (isFlag)
            a.opt[s] = "1";
        else if (s.size() > 1 && s[0] == '-' && i + 1 < argc)
            a.opt[s] = argv[++i];
        else
            a.pos.push_back(s);
    }
    return a;
}

void usage() {
    std::cerr <<
        "usage:\n"
        "  sim play   --p0 CMD --p1 CMD [--seed S | --map CG_LOG] [--league 1..4] [--log FILE] [--stderr]\n"
        "  sim match  --a CMD --b CMD [-n N] [--seed S] [--threads T] [--league 1..4]\n"
        "             [--log-dir DIR] [--csv FILE] [--no-swap]\n"
        "  sim replay CG_LOG... [--league 1..4] [-v]\n"
        "  sim genmap --seed S\n"
        "  sim findseed CG_LOG...\n"
        "common: --timeout-first MS (default 5000) --timeout MS (default 1000), --cg-time = 1000/50, 0 = no limit\n";
}

int64_t parseSeed(const std::string& s) { return (int64_t)std::stoll(s); }

void ensureParent(const std::string& file) {
    auto parent = std::filesystem::u8path(file).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
}

// ---------------------------------------------------------------- one game
struct GameResult {
    int64_t seed = 0;
    std::string seedStr;
    int scores[2] = {0, 0};
    int winner = -1;  // -1 draw
    int loser = -1;   // killed player
    std::string reason;
    int frames = 0, turns = 0;
    double maxMs[2] = {0, 0};
    std::string log;
};

struct Timeouts {
    int first = 5000, turn = 1000;
};

Timeouts readTimeouts(const Args& a) {
    Timeouts t;
    if (a.has("--cg-time")) t = {1000, 50};
    if (a.has("--timeout-first")) t.first = std::stoi(a.get("--timeout-first"));
    if (a.has("--timeout")) t.turn = std::stoi(a.get("--timeout"));
    return t;
}

bool runGame(Board& initial, const std::string& cmd0, const std::string& cmd1, int league, const Timeouts& to,
             const LogMeta& meta, bool wantLog, GameResult& r, std::string& error) {
    Game g;
    g.board = initial;
    g.league = league;
    BotProcess b0(cmd0, to.first, to.turn), b1(cmd1, to.first, to.turn);
    if (!b0.start()) {
        error = "cannot start: " + cmd0;
        return false;
    }
    if (!b1.start()) {
        error = "cannot start: " + cmd1;
        return false;
    }
    g.agents[0] = &b0;
    g.agents[1] = &b1;
    std::string nodes = initial.paramNodes(), edges = initial.paramEdges(), units = initial.paramUnits();
    g.run();
    r.scores[0] = g.board.score[0];
    r.scores[1] = g.board.score[1];
    r.winner = r.scores[0] > r.scores[1] ? 0 : r.scores[1] > r.scores[0] ? 1 : -1;
    r.loser = g.loser;
    r.reason = g.endReason.empty() ? "turn limit" : g.endReason;
    r.frames = g.frameCount();
    r.turns = g.inputTurns;
    for (auto& t : g.turns)
        for (size_t k = 0; k < t.agents.size(); k++) r.maxMs[t.agents[k]] = std::max(r.maxMs[t.agents[k]], t.times[k]);
    if (wantLog) r.log = formatGameLog(g, meta, nodes, edges, units);
    return true;
}

bool makeBoard(const Args& a, Board& b, std::string& seedStr, std::string& error) {
    if (a.has("--map")) {
        CgLog log;
        if (!readCgLog(a.get("--map"), log, error)) return false;
        b.loadFromParams(log.nodes, log.edges, log.units);
        seedStr = "";
        return true;
    }
    int64_t seed = a.has("--seed") ? parseSeed(a.get("--seed"))
                                   : (int64_t)std::chrono::steady_clock::now().time_since_epoch().count();
    seedStr = std::to_string(seed);
    b.generate(seed);
    return true;
}

int cmdPlay(const Args& a) {
    if (!a.has("--p0") || !a.has("--p1")) {
        usage();
        return 2;
    }
    Board b;
    std::string seedStr, error;
    if (!makeBoard(a, b, seedStr, error)) {
        std::cerr << error << "\n";
        return 1;
    }
    LogMeta meta{"local", seedStr, {a.get("--p0"), a.get("--p1")}, a.has("--stderr")};
    GameResult r;
    if (!runGame(b, a.get("--p0"), a.get("--p1"), std::stoi(a.get("--league", "1")), readTimeouts(a), meta,
                 a.has("--log"), r, error)) {
        std::cerr << error << "\n";
        return 1;
    }
    if (a.has("--log")) {
        ensureParent(a.get("--log"));
        std::ofstream(a.get("--log"), std::ios::binary) << r.log;
    }
    std::cout << "seed=" << seedStr << " scores: 0=" << r.scores[0] << " 1=" << r.scores[1]
              << " winner=" << (r.winner < 0 ? std::string("draw") : std::to_string(r.winner)) << " end=" << r.reason
              << (r.loser >= 0 ? " (player " + std::to_string(r.loser) + ")" : "") << " turns=" << r.turns
              << " frames=" << r.frames << " maxms=" << (int)r.maxMs[0] << "/" << (int)r.maxMs[1] << "\n";
    return 0;
}

// ---------------------------------------------------------------- N games
int cmdMatch(const Args& a) {
    if (!a.has("--a") || !a.has("--b")) {
        usage();
        return 2;
    }
    std::string cmdA = a.get("--a"), cmdB = a.get("--b");
    int n = std::stoi(a.get("-n", "20"));
    int64_t base = a.has("--seed") ? parseSeed(a.get("--seed")) : 1;
    bool swap = !a.has("--no-swap");
    int league = std::stoi(a.get("--league", "1"));
    unsigned hw = std::max(2u, std::thread::hardware_concurrency());
    int threads = std::stoi(a.get("--threads", std::to_string(std::max(1u, hw / 2))));
    std::string logDir = a.get("--log-dir");
    if (!logDir.empty()) std::filesystem::create_directories(std::filesystem::u8path(logDir));
    Timeouts to = readTimeouts(a);

    struct Job {
        int64_t seed;
        bool aIsP0;
    };
    std::vector<Job> jobs;
    for (int i = 0; i < n; i++) {
        jobs.push_back({base + i, true});
        if (swap) jobs.push_back({base + i, false});
    }
    std::vector<GameResult> results(jobs.size());
    std::vector<std::string> errors(jobs.size());
    std::atomic<size_t> next{0};
    std::atomic<int> done{0};
    std::mutex outM;
    auto t0 = std::chrono::steady_clock::now();
    auto worker = [&]() {
        while (true) {
            size_t i = next++;
            if (i >= jobs.size()) return;
            Board b;
            b.generate(jobs[i].seed);
            std::string c0 = jobs[i].aIsP0 ? cmdA : cmdB, c1 = jobs[i].aIsP0 ? cmdB : cmdA;
            LogMeta meta{"local_" + std::to_string(i), std::to_string(jobs[i].seed),
                         {jobs[i].aIsP0 ? "A" : "B", jobs[i].aIsP0 ? "B" : "A"}, a.has("--stderr")};
            GameResult& r = results[i];
            r.seed = jobs[i].seed;
            if (!runGame(b, c0, c1, league, to, meta, !logDir.empty(), r, errors[i])) continue;
            if (!logDir.empty())
                std::ofstream(logDir + "/game_" + std::to_string(jobs[i].seed) + (jobs[i].aIsP0 ? "_AB" : "_BA") + ".log",
                              std::ios::binary)
                    << r.log;
            r.log.clear();
            int d = ++done;
            if (!a.has("--quiet")) {
                std::lock_guard<std::mutex> lk(outM);
                int sa = jobs[i].aIsP0 ? r.scores[0] : r.scores[1];
                int sb = jobs[i].aIsP0 ? r.scores[1] : r.scores[0];
                std::cerr << "[" << d << "/" << jobs.size() << "] seed=" << jobs[i].seed
                          << (jobs[i].aIsP0 ? " A=p0" : " A=p1") << " A " << sa << " - " << sb << " B  ("
                          << r.reason << ")\n";
            }
        }
    };
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    int games = 0, winA = 0, winB = 0, draw = 0, winAseat[2] = {0, 0}, gamesSeat[2] = {0, 0};
    double diffSum = 0, diffSumAlive = 0, turnSum = 0;
    int aliveGames = 0;
    double maxMsA = 0, maxMsB = 0;
    std::map<std::string, int> endings;
    std::ofstream csv;
    if (a.has("--csv")) {
        ensureParent(a.get("--csv"));
        csv.open(a.get("--csv"), std::ios::binary);
        csv << "seed,a_seat,score_a,score_b,winner,end,loser,turns,frames,max_ms_a,max_ms_b\n";
    }
    for (size_t i = 0; i < jobs.size(); i++) {
        if (!errors[i].empty()) {
            std::cerr << "error: " << errors[i] << "\n";
            continue;
        }
        auto& r = results[i];
        int seatA = jobs[i].aIsP0 ? 0 : 1;
        int sa = r.scores[seatA], sb = r.scores[1 - seatA];
        games++;
        gamesSeat[seatA]++;
        std::string w = r.winner < 0 ? "draw" : (r.winner == seatA ? "A" : "B");
        if (w == "A") {
            winA++;
            winAseat[seatA]++;
        } else if (w == "B")
            winB++;
        else
            draw++;
        diffSum += sa - sb;
        if (r.loser < 0) {
            diffSumAlive += sa - sb;
            aliveGames++;
        }
        turnSum += r.turns;
        maxMsA = std::max(maxMsA, r.maxMs[seatA]);
        maxMsB = std::max(maxMsB, r.maxMs[1 - seatA]);
        std::string who = r.loser < 0 ? "" : (r.loser == seatA ? "A " : "B ");
        endings[r.loser < 0 ? (w == "draw" ? std::string("turn limit, draw") : "turn limit, " + w + " won")
                            : who + r.reason]++;
        if (csv)
            csv << r.seed << "," << seatA << "," << sa << "," << sb << "," << w << ",\"" << r.reason << "\","
                << (r.loser < 0 ? "" : (r.loser == seatA ? "A" : "B")) << "," << r.turns << "," << r.frames << ","
                << (int)r.maxMs[seatA] << "," << (int)r.maxMs[1 - seatA] << "\n";
    }
    auto pct = [](int x, int y) {
        char buf[32];
        snprintf(buf, sizeof buf, "%.1f%%", y ? 100.0 * x / y : 0.0);
        return std::string(buf);
    };
    printf("A: %s\nB: %s\n", cmdA.c_str(), cmdB.c_str());
    printf("games %d (league %d, %d threads, %.1fs)\n", games, league, threads, secs);
    printf("A wins %d (%s)  B wins %d (%s)  draws %d\n", winA, pct(winA, games).c_str(), winB, pct(winB, games).c_str(),
           draw);
    printf("A win rate as player 0: %s (%d games), as player 1: %s (%d games)\n", pct(winAseat[0], gamesSeat[0]).c_str(),
           gamesSeat[0], pct(winAseat[1], gamesSeat[1]).c_str(), gamesSeat[1]);
    printf("avg score diff A-B: %.2f (all games, killed player counts as -1)\n", games ? diffSum / games : 0.0);
    printf("avg score diff A-B: %.2f (%d games that reached the turn limit)\n",
           aliveGames ? diffSumAlive / aliveGames : 0.0, aliveGames);
    printf("avg turns: %.1f   max response ms: A %.0f, B %.0f\n", games ? turnSum / games : 0.0, maxMsA, maxMsB);
    printf("endings:\n");
    for (auto& e : endings) printf("  %4d  %s\n", e.second, e.first.c_str());
    return 0;
}

// ---------------------------------------------------------------- replay a CodinGame log
class ReplayAgent : public Agent {
public:
    ReplayAgent(const CgLog& log, int index) : log_(log), index_(index) {}
    bool play(int frame, const std::string&, bool, std::string& out, std::string&, double& ms) override {
        ms = 0;
        const LogFrame* f = log_.frame(frame);
        if (!f) {
            problems.push_back("frame " + std::to_string(frame) + ": player " + std::to_string(index_) +
                               " is asked for a move but the log has no such frame");
            return false;
        }
        if (f->agent != index_)
            problems.push_back("frame " + std::to_string(frame) + ": player " + std::to_string(index_) +
                               " is asked for a move but the log frame belongs to agent " + std::to_string(f->agent));
        out = f->stdoutLine;
        return true;
    }
    std::vector<std::string> problems;

private:
    const CgLog& log_;
    int index_;
};

int detectLeague(const CgLog& log) {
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

// Arguments may be files or folders (every *.log / *.json inside, sorted by name).
std::vector<std::string> expandPaths(const std::vector<std::string>& args) {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    for (auto& p : args) {
        if (fs::is_directory(fs::u8path(p))) {
            std::vector<std::string> files;
            for (auto& e : fs::directory_iterator(fs::u8path(p))) {
                auto ext = e.path().extension().string();
                if (e.is_regular_file() && (ext == ".log" || ext == ".json")) files.push_back(e.path().u8string());
            }
            std::sort(files.begin(), files.end());
            out.insert(out.end(), files.begin(), files.end());
        } else
            out.push_back(p);
    }
    return out;
}

int cmdReplay(const Args& a) {
    if (a.pos.empty()) {
        usage();
        return 2;
    }
    int okCount = 0, total = 0;
    for (auto& path : expandPaths(a.pos)) {
        total++;
        CgLog log;
        std::string error;
        if (!readCgLog(path, log, error)) {
            printf("ERROR %s: %s\n", path.c_str(), error.c_str());
            continue;
        }
        int league = a.has("--league") ? std::stoi(a.get("--league")) : detectLeague(log);
        Game g;
        g.board.loadFromParams(log.nodes, log.edges, log.units);
        g.league = league;
        ReplayAgent r0(log, 0), r1(log, 1);
        g.agents[0] = &r0;
        g.agents[1] = &r1;
        g.run();

        std::vector<std::string> diffs = r0.problems;
        diffs.insert(diffs.end(), r1.problems.begin(), r1.problems.end());
        std::map<int, std::vector<std::string>> mine;
        int events = 0;
        for (auto& t : g.turns)
            if (!t.summary.empty()) mine[t.lastFrame()] = t.summary;
        int lastLog = log.frames.empty() ? 0 : log.frames.back().frame;
        int lastMine = g.frameCount();
        if (lastLog != lastMine)
            diffs.push_back("last frame: log " + std::to_string(lastLog) + ", simulator " + std::to_string(lastMine));
        int upTo = std::max(lastLog, lastMine);
        for (int f = 0; f <= upTo; f++) {
            const LogFrame* lf = log.frame(f);
            std::vector<std::string> theirs = lf ? lf->summary : std::vector<std::string>();
            std::vector<std::string> ours = mine.count(f) ? mine[f] : std::vector<std::string>();
            events += (int)theirs.size();
            if (theirs == ours) continue;
            auto s1 = theirs, s2 = ours;
            std::sort(s1.begin(), s1.end());
            std::sort(s2.begin(), s2.end());
            std::string kind = s1 == s2 ? " (same lines, different order)" : "";
            std::string a1, a2;
            for (auto& s : theirs) a1 += "[" + s + "]";
            for (auto& s : ours) a2 += "[" + s + "]";
            diffs.push_back("frame " + std::to_string(f) + kind + ": log " + a1 + " / simulator " + a2);
        }
        if (log.hasScores && (log.scores[0] != g.board.score[0] || log.scores[1] != g.board.score[1]))
            diffs.push_back("scores: log " + std::to_string(log.scores[0]) + " " + std::to_string(log.scores[1]) +
                            ", simulator " + std::to_string(g.board.score[0]) + " " + std::to_string(g.board.score[1]));
        bool ok = diffs.empty();
        okCount += ok;
        std::string name = path.substr(path.find_last_of("/\\") + 1);
        printf("%s %s: league %d, %d frames, %d summary lines, scores %d %d%s\n", ok ? "OK  " : "FAIL", name.c_str(),
               league, lastMine, events, g.board.score[0], g.board.score[1],
               ok ? "" : (" — " + std::to_string(diffs.size()) + " differences").c_str());
        if (!ok) {
            size_t show = a.has("-v") ? diffs.size() : std::min<size_t>(diffs.size(), 5);
            for (size_t i = 0; i < show; i++) printf("      %s\n", diffs[i].c_str());
        }
    }
    printf("replay: %d / %d logs match\n", okCount, total);
    return okCount == total ? 0 : 1;
}

// ---------------------------------------------------------------- map generation
int cmdGenmap(const Args& a) {
    if (!a.has("--seed")) {
        usage();
        return 2;
    }
    Board b;
    b.generate(parseSeed(a.get("--seed")));
    printf("seed=%s\nunits=%s\nedges=%s\nnodes=%s\n", a.get("--seed").c_str(), b.paramUnits().c_str(),
           b.paramEdges().c_str(), b.paramNodes().c_str());
    return 0;
}

// The seeds in the API logs went through a JSON double, so the last bits are lost. Try every
// long that rounds to the same double and check whether one of them gives the logged map.
int cmdFindseed(const Args& a) {
    int found = 0, total = 0;
    for (auto& path : expandPaths(a.pos)) {
        CgLog log;
        std::string error;
        if (!readCgLog(path, log, error) || log.seed.empty()) {
            printf("SKIP %s\n", path.c_str());
            continue;
        }
        total++;
        Board ref;
        ref.loadFromParams(log.nodes, log.edges, "");
        int x0 = ref.nodes[0].x, y0 = ref.nodes[0].y;
        long double approx = std::stold(log.seed);
        int64_t center = (int64_t)approx;
        std::string hit;
        int candidates = 0;
        for (int64_t d = -4096; d <= 4096 && hit.empty(); d++) {
            int64_t s = center + d;
            if ((double)s != (double)approx) continue;
            JavaRandom r(s);
            int x, y;
            while (true) {  // first accepted node: only the distance to its own mirror matters
                x = SIDE_BORDER + r.nextInt(WIDTH);
                y = TOP_BORDER + r.nextInt(HEIGHT);
                int mx = WIDTH - 1 - (x - SIDE_BORDER) + SIDE_BORDER, my = HEIGHT - 1 - (y - TOP_BORDER) + TOP_BORDER;
                if ((x - mx) * (x - mx) + (y - my) * (y - my) >= NODE_MIN_DIST * NODE_MIN_DIST) break;
            }
            if (x != x0 || y != y0) continue;
            candidates++;
            Board b;
            b.generate(s);
            if (b.paramNodes() == log.nodes && b.paramEdges() == ref.paramEdges() && b.paramUnits() == log.units)
                hit = std::to_string(s);
            else
                printf("     %s: seed %lld gives the same first house but a different map\n", path.c_str(), (long long)s);
        }
        std::string name = path.substr(path.find_last_of("/\\") + 1);
        if (!hit.empty()) {
            found++;
            printf("OK   %s: logged seed %s -> exact seed %s reproduces nodes, edges and units\n", name.c_str(),
                   log.seed.c_str(), hit.c_str());
        } else
            printf("MISS %s: logged seed %s, %d candidate(s) with the same first house\n", name.c_str(),
                   log.seed.c_str(), candidates);
    }
    printf("findseed: %d / %d maps reproduced\n", found, total);
    return found == total ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    std::string cmd = argv[1];
    Args a = parseArgs(argc, argv, 2);
    try {
        if (cmd == "play") return cmdPlay(a);
        if (cmd == "match") return cmdMatch(a);
        if (cmd == "replay") return cmdReplay(a);
        if (cmd == "genmap") return cmdGenmap(a);
        if (cmd == "findseed") return cmdFindseed(a);
    } catch (std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    usage();
    return 2;
}
