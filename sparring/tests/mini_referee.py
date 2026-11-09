"""練習相手の bot の動作確認用の、小さな審判。

本物の審判(TryAngle-Catch)のうち、bot の確認に要る所だけを Python で写したもの。
シミュレーター(simulator/)の代わりではない。目的は次の3つだけ:

- ルール上ありえる入力を、200ターン分 bot に渡して、落ちないか
- 出したコマンドが、審判に却下される形になっていないか(審判と同じ条件で判定)
- 1ターンの応答時間

使い方:
    python sparring/tests/mini_referee.py --map MAPFILE "BOT0のコマンド" "BOT1のコマンド" [--league 1] [--turns 200]

MAPFILE は CodinGame のログの options: に出る nodes= / edges= / units= の3行を含むテキスト
(ログファイルそのものを渡してもよい)。
"""

import argparse
import shlex
import subprocess
import sys
import threading
import time

MAX_PATH_LENGTH = 400

# コマンドが使えるリーグ(審判のレベル)
REQUIRED_LEAGUE = {"MOVE": 1, "SPAWN": 1, "ATTACK": 2, "ADD_PATH": 3, "REMOVE_PATH": 3}
PRIORITY = {"ATTACK": 0, "MOVE": 1, "SPAWN": 2, "ADD_PATH": 3, "REMOVE_PATH": 4}
MULTI = {"MOVE", "SPAWN"}  # 1フレームに何個でも処理されるもの


# ---------------------------------------------------------------------------
# マップの読み込み
# ---------------------------------------------------------------------------

def load_map(path):
    props = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.strip()
            if line.startswith("options:"):
                line = line[len("options:"):].strip()
            for key in ("nodes", "edges", "units"):
                if line.startswith(key + "=") and key not in props:
                    props[key] = line[len(key) + 1:]
    for key in ("nodes", "edges", "units"):
        if key not in props:
            raise SystemExit(f"{path}: {key}= が見つからない")
    nodes = [tuple(map(int, s.split(","))) for s in props["nodes"].split("_")]
    edges = []
    for s in props["edges"].split("_"):
        p = s.split(",")
        if len(p) >= 2:
            edges.append((int(p[0]), int(p[1])))
    units = [tuple(map(int, s.split(","))) for s in props["units"].split("_")]
    return nodes, edges, units


# ---------------------------------------------------------------------------
# 盤面
# ---------------------------------------------------------------------------

def ccw(a, b, c):
    return (c[1] - a[1]) * (b[0] - a[0]) > (b[1] - a[1]) * (c[0] - a[0])


class Tri:
    def __init__(self, a, b, c):
        self.corners = (a, b, c)
        self.owner = None
        self.initial_owner = None
        self.can_capture = [True, True]

    def key(self):
        return tuple(sorted(self.corners))


