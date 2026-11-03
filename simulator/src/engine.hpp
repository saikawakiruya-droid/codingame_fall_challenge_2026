// Game engine: a line-by-line port of the referee (eulerscheZahl/TryAngle-Catch).
// Java class -> C++ here:
//   engine/Node.java, Edge.java, Triangle.java, Board.java -> Node, Triangle, Board
//   engine/task/*.java (Task, TaskManager, *Task)          -> Task, TaskManager
//   com/codingame/game/Referee.java (gameTurn, killPlayer)  -> Game
// Player data (score, units, triangles, errors) lives in Board, like the
// static Player.getPlayer(i) singletons of the referee.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sim {

constexpr int TOP_BORDER = 70;
constexpr int BOTTOM_BORDER = 190;
constexpr int SIDE_BORDER = 80;
constexpr int WIDTH = 1920 - 2 * SIDE_BORDER;
constexpr int HEIGHT = 1080 - TOP_BORDER - BOTTOM_BORDER;
constexpr int NODE_COUNT = 50;
constexpr int NODE_MIN_DIST = 140;
constexpr double SPARSE_MIN = 0.1;
constexpr double SPARSE_MAX = 0.5;
constexpr int MIN_TRIANGLE_COUNT = 20;
constexpr int MAX_PATH_LENGTH = 400;
constexpr int MAX_ANGLE = 160;
constexpr int MAX_TURNS = 200;

struct Node {
    int id = 0, x = 0, y = 0;
    std::vector<int> nb;        // neighbors, kept sorted by id (Node.addNeighbor)
    int units[2] = {0, 0};
    int remaining[2] = {0, 0};  // remainingUnits
};

struct Triangle {
    int n1, n2, n3;            // ids, n1 < n2 < n3
    int owner = -1;            // -1 = nobody
    int initialOwner = -1;
    bool canCapture[2] = {true, true};
    bool hasNode(int n) const { return n1 == n || n2 == n || n3 == n; }
};
using TriP = std::shared_ptr<Triangle>;  // tasks keep references, even to removed triangles

struct InputError {
    std::string message;
    int code;
    bool critical;
};
enum ErrorCode { UNKNOWN_COMMAND = 1, NOT_AVAILABLE = 2, INVALID_NODE = 3, INVALID_TRIANGLE = 4,
                 CANT_BE_APPLIED = 5, CANT_ADD_PATH = 6, POSITIVE_AMOUNT = 7, NOT_NEAR_TRIANGLE = 8 };

enum class TaskKind { Move, Spawn, Attack, AddPath, RemovePath, Debug };

struct Task {
    TaskKind kind;
    int player;
    bool failedParsing = false;
    int from = -1, to = -1, target = -1;  // Move: from/to, Spawn: from=spawn, Attack: target, Add/Remove: from/to
    TriP triangle;
    int amount = 0;
    int priority() const;
    bool allowMultiplePerFrame() const;
    int requiredLeague() const;
};
using TaskP = std::shared_ptr<Task>;

// java.util.HashMap<String,Integer> with its iteration order (used for the turn summary).
class SummaryMap {
public:
    void add(const std::string& key, int amount);
    std::vector<std::pair<std::string, int>> ordered() const;
    void clear() { entries_.clear(); }
    bool empty() const { return entries_.empty(); }
private:
    std::vector<std::pair<std::string, int>> entries_;  // insertion order
    int capacity_ = 16;
};

class TaskManager;

class Board {
public:
    std::vector<Node> nodes;
    std::vector<TriP> triangles;

    // Player data (Player.java)
    int score[2] = {0, 0};
    int statUnits[2] = {0, 0}, statTriangles[2] = {0, 0}, statNodes[2] = {0, 0};
    std::vector<InputError> errors[2];

    // Where gameManager.addToGameSummary writes; nullptr = no game manager (board construction).
    std::vector<std::string>* gameSummary = nullptr;

    // Board(Properties ...) with nodes/edges/units given
    void loadFromParams(const std::string& nodes, const std::string& edges, const std::string& units);
    // Board(Properties ...) map generation with new Random(seed)
    void generate(int64_t seed);
    std::string paramNodes() const;
    std::string paramEdges() const;
    std::string paramUnits() const;

