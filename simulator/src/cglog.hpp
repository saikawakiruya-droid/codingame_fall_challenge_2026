// Reading and writing game logs in the text format of the CodinGame API test games.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "engine.hpp"

namespace sim {

struct LogFrame {
    int frame = 0;
    int agent = -1;  // -1 = "frame 0" (no agent)
    bool hasStdout = false;
    std::string stdoutLine;
    std::vector<std::string> summary;
};

struct CgLog {
    std::string gameId;
    std::string seed;  // as written in the log (may be rounded by JSON)
    std::string nodes, edges, units;
    std::string agentNames[2];
    std::vector<LogFrame> frames;
    bool hasScores = false;
    int scores[2] = {0, 0};
    std::vector<std::string> tooltips;

    const LogFrame* frame(int f) const;
};

// Reads a .log file, or a .json test-game result with a "log" field.
bool readCgLog(const std::string& path, CgLog& log, std::string& error);

struct LogMeta {
    std::string gameId;
    std::string seed;  // empty if the map did not come from a seed
    std::string names[2];
    bool withStderr = false;
};
// Writes the game in the same format (frames, stdout, summary, result).
std::string formatGameLog(const Game& game, const LogMeta& meta, const std::string& nodes, const std::string& edges,
                          const std::string& units);

}  // namespace sim