class Board:
    def __init__(self, nodes, edges, units):
        self.xy = nodes
        self.n = len(nodes)
        self.nb = [set() for _ in range(self.n)]
        for a, b in edges:
            self.nb[a].add(b)
            self.nb[b].add(a)
        self.units = [[u[0], u[1]] for u in units]
        self.remaining = [list(u) for u in self.units]
        self.tris = []
        self.update_triangles()
        self.score = [0, 0]
        self.killed_surrounded = False
        while self.finalize_turn():
            pass

    # ---- 幾何 ----
    def dist2(self, a, b):
        return (self.xy[a][0] - self.xy[b][0]) ** 2 + (self.xy[a][1] - self.xy[b][1]) ** 2

    def is_crossing(self, e1, e2):
        a, b = e1
        c, d = e2
        if a == b:
            return False
        if a == c or b == c or a == d or b == d:
            return False
        A, B, C, D = self.xy[a], self.xy[b], self.xy[c], self.xy[d]
        return ccw(A, C, D) != ccw(B, C, D) and ccw(A, B, C) != ccw(A, B, D)

    def edge_list(self):
        return [(a, b) for a in range(self.n) for b in sorted(self.nb[a]) if b > a]

    def can_connect(self, a, b):
        if self.dist2(a, b) ** 0.5 > MAX_PATH_LENGTH:
            return False
        return not any(self.is_crossing((a, b), e) for e in self.edge_list())

    def is_inside(self, p, a, b, c):
        if p in (a, b, c):
            return False
        P, A, B, C = self.xy[p], self.xy[a], self.xy[b], self.xy[c]
        c1, c2, c3 = ccw(P, A, B), ccw(P, B, C), ccw(P, C, A)
        has_neg = not c1 or not c2 or not c3
        has_pos = c1 or c2 or c3
        return not (has_neg and has_pos)

    def update_triangles(self):
        old = {t.key(): t for t in self.tris}
        new = []
        for a in range(self.n):
            for b in sorted(self.nb[a]):
                for c in sorted(self.nb[b]):
                    if a < b < c and c in self.nb[a] and not any(self.is_inside(p, a, b, c) for p in range(self.n)):
                        t = Tri(a, b, c)
                        new.append(old.get(t.key(), t))
        self.tris = new

    def find_tri(self, a, b, c):
        for t in self.tris:
            if a in t.corners and b in t.corners and c in t.corners:
                return t
        return None

    def tri_neighbors(self, t):
        res = set()
        for c in t.corners:
            res |= self.nb[c]
        return res

    def bfs(self, src):
        d = [self.n] * self.n
        d[src] = 0
        q = [src]
        for u in q:
            for v in sorted(self.nb[u]):
                if d[v] == self.n:
                    d[v] = d[u] + 1
                    q.append(v)
        return d

    # ---- 持ち主 ----
    def owner(self, h):
        nb = self.nb[h]
        u = self.units
        if nb and all(u[v][0] > u[v][1] for v in nb):
            return 0
        if nb and all(u[v][1] > u[v][0] for v in nb):
            return 1
        if u[h][0] > u[h][1]:
            return 0
        if u[h][1] > u[h][0]:
            return 1
        return None

    def can_use(self, t, p, k):
        return t.owner == p and t.initial_owner == p and all(self.remaining[c][p] >= k for c in t.corners)

    def use(self, t, k):
        p = t.owner
        for c in t.corners:
            take = min(k, self.units[c][p])
            self.units[c][p] -= take
            self.remaining[c][p] -= take
        t.can_capture[p] = False
        t.owner = None

    # ---- ターンの終わり ----
    def finalize_turn(self):
        for h in range(self.n):
            self.remaining[h] = list(self.units[h])
        for t in self.tris:
            for i in range(2):
                if t.owner is not None:
                    t.can_capture[i] = t.owner != i
                else:
                    t.can_capture[i] |= all(self.units[c][i] == 0 for c in t.corners)
        if self.surround() or self.capture():
            return True
        for t in self.tris:
            if t.owner is not None:
                self.score[t.owner] += 1
            t.initial_owner = t.owner
        return False

    def surround(self):
        if self.killed_surrounded:
            return False
        self.killed_surrounded = True
        adv = [{h for h in range(self.n) if self.units[h][i] > self.units[h][1 - i]} for i in range(2)]
        hit = False
        for i in range(2):
            for h in range(self.n):
                if self.units[h][i] > 0 and self.nb[h] and all(v in adv[1 - i] for v in self.nb[h]):
                    self.units[h][i] = 0
                    hit = True
        return hit

    def capture(self):
        changed = False
        for t in self.tris:
            old = t.owner
            for p in range(2):
                if t.can_capture[p] and all(self.owner(c) == p for c in t.corners):
                    t.owner = p
            changed |= t.owner != old
        return changed

    # ---- 入力 ----
    def initial_input(self):
        lines = [str(self.n)] + [f"{i} {x} {y}" for i, (x, y) in enumerate(self.xy)]
        return "\n".join(lines) + "\n"

    def turn_input(self, p, league):
        q = 1 - p
        lines = [f"{self.score[p]} {self.score[q]}"]
        lines += [f"{h} {self.units[h][p]} {self.units[h][q]}" for h in range(self.n)]
        edges = self.edge_list()
        lines.append(str(len(edges)))
        lines += [f"{a} {b}" for a, b in edges]
        lines.append(str(len(self.tris)))
        for t in self.tris:
            o = -1 if t.owner is None else (0 if t.owner == p else 1)
            lines.append(f"{t.corners[0]} {t.corners[1]} {t.corners[2]} {o} "
                         f"{int(t.can_capture[p])} {int(t.can_capture[q])}")
        links = []
        if league >= 3:
            for a in range(self.n):
                for b in range(a + 1, self.n):
                    if b not in self.nb[a] and self.can_connect(a, b):
                        links.append((a, b))
        lines.append(str(len(links)))
        lines += [f"{a} {b}" for a, b in links]
        return "\n".join(lines) + "\n"

    # ---- コマンドの判定(審判の parseTask と同じ条件) ----
    def parse(self, p, text, league):
        """(受理したコマンドのリスト, エラーのリスト) を返す。"""
        tasks, errors = [], []
        for raw in text.split(";"):
            s = raw.strip()
            if not s or s.upper() == "WAIT":
                continue
            if raw.upper().startswith("MSG "):
                continue
            parts = s.split()
            name = parts[0].upper()
            if name in ("CIRCLE", "LINE", "RECT", "TEXT"):
                continue  # デバッグ描画。ゲームには影響しないので読み飛ばす(書式は確かめない)
            arity = {"MOVE": 3, "SPAWN": 3, "ATTACK": 4, "ADD_PATH": 4, "REMOVE_PATH": 4}
            if name not in arity or len(parts) != arity[name] + 1:
                errors.append(("CRITICAL", f"Unknown command: {s}"))
                continue
            try:
                args = [int(x) for x in parts[1:]]
            except ValueError:
                errors.append(("CRITICAL", f"Unknown command: {s}"))
                continue
            if REQUIRED_LEAGUE[name] > league:
                errors.append(("NOT_AVAILABLE", s))
                continue
            err = self.check(p, name, args)
            if err:
                errors.append(("REJECTED", f"{s}: {err}"))
                continue
            tasks.append((name, args))
        return tasks, errors

    def check(self, p, name, args):
        if any(not (0 <= a < self.n) for a in (args if name != "MOVE" else args[:2])):
            return "invalid node"
        if name == "MOVE":
            a, b, k = args
            if k <= 0:
                return "amount must be positive"
            if a == b:
                return "from == to"
            if self.remaining[a][p] <= 0:
                return "no units"
            return None
        t = self.find_tri(*args[:3])
        if t is None:
            return "invalid triangle"
        if name == "SPAWN":
            return None if self.can_use(t, p, 0) else "triangle can't be used"
        if name == "ATTACK":
            if args[3] not in self.tri_neighbors(t):
                return "target not near triangle"
            return None if self.can_use(t, p, 1) else "triangle can't be used"
        if name == "ADD_PATH":
            a, to = args[0], args[3]
            if not self.can_connect(a, to):
                return "can't connect"
            if not self.can_use(t, p, 1) or to in self.nb[a]:
                return "can't be applied"
            return None
        if name == "REMOVE_PATH":
            a, to = args[0], args[3]
            if to not in self.tri_neighbors(t):
                return "not near triangle"
            if not self.can_use(t, p, 1) or to not in self.nb[a] or to in t.corners:
                return "can't be applied"
            return None
        return "unknown"

    # ---- コマンドの実行(1ターン分) ----
    def apply(self, tasks_by_player):
        self.killed_surrounded = False
        pending = [list(ts) for ts in tasks_by_player]
        for prio in range(5):
            while True:
                frame = []
                for p in range(2):
                    rest = []
                    took_single = False
                    for name, args in pending[p]:
                        if PRIORITY[name] != prio or took_single:
                            rest.append((name, args))
                            continue
                        frame.append((p, name, args))
                        if name not in MULTI:
                            took_single = True
                    pending[p] = rest
                if not frame:
                    break
                # ADD_PATH は短い道から
                frame.sort(key=lambda x: self.dist2(x[2][0], x[2][3]) if x[1] == "ADD_PATH" else 0)
                for p, name, args in frame:
                    self.apply_one(p, name, args)
        while self.finalize_turn():
            pass

    def apply_one(self, p, name, args):
        if name == "MOVE":
            a, b, k = args
            if a == b or self.remaining[a][p] <= 0:
                return
            k = min(k, self.remaining[a][p])
            d = self.bfs(b)
            for v in sorted(self.nb[a]):
                if d[v] < d[a]:
                    self.units[a][p] -= k
                    self.remaining[a][p] -= k
                    self.units[v][p] += k
                    return
            return
        t = self.find_tri(*args[:3])
        if t is None:
            return
        if name == "SPAWN":
            if self.can_use(t, p, 0):
                self.use(t, 0)
                self.units[args[0]][p] += 1
        elif name == "ATTACK":
            if self.can_use(t, p, 1) and args[3] in self.tri_neighbors(t):
                self.use(t, 1)
                self.units[args[3]][1 - p] = 0
                self.remaining[args[3]][1 - p] = 0
        elif name == "ADD_PATH":
            a, to = args[0], args[3]
            if self.can_use(t, p, 1) and to not in self.nb[a] and self.can_connect(a, to):
                self.use(t, 1)
                self.nb[a].add(to)
                self.nb[to].add(a)
                self.update_triangles()
        elif name == "REMOVE_PATH":
            a, to = args[0], args[3]
            if self.can_use(t, p, 1) and to in self.nb[a] and to not in t.corners:
                self.use(t, 1)
                self.nb[a].discard(to)
                self.nb[to].discard(a)
                self.update_triangles()

    def stats(self, p):
        units = sum(u[p] for u in self.units)
        tris = sum(1 for t in self.tris if t.owner == p)
        return units, tris