    bool finalizeTurn(bool withManager);
    void applyActions(TaskManager& tm);
    std::string getInput(bool initial, int player, bool allowNewEdges) const;

    // helpers used by tasks
    int ownerOf(int node) const;
    bool canConnect(int from, int to) const;
    std::vector<int> bfs(int start, int blocked = -1) const;
    bool canUse(const Triangle& t, int player, int units) const;
    void use(Triangle& t, int units);
    bool hasNeighbor(const Triangle& t, int node) const;
    void connect(int a, int b);
    void disconnect(int a, int b);
    void addError(int player, const std::string& msg, int code, bool critical) {
        errors[player].push_back({msg, code, critical});
    }
    std::vector<InputError> popErrors(int player);

    bool canApply(const Task& t, bool strict) const;
    void apply(Task& t);
    int64_t taskCost(const Task& t) const;

private:
    bool killedSurrounded_ = false;
    SummaryMap turnSummary_;

    int dist2(int a, int b) const;
    double dist(int a, int b) const;
    bool ccw(int a, int b, int c) const;
    bool isCrossing(int a, int b, int c, int d) const;
    bool isBlocked(int a, int b, const std::vector<std::pair<int, int>>& edges) const;
    std::vector<std::pair<int, int>> currentEdges() const;
    void addNeighbor(int a, int b);
    void removeNeighbor(int a, int b);
    bool isInside(int n, int a, int b, int c) const;
    std::vector<TriP> findTriangles() const;
    void updateTriangles();
    bool isStronglyConnected() const;
    bool obtuseAngle(const std::vector<std::pair<int, int>>& pts, int newCount) const;
    bool capture(Triangle& t);
    void updateAllowedCaptures(Triangle& t);
    bool surroundNodes();
    bool captureTriangles();
    void makeStats();
    void summarizeTurn(bool withManager);
    void addSummary(const std::string& key, int amount) { turnSummary_.add(key, amount); }
};

class TaskManager {
public:
    std::vector<TaskP> tasks;
    void parseTasks(Board& board, int player, const std::string& command, int league);
    std::vector<TaskP> peekTasks(Board& board);
    bool hasTasks(Board& board) { return !peekTasks(board).empty(); }
    bool hasDebug(Board& board);
    std::array<std::vector<TaskP>, 2> popTasks(Board& board);
    void returnTasks(std::array<std::vector<TaskP>, 2>& t);
};

TaskP parseTask(Board& board, int player, const std::string& command, int league);

// ---- a bot (process, or commands read from a log) ----
class Agent {
public:
    virtual ~Agent() {}
    // Sends `input`, reads one output line. Returns false on timeout / crash.
    virtual bool play(int frame, const std::string& input, bool firstTurn, std::string& out, std::string& err,
                      double& ms) = 0;
    virtual void stop() {}
};

struct TurnRecord {
    int firstFrame = 0;              // CodinGame frame number of the first sub-frame
    std::vector<int> agents;         // players that were asked for a move this turn (one sub-frame each)
    std::vector<std::string> stdouts, stderrs;
    std::vector<double> times;
    std::vector<std::string> summary;
    int frameCount() const { return agents.empty() ? 1 : (int)agents.size(); }
    int lastFrame() const { return firstFrame + frameCount() - 1; }
};

class Game {
public:
    Board board;
    TaskManager tm;
    int league = 1;  // referee league level 1..4 (Bronze test games behaved as level 1)
    bool active[2] = {true, true};
    bool ended = false;
    int maxTurns = MAX_TURNS;
    int inputTurns = 0;
    Agent* agents[2] = {nullptr, nullptr};
    std::vector<TurnRecord> turns;
    std::vector<std::string> tooltips;
    std::string endReason;  // "" = turn limit
    int loser = -1;         // player killed first (-1 = none)

    void run();
    int frameCount() const { return turns.empty() ? 0 : turns.back().lastFrame(); }

private:
    void gameTurn(int turn, TurnRecord& rec);
    void killPlayer(int p, const std::string& msg, TurnRecord& rec, std::vector<std::string>& pendingTips);
};

}  // namespace sim
