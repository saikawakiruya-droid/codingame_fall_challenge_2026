// The referee's own unit tests (src/test/java/engine/BoardTest.java of TryAngle-Catch),
// rewritten against the C++ engine. They cover the rules that the CodinGame logs of the
// lower leagues never use: ATTACK, ADD_PATH, REMOVE_PATH, double spending, conflicts.
// Build: see tests/README.md
#include <cstdio>
#include <string>

#include "../src/engine.hpp"

using namespace sim;

static int failures = 0, checks = 0;
static std::string current;

#define CHECK(cond, msg)                                                                  \
    do {                                                                                  \
        checks++;                                                                         \
        if (!(cond)) {                                                                    \
            failures++;                                                                   \
            printf("FAIL %s: %s  (%s, line %d)\n", current.c_str(), msg, #cond, __LINE__); \
        }                                                                                 \
    } while (0)

struct T {
    Board board;
    TaskManager tm;
    void populate(const char* nodes, const char* edges, const char* units) {
        board = Board();
        tm = TaskManager();
        board.loadFromParams(nodes, edges, units);
    }
    void createMap() {
        populate("500,500_500,700_700,600_900,600_1100,500_1100,700", "0,1_0,2_1,2_2,3_3,4_3,5_4,5",
                 "1,0_1,0_2,0_0,2_0,1_0,1");
    }
    void createMap2() {
        populate("700,400_700,650_950,400_950,650_950,500_700,550", "0,5_0,2_1,3_2,4_4,3_0,4_3,5_1,5",
                 "1,0_0,1_1,0_0,1_1,0_0,1");
    }
    void createMap3() {
        populate("500,500_600,400_600,600_700,500_800,300_800,500", "0,1_0,2_0,3_1,3_2,3_3,4_3,5_4,5",
                 "2,0_2,0_2,0_2,0_0,3_0,3");
    }
    void playTurn(const char* p0, const char* p1) {
        tm.parseTasks(board, 0, p0, 5);
        tm.parseTasks(board, 1, p1, 5);
        while (tm.hasTasks(board)) board.applyActions(tm);
        while (board.finalizeTurn(false)) {
        }
    }
    int u(int node, int p) { return board.nodes[node].units[p]; }
    bool linked(int a, int b) {
        for (int v : board.nodes[a].nb)
            if (v == b) return true;
        return false;
    }
    Triangle& tri(int i) { return *board.triangles[i]; }
    void wasUsed(int i, int p) {
        CHECK(tri(i).owner == -1, "action loses ownership");
        CHECK(!tri(i).canCapture[p], "can't recapture instantly");
    }
    void canRecapture(int i, int p) {
        CHECK(tri(i).owner == -1, "action loses ownership");
        CHECK(tri(i).canCapture[p], "can recapture instantly");
    }
};

int main() {
    T t;
    current = "testFindTriangles";
    t.populate("200,200_400,400_0,400_200,300", "0,1_0,2_0,3_1,2_1,3_2,3", "0,0_0,0_0,0_0,0");
    CHECK(t.board.triangles.size() == 3, "triangle can't have node inside");

    current = "testMove";
    t.createMap();
    t.playTurn("MOVE 0 4 1;MOVE 1 4 1;MOVE 2 4 1", "");
    CHECK(t.u(2, 0) == 3, "one leaves, one stays, two come");
    CHECK(t.u(3, 0) == 1, "pathfinding its way");
    CHECK(t.tri(0).owner == 0, "owner unchanged");

    current = "testSpawn";
    t.createMap();
    t.playTurn("SPAWN 2 1 0", "");
    CHECK(t.u(2, 0) == 3, "spawn creates new unit");
    t.wasUsed(0, 0);

    current = "testNoSpawn";
    t.createMap();
    t.playTurn("", "SPAWN 2 1 0");
    CHECK(t.u(2, 0) == 2, "opponent can't spawn with your triangle");
    CHECK(t.u(2, 1) == 0, "opponent can't spawn with your triangle");
    CHECK(t.tri(0).owner == 0, "owner unchanged");

    current = "testAttack";
    t.createMap();
    t.board.nodes[3].units[0] = 1;
    t.playTurn("ATTACK 2 1 0 3", "");
    CHECK(t.u(2, 0) == 1, "attack costs unit");
    CHECK(t.u(3, 0) == 1, "attack spares own units");
    CHECK(t.u(3, 1) == 0, "attack kills opponents");
    t.wasUsed(0, 0);

    current = "testNoAttack";
    t.createMap();
    t.board.nodes[3].units[0] = 1;
    t.playTurn("ATTACK 2 1 0 4", "");
    CHECK(t.tri(0).owner == 0, "owner unchanged, attack target out of range");

    current = "testParallelAttack";
    t.createMap();
    t.playTurn("ATTACK 2 1 0 3", "ATTACK 3 4 5 2");
    CHECK(t.u(3, 1) == 0, "attack killed units");
    CHECK(t.u(2, 0) == 0, "attack killed units");
    t.canRecapture(0, 0);
    t.canRecapture(1, 1);

    current = "testAddEdge";
    t.createMap2();
    t.playTurn("ADD_PATH 4 2 0 5", "");
    CHECK(t.linked(4, 5), "edge added");
    t.canRecapture(0, 0);
    CHECK(t.board.triangles.size() == 4, "created new triangles");

    current = "testComflictingAddEdge";
    t.createMap2();
    t.playTurn("ADD_PATH 4 2 0 5", "ADD_PATH 3 1 5 0");
    CHECK(t.linked(4, 5), "shorter edge gets created");
    CHECK(!t.linked(0, 3), "longer, crossing edge gets discarded");
    t.canRecapture(0, 0);
    CHECK(t.tri(2).owner == 1, "triangle not used");
    CHECK(t.board.triangles.size() == 4, "created new triangles");
    t.createMap2();
    t.playTurn("ADD_PATH 0 2 4 3", "ADD_PATH 5 1 3 4");
    CHECK(t.linked(4, 5), "shorter edge gets created");
    CHECK(!t.linked(0, 3), "longer edge discarded");
    t.canRecapture(1, 1);
    CHECK(t.tri(0).owner == 0, "triangle not used");

    current = "testSurroundNode";
    t.populate("100,100_200,100_100,200", "0,1_0,2_1,2", "1,0_1,0_0,1");
    CHECK(t.tri(0).owner == 0, "triangle captured");
    CHECK(t.u(2, 1) == 0, "opponent unit got surrounded and died");

    current = "testIsolatedNode";
    t.populate("100,100", "", "1,0");
    t.playTurn("", "");
    CHECK(t.u(0, 0) == 1, "single nodes don't die because of being surrounded");

    current = "testDoubleSurrounded";
    t.populate("100,100_200,200", "0,1", "1,0_0,1");
    t.playTurn("", "");
    CHECK(t.u(0, 0) == 0, "units surround each other");
    CHECK(t.u(1, 1) == 0, "units surround each other");

    current = "testRemoveEdge";
    t.createMap();
    t.board.nodes[3].units[0] = 1;
    t.playTurn("REMOVE_PATH 2 1 0 3", "");
    t.wasUsed(0, 0);
    CHECK(!t.linked(2, 3), "edge removed");

    current = "testConcurrentRemoveEdge";
    t.createMap();
    t.board.nodes[3].units[0] = 1;
    t.playTurn("REMOVE_PATH 2 1 0 3", "REMOVE_PATH 3 4 5 2");
    t.wasUsed(0, 0);
    t.wasUsed(1, 1);
    CHECK(!t.linked(2, 3), "edge removed");

    current = "testCantUseAfterMove";
    t.createMap();
    t.board.nodes[3].units[0] = 1;
    t.playTurn("MOVE 1 0 1;MOVE 0 1 1;REMOVE_PATH 2 1 0 3", "");
    CHECK(t.tri(0).owner == 0, "can't use if units moved before");
    CHECK(t.linked(2, 3), "edge still exists");

    current = "testDoubleSpending";
    t.createMap2();
    t.playTurn("ATTACK 0 2 4 3;ATTACK 0 2 4 5", "");
    t.canRecapture(0, 0);
    CHECK(t.u(3, 1) == 0, "first attack succeeded");
    CHECK(t.u(5, 1) == 1, "second attack failed");

    current = "testSequentialMove";
    t.createMap3();
    t.playTurn("MOVE 3 4 1;MOVE 1 3 2;MOVE 3 5 2", "");
    CHECK(t.u(1, 0) == 0, "");
    CHECK(t.u(3, 0) == 2, "");
    CHECK(t.u(4, 0) == 1, "");
    CHECK(t.u(5, 0) == 1, "only 1 unit for second MOVE remaining");

    current = "testSequentialPlan";
    t.createMap3();
    t.playTurn("ATTACK 0 1 3 4;ATTACK 0 2 3 5", "");
    CHECK(t.u(0, 0) == 0, "");
    CHECK(t.u(1, 0) == 1, "");
    CHECK(t.u(4, 1) == 0, "");
    CHECK(t.u(5, 1) == 0, "");
    t.wasUsed(0, 0);
    t.wasUsed(1, 0);

    current = "testFailedPlan";
    t.createMap3();
    t.board.nodes[4].units[1] = 6;
    CHECK(t.tri(2).owner == -1, "triangle is neutral");
    t.playTurn("", "MOVE 4 3 3");
    CHECK(t.tri(2).owner == 1, "triangle was captured");
    t.playTurn("ATTACK 0 1 3 4;ATTACK 0 2 3 5", "ATTACK 3 4 5 3");
    CHECK(t.u(1, 0) == 1, "");
    CHECK(t.u(2, 0) == 2, "");
    CHECK(t.u(3, 0) == 0, "");
    CHECK(t.u(4, 1) == 0, "");
    CHECK(t.u(5, 1) == 2, "");
    t.wasUsed(0, 0);
    CHECK(t.tri(1).owner == 0, "triangle could not be used");

    current = "testIgnoreInvalid";
    t.createMap3();
    t.board.nodes[3].units[1] = 3;
    t.playTurn("", "");
    t.playTurn("ATTACK 0 1 3 4;ATTACK 0 2 3 5", "ATTACK 3 4 0 3;ATTACK 3 4 5 3");
    CHECK(t.u(1, 0) == 1, "");
    CHECK(t.u(2, 0) == 2, "");
    CHECK(t.u(3, 0) == 0, "");
    CHECK(t.u(4, 1) == 0, "");
    CHECK(t.u(5, 1) == 2, "");
    t.wasUsed(0, 0);
    CHECK(t.tri(1).owner == 0, "triangle could not be used");

    current = "testAddAndRemoveEdge";
    t.createMap2();
    t.playTurn("ADD_PATH 4 2 0 5", "REMOVE_PATH 5 1 3 4");
    CHECK(t.linked(4, 5), "edge was added and not removed again");

    current = "testAlternativeAction";
    t.populate("500,500_400,600_600,600_400,700_600,700_400,800_600,800",
               "0,1_0,2_1,2_1,3_1,4_2,4_3,4_3,5_3,6_4,6", "1,0_1,0_1,0_0,3_0,3_0,3_0,3");
    t.playTurn("REMOVE_PATH 0 1 2 4", "REMOVE_PATH 3 5 6 1;REMOVE_PATH 4 3 6 2;REMOVE_PATH 3 4 6 1");
    CHECK(!t.linked(2, 4), "player0, action 1");
    CHECK(!t.linked(6, 1), "player1, action 1");
    CHECK(!t.linked(6, 1), "player1, action 3 (2 was skipped as done by player0)");

    printf("engine_tests: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