# ---------------------------------------------------------------------------
# bot の起動とやりとり
# ---------------------------------------------------------------------------

class Bot:
    def __init__(self, cmd):
        self.cmd = cmd
        self.proc = subprocess.Popen(shlex.split(cmd, posix=True), stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                     text=True, bufsize=1)
        self.stderr_lines = []
        threading.Thread(target=self._drain, daemon=True).start()

    def _drain(self):
        for line in self.proc.stderr:
            self.stderr_lines.append(line.rstrip())

    def ask(self, text):
        t0 = time.perf_counter()
        try:
            self.proc.stdin.write(text)
            self.proc.stdin.flush()
            line = self.proc.stdout.readline()
        except (BrokenPipeError, OSError):
            line = ""
        return line.rstrip("\n"), (time.perf_counter() - t0) * 1000

    def close(self):
        try:
            self.proc.stdin.close()
        except OSError:
            pass
        try:
            self.proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            self.proc.kill()


def play(map_path, cmds, league=1, turns=200, verbose=False):
    nodes, edges, units = load_map(map_path)
    board = Board(nodes, edges, units)
    bots = [Bot(c) for c in cmds]
    report = {
        "errors": [[], []], "not_available": [0, 0], "max_ms": [0.0, 0.0],
        "crash": [None, None], "end": "200ターン", "turns": 0, "cmd_count": [{}, {}],
    }
    first = True
    for turn in range(1, turns + 1):
        # 負けの判定(ターンの始め)
        lost = None
        total_tris = len(board.tris)
        for p in range(2):
            u, t = board.stats(p)
            _, ot = board.stats(1 - p)
            if u == 0 and t == 0:
                lost = (p, "ユニットも三角形もない")
            elif u == 1 and t == 0 and board.score[p] < board.score[1 - p]:
                lost = (p, "これ以上得点できない")
            elif ot >= total_tris * 0.8:
                lost = (p, "80%支配された")
            if lost:
                break
        if lost:
            report["end"] = f"ターン{turn}: プレイヤー{lost[0]}の負け({lost[1]})"
            break
        report["turns"] = turn
        tasks = [[], []]
        for p in range(2):
            text = (board.initial_input() if first else "") + board.turn_input(p, league)
            out, ms = bots[p].ask(text)
            if turn > 1:
                report["max_ms"][p] = max(report["max_ms"][p], ms)
            if out == "" and bots[p].proc.poll() is not None:
                report["crash"][p] = f"ターン{turn}で終了(終了コード {bots[p].proc.returncode})"
            elif out == "":
                report["crash"][p] = f"ターン{turn}で出力なし"
            ts, errs = board.parse(p, out, league)
            for kind, msg in errs:
                if kind == "NOT_AVAILABLE":
                    report["not_available"][p] += 1
                else:
                    report["errors"][p].append(f"t{turn} {kind} {msg}")
            for name, _ in ts:
                report["cmd_count"][p][name] = report["cmd_count"][p].get(name, 0) + 1
            tasks[p] = ts
            if verbose:
                print(f"t{turn} p{p} ({ms:.1f}ms): {out[:160]}")
        first = False
        if report["crash"][0] or report["crash"][1]:
            report["end"] = "bot が落ちた"
            break
        board.apply(tasks)
    report["score"] = list(board.score)
    report["final"] = [board.stats(0), board.stats(1)]
    for b in bots:
        b.close()
    report["stderr"] = [b.stderr_lines[-5:] for b in bots]
    # 練習相手の bot が中で例外を出した回数(落ちずに続けるが、直すべき不具合)
    report["strategy_errors"] = [sum("strategy error" in l for l in b.stderr_lines) for b in bots]
    return report


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")  # Windows でも日本語を化けさせない
    ap = argparse.ArgumentParser()
    ap.add_argument("--map", required=True)
    ap.add_argument("bot0")
    ap.add_argument("bot1")
    ap.add_argument("--league", type=int, default=1)
    ap.add_argument("--turns", type=int, default=200)
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    r = play(args.map, [args.bot0, args.bot1], args.league, args.turns, args.verbose)
    print(f"終わり方: {r['end']} / 進んだターン: {r['turns']}")
    print(f"点数: {r['score'][0]} - {r['score'][1]}  (ユニット, 三角形): {r['final'][0]} - {r['final'][1]}")
    for p in range(2):
        print(f"p{p}: 却下 {len(r['errors'][p])} / リーグ外 {r['not_available'][p]} / "
              f"最大応答 {r['max_ms'][p]:.1f}ms / 落ちた: {r['crash'][p]} / 受理 {r['cmd_count'][p]}")
        for e in r["errors"][p][:5]:
            print("   ", e)
        for e in r["stderr"][p]:
            print("    stderr:", e)
    bad = any(r["errors"]) or any(r["crash"])
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
