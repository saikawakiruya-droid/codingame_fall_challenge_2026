#include "cglog.hpp"

#include <fstream>
#include <sstream>

namespace sim {

const LogFrame* CgLog::frame(int f) const {
    if (f >= 0 && f < (int)frames.size() && frames[f].frame == f) return &frames[f];
    for (auto& fr : frames)
        if (fr.frame == f) return &fr;
    return nullptr;
}

namespace {

std::string jsonLogField(const std::string& text, bool& ok) {
    ok = false;
    size_t k = text.find("\"log\"");
    if (k == std::string::npos) return "";
    size_t q = text.find('"', text.find(':', k) + 1);
    if (q == std::string::npos) return "";
    std::string out;
    for (size_t i = q + 1; i < text.size(); i++) {
        char c = text[i];
        if (c == '"') {
            ok = true;
            return out;
        }
        if (c != '\\') {
            out += c;
            continue;
        }
        char e = text[++i];
        switch (e) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                unsigned cp = std::stoul(text.substr(i + 1, 4), nullptr, 16);
                i += 4;
                if (cp < 0x80)
                    out += (char)cp;
                else if (cp < 0x800) {
                    out += (char)(0xC0 | (cp >> 6));
                    out += (char)(0x80 | (cp & 0x3F));
                } else {
                    out += (char)(0xE0 | (cp >> 12));
                    out += (char)(0x80 | ((cp >> 6) & 0x3F));
                    out += (char)(0x80 | (cp & 0x3F));
                }
                break;
            }
            default: out += e;
        }
    }
    return out;
}

bool startsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }

void readOption(CgLog& log, const std::string& kv) {
    size_t eq = kv.find('=');
    if (eq == std::string::npos) return;
    std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\r')) v.pop_back();
    if (k == "seed") log.seed = v;
    if (k == "nodes") log.nodes = v;
    if (k == "edges") log.edges = v;
    if (k == "units") log.units = v;
}

}  // namespace

bool readCgLog(const std::string& path, CgLog& log, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "cannot open " + path;
        return false;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    std::string text = ss.str();
    size_t firstNonWs = text.find_first_not_of(" \t\r\n");
    if (firstNonWs != std::string::npos && text[firstNonWs] == '{') {
        bool ok;
        text = jsonLogField(text, ok);
        if (!ok) {
            error = "no \"log\" field in " + path;
            return false;
        }
    }
    std::istringstream in(text);
    std::string line;
    enum { NONE, OPTIONS, AGENTS, FRAME, RESULT } section = NONE;
    std::string lastKey;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (startsWith(line, "game ")) {
            log.gameId = line.substr(5);
            section = NONE;
        } else if (startsWith(line, "options:")) {
            section = OPTIONS;
            std::istringstream ls(line.substr(8));
            std::string kv;
            while (ls >> kv) readOption(log, kv);
        } else if (startsWith(line, "agents:")) {
            section = AGENTS;
        } else if (startsWith(line, "frame ")) {
            section = FRAME;
            LogFrame fr;
            std::istringstream ls(line.substr(6));
            ls >> fr.frame;
            std::string w;
            if (ls >> w && w == "agent") ls >> fr.agent;
            log.frames.push_back(fr);
            lastKey.clear();
        } else if (line == "result") {
            section = RESULT;
        } else if (section == OPTIONS && startsWith(line, "    ")) {
            std::istringstream ls(line);
            std::string kv;
            while (ls >> kv) readOption(log, kv);
        } else if (section == AGENTS && startsWith(line, "  ")) {
            std::istringstream ls(line);
            int idx;
            std::string name;
            if (ls >> idx >> name && idx >= 0 && idx < 2) log.agentNames[idx] = name;
        } else if (section == FRAME) {
            LogFrame& fr = log.frames.back();
            if (startsWith(line, "  stdout: ") || line == "  stdout:") {
                fr.hasStdout = true;
                fr.stdoutLine = line.size() > 10 ? line.substr(10) : "";
                lastKey = "stdout";
            } else if (startsWith(line, "  summary: ")) {
                fr.summary.push_back(line.substr(11));
                lastKey = "summary";
            } else if (startsWith(line, "      ")) {
                if (lastKey == "summary") fr.summary.push_back(line.substr(6));
            } else if (startsWith(line, "  ")) {
                lastKey = line.substr(2, line.find(':') - 2);
            }
        } else if (section == RESULT) {
            if (startsWith(line, "  scores: ")) {
                std::istringstream ls(line.substr(10));
                std::string t;
                while (ls >> t) {
                    size_t eq = t.find('=');
                    if (eq == std::string::npos) continue;
                    int idx = std::stoi(t.substr(0, eq));
                    if (idx >= 0 && idx < 2) log.scores[idx] = std::stoi(t.substr(eq + 1));
                }
                log.hasScores = true;
            } else if (startsWith(line, "  tooltips: ")) {
                log.tooltips.push_back(line.substr(12));
            }
        }
    }
    if (log.nodes.empty() || log.units.empty()) {
        error = "no nodes/units in options of " + path;
        return false;
    }
    return true;
}

std::string formatGameLog(const Game& game, const LogMeta& meta, const std::string& nodes, const std::string& edges,
                          const std::string& units) {
    std::ostringstream o;
    o << "game " << meta.gameId << "\n";
    o << "options:";
    if (!meta.seed.empty()) o << " seed=" << meta.seed;
    o << "\n    units=" << units << "\n    edges=" << edges << "\n    nodes=" << nodes << "\n";
    o << "agents:\n";
    for (int i = 0; i < 2; i++) o << "  " << i << " " << meta.names[i] << "\n";
    o << "frame 0\n";
    auto writeMulti = [&](const char* key, const std::vector<std::string>& lines) {
        for (size_t i = 0; i < lines.size(); i++) o << (i == 0 ? std::string("  ") + key + ": " : "      ") << lines[i] << "\n";
    };
    for (auto& t : game.turns) {
        int n = t.frameCount();
        for (int k = 0; k < n; k++) {
            int agent = t.agents.empty() ? 0 : t.agents[k];
            o << "frame " << (t.firstFrame + k) << " agent " << agent << "\n";
            if (k == n - 1) writeMulti("summary", t.summary);
            if (!t.agents.empty()) {
                o << "  stdout: " << t.stdouts[k] << "\n";
                if (meta.withStderr && !t.stderrs[k].empty()) {
                    std::vector<std::string> lines;
                    std::istringstream es(t.stderrs[k]);
                    std::string l;
                    while (std::getline(es, l)) {
                        if (!l.empty() && l.back() == '\r') l.pop_back();
                        lines.push_back(l);
                    }
                    writeMulti("stderr", lines);
                }
            }
        }
    }
    const int* sc = game.board.score;
    o << "result\n  scores: 0=" << sc[0] << " 1=" << sc[1] << "\n";
    o << "  ranking (agent indexes, winner first): " << (sc[1] > sc[0] ? "1 0" : "0 1") << "\n";
    for (auto& t : game.tooltips) o << "  tooltips: " << t << "\n";
    return o.str();
}

}  // namespace sim
