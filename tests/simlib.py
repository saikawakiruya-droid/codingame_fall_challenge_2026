"""テストの道具の共通部分: フォルダの場所、WSL でのビルドと実行、bot の指定の解決、sim match の呼び出し。

- シミュレーターと bot は **WSL(Ubuntu)の g++ でビルドし、WSL の中で動かす**(Windows の exe はアプリ制御に止められることがあるため)。
  Windows の Python から呼ぶと `wsl -d Ubuntu --exec ...` を通す。Linux / WSL の Python から呼ぶとそのまま動かす
- ビルドした実行ファイルは WSL のホームの `~/.cache/fc2026_sim/bin/`(git の外)に、ソースのハッシュ付きの名前で置き、
  ソースが変わらなければ作り直さない
- 残すログと結果は「メインの作業フォルダ」(`git rev-parse --git-common-dir` の親)の `logs/` と `reports/` に置く。
  worktree から実行しても、worktree を片付けた時に消えない
"""

import csv
import hashlib
import os
import re
import subprocess
import sys
import threading
from collections import Counter

TESTS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(TESTS)  # このスクリプトがある checkout(worktree でもよい)
DISTRO = os.environ.get("FC2026_WSL_DISTRO", "Ubuntu")
ON_WINDOWS = os.name == "nt"

SPARRING = ["no_spawn", "no_move", "wait", "spawn_spam", "rush", "surround", "defend", "scatter",
            "random", "attack_spam", "remove_path", "add_path"]
MIMIC = ["mimic_spawner", "mimic_banker", "mimic_full_corner"]
# Gold 型のまね bot(evaluate.py --gold で足す。リーグ 3・--cg-compute で使う。sparring/README.md の「Gold 上位型」)
MIMIC_GOLD = ["mimic_gold", "mimic_gold_saver", "mimic_gold_strong"]
SIM_SOURCES = ["src/engine.cpp", "src/process.cpp", "src/cglog.cpp", "src/main.cpp",
               "src/engine.hpp", "src/process.hpp", "src/cglog.hpp", "src/java_random.hpp"]


def utf8_stdout():
    for s in (sys.stdout, sys.stderr):
        if hasattr(s, "reconfigure"):
            s.reconfigure(encoding="utf-8", errors="replace")


# ---------------------------------------------------------------- フォルダ

def _git_common_dir():
    try:
        out = subprocess.run(["git", "-C", REPO, "rev-parse", "--path-format=absolute", "--git-common-dir"],
                             capture_output=True, text=True, check=True).stdout.strip()
        return os.path.normpath(out)
    except (OSError, subprocess.CalledProcessError):
        pass
    # git が使えない(WSL から Windows の worktree を見た時など): .git ファイルを読む
    dotgit = os.path.join(REPO, ".git")
    if os.path.isdir(dotgit):
        return dotgit
    with open(dotgit, encoding="utf-8") as f:
        gitdir = f.read().split("gitdir:", 1)[1].strip()
    gitdir = from_windows_path(gitdir)
    common = os.path.join(gitdir, "commondir")
    if os.path.exists(common):
        with open(common, encoding="utf-8") as f:
            return os.path.normpath(os.path.join(gitdir, f.read().strip()))
    return gitdir


def main_folder():
    """メインの作業フォルダ(develop をチェックアウトしている本体)。ログと結果の置き場所。"""
    return os.path.dirname(_git_common_dir())


def logs_dir(*sub):
    p = os.path.join(main_folder(), "logs", *sub)
    os.makedirs(p, exist_ok=True)
    return p


def reports_dir(*sub):
    p = os.path.join(main_folder(), "reports", *sub)
    os.makedirs(p, exist_ok=True)
    return p


def from_windows_path(p):
    """WSL / Linux で動いている時、C:/x/y を /mnt/c/x/y にする。"""
    if not ON_WINDOWS:
        m = re.match(r"^([A-Za-z]):[\\/](.*)$", p)
        if m:
            return f"/mnt/{m.group(1).lower()}/" + m.group(2).replace("\\", "/")
    return p


def to_wsl(path):
    """Windows のパスを WSL の中から見たパスにする(Linux で動いている時はそのまま)。"""
    path = os.path.abspath(path)
    if not ON_WINDOWS:
        return path
    m = re.match(r"^([A-Za-z]):\\(.*)$", path)
    if not m:
        raise ValueError(f"WSL から見えないパス: {path}")
    return f"/mnt/{m.group(1).lower()}/" + m.group(2).replace("\\", "/")


# ---------------------------------------------------------------- WSL での実行

def wsl_cmd(args, cwd=None):
    """WSL の中で args を実行するためのコマンドライン(Linux ならそのまま)。cwd は WSL のパス。"""
    if not ON_WINDOWS:
        return list(args)
    cmd = ["wsl", "-d", DISTRO]
    if cwd:
        cmd += ["--cd", cwd]
    return cmd + ["--exec"] + list(args)


def wsl_run(args, cwd=None, check=False, **kw):
    kw.setdefault("capture_output", True)
    r = subprocess.run(wsl_cmd(args, cwd if ON_WINDOWS else None), text=True, encoding="utf-8", errors="replace",
                       cwd=None if ON_WINDOWS else cwd, **kw)
    if check and r.returncode != 0:
        raise RuntimeError(f"失敗: {' '.join(args)}\n{(r.stdout or '')[-2000:]}{(r.stderr or '')[-2000:]}")
    return r


_cache = None
_lock = threading.Lock()


def check_wsl():
    """WSL と g++ が使えるか。使えなければ理由を出して終了する。"""
    try:
        r = wsl_run(["g++", "--version"], timeout=180)
    except (OSError, subprocess.TimeoutExpired) as e:
        sys.exit(f"WSL({DISTRO})を起動できない: {e}\n外付けの D ドライブ(WSL の格納先)が接続されているか確かめる。")
    if r.returncode != 0:
        sys.exit(f"WSL({DISTRO})で g++ が動かない:\n{r.stdout}{r.stderr}\n"
                 "外付けの D ドライブ(WSL の格納先)が接続されているか、`sudo apt install g++` 済みかを確かめる。")


def cache_dir():
    """WSL の中のビルド置き場(Linux のパス)。"""
    global _cache
    with _lock:
        if _cache is None:
            r = wsl_run(["sh", "-c", 'd="${FC2026_SIM_CACHE:-$HOME/.cache/fc2026_sim}"; mkdir -p "$d/bin" "$d/tmp" && echo "$d"'],
                        check=True)
            _cache = r.stdout.strip().splitlines()[-1]
            if " " in _cache:
                raise RuntimeError("ビルド置き場のパスに空白がある(sim がコマンドを空白で区切るため使えない)。"
                                   "FC2026_SIM_CACHE で空白のない場所を指定する")
    return _cache


def _hash(paths):
    h = hashlib.sha256()
    for p in paths:
        with open(p, "rb") as f:
            h.update(os.path.basename(p).encode() + b"\0" + f.read())
    return h.hexdigest()[:12]


_build_locks = {}


def build(label, main_src, extra=(), flags=("-O2", "-std=c++17", "-pthread"), compile_extra=True):
    """main_src(と extra のソース。#include されるものもハッシュに入れる)を WSL の g++ でビルドし、
    WSL の中の実行ファイルのパスを返す。同じソースのものが既にあれば作り直さない。
    compile_extra=False なら extra はハッシュに入れるだけ(#include されるソース)。"""
    srcs = [main_src] + list(extra)
    out = f"{cache_dir()}/bin/{label}_{_hash(srcs)}"
    with _lock:
        lk = _build_locks.setdefault(out, threading.Lock())
    with lk:
        if wsl_run(["test", "-x", out]).returncode == 0:
            return out
        tmp = f"{out}.tmp{os.getpid()}"
        compile_srcs = [to_wsl(main_src)] + [to_wsl(s) for s in extra if compile_extra and s.endswith(".cpp")]
        print(f"  build {label} ...", flush=True)
        wsl_run(["g++", *flags, "-o", tmp, *compile_srcs], check=True)
        wsl_run(["mv", "-f", tmp, out], check=True)
    return out


def sim_sources():
    return [os.path.join(REPO, "simulator", s) for s in SIM_SOURCES]


def build_sim():
    srcs = sim_sources()
    return build("sim", srcs[0], srcs[1:])


def build_tool(label, cpp):
    """シミュレーターのソースを #include する道具(mimic_compare など)。シミュレーターのソースもハッシュに入れる。"""
    return build(label, os.path.abspath(cpp), sim_sources(), compile_extra=False)


# ---------------------------------------------------------------- bot の指定

def versions():
    d = os.path.join(REPO, "versions")
    vs = [v for v in os.listdir(d) if re.fullmatch(r"v\d+", v) and os.path.exists(os.path.join(d, v, "bot.cpp"))]
    return sorted(vs, key=lambda v: int(v[1:]))


class Bot:
    """name: 表に出す名前、src: C++ のソース、args: 実行ファイルに付ける引数。"""

    def __init__(self, name, src, args="", flags=None):
        self.name, self.src, self.args = name, src, args
        self.flags = flags  # None: build() の既定(-O2)。CG_FLAGS なら CodinGame と同じ最適化なしのビルド
        self.exe = None

    def command(self):
        if self.exe is None:
            stem = "sparring" if self.src.endswith("sparring.cpp") else "mimic" if self.src.endswith("mimic.cpp") \
                else re.sub(r"[^A-Za-z0-9_]", "_", self.name)
            if self.flags is None:
                self.exe = build(stem, self.src)
            else:
                self.exe = build(stem + "_cgb", self.src, flags=self.flags)
        return self.exe + (" " + self.args if self.args else "")

    def sha(self):
        return _hash([self.src])


def resolve_bot(spec, name=None):
    """'v3'、'current'(bot.cpp)、'mimic_spawner'、'spawn_spam'、'path/to/bot.cpp' を Bot にする。
    'name=spec' の形なら name を表の名前にする。"""
    if "=" in spec.split()[0] and not os.path.exists(spec):
        name, spec = spec.split("=", 1)
    # 自分の bot に引数を付ける(手元の調整用。例: "v4_pred6=bot.cpp W_PRED=60"。引数は bot の main が読む)
    base, _, extra = spec.partition(" ")
    if re.fullmatch(r"v\d+", base):
        p = os.path.join(REPO, "versions", base, "bot.cpp")
        if not os.path.exists(p):
            sys.exit(f"versions/{base}/bot.cpp が無い")
        return Bot(name or base, p, extra)
    if base in ("current", "bot", "bot.cpp"):
        return Bot(name or "current", os.path.join(REPO, "bot.cpp"), extra)
    if base.endswith(".cpp") and os.path.exists(base) and not base.endswith(("mimic.cpp", "sparring.cpp")):
        p = os.path.abspath(base)
        parent = os.path.basename(os.path.dirname(p))
        default = parent if re.fullmatch(r"v\d+", parent) else os.path.splitext(os.path.basename(p))[0]
        return Bot(name or default, p, extra)
    if spec in MIMIC or base.startswith("mimic_"):
        # まね bot のどの style でも(mimic_silver など。"mimic_silver --set wPred0=0" のように引数を足してもよい)
        return Bot(name or spec.replace(" --set ", "_").replace(" ", "_"),
                   os.path.join(REPO, "sparring", "mimic.cpp"), f"--style {spec}")
    if base in SPARRING:
        return Bot(name or spec.replace(" --seed ", "_s").replace(" ", "_"),
                   os.path.join(REPO, "sparring", "sparring.cpp"), "--style " + spec)
    if spec.endswith(".cpp") and os.path.exists(spec):
        p = os.path.abspath(spec)
        parent = os.path.basename(os.path.dirname(p))
        default = parent if re.fullmatch(r"v\d+", parent) else os.path.splitext(os.path.basename(p))[0]
        return Bot(name or default, p)
    if spec.endswith(".py"):
        sys.exit("Python の bot は対戦テストに使わない(C++ どうしで行う)")
    sys.exit(f"bot の指定が分からない: {spec}(v1 / current / mimic_spawner / spawn_spam / path/to/bot.cpp)")


def cg_compute(bot):
    """CodinGame 相当の計算量にした Bot を返す(evaluate.py --cg-compute)。
    CodinGame は C++ を最適化なしでコンパイルするので、1ターンの計算は手元(-O2)の約 1/17、
    `#pragma GCC optimize("O3")` のある bot で約 1/8(2026-11-05、v5 の TIME_LOG で測った。versions/v5/README.md)。
    - TIME_SCALE を読む bot(v5 以降): TIME_SCALE=12(pragma なしなら 6)。1ターン目の持ち時間も縮む
    - SEARCH_MS だけ読む bot(v3・v4。pragma なし): SEARCH_MS=2(1ターン目の 400ms は変えられない)
    - まね bot: --set searchMs=4(1ターン目は 400ms のまま)
    - 練習相手(sparring)と v1・v2: 時間を使わないので、そのまま"""
    src = open(bot.src, encoding="utf-8", errors="replace").read()
    if bot.src.endswith("mimic.cpp"):
        extra = "--set searchMs=4"
    elif '"TIME_SCALE"' in src:
        extra = "TIME_SCALE=" + ("12" if "#pragma GCC optimize" in src else "6")
    elif '"SEARCH_MS"' in src:
        extra = "SEARCH_MS=" + ("4" if "#pragma GCC optimize" in src else "2")
    else:
        return bot
    return Bot(bot.name, bot.src, (bot.args + " " + extra).strip(), flags=bot.flags)


# CodinGame は C++ を最適化のフラグなしでコンパイルする(-O0。bot の中の `#pragma GCC optimize` だけが効く)
CG_FLAGS = ("-std=c++17", "-pthread")


def cg_build(bot):
    """CodinGame と同じく最適化のフラグなし(CG_FLAGS)でビルドする Bot を返す(tests/timing.py --cg-build)。
    実行ファイルの名前に _cgb が付き、-O2 のものとは別に置く。"""
    return Bot(bot.name, bot.src, bot.args, flags=CG_FLAGS)


def time_log(bot):
    """bot.cpp を書き換えずに、1ターンの時間の記録(TIME_LOG)を標準エラーに出させる Bot を返す。
    v5 以降の bot は引数 TIME_LOG=1 を読む。それより前の bot はそのまま(時間の記録が無い)。
    CodinGame のテストゲームでは引数を渡せないので、tests/cg_test.py --time-log が送るソースを
    メモリの上で変える(with_time_log_source)。"""
    src = open(bot.src, encoding="utf-8", errors="replace").read()
    if '"TIME_LOG"' not in src:
        return bot
    return Bot(bot.name, bot.src, (bot.args + " TIME_LOG=1").strip(), flags=bot.flags)


def with_time_log_source(code):
    """CodinGame に送るソースで、時間の記録を有効にしたもの(ファイルは書かない)。
    v8 以降は先頭に `#define FC_TIME_LOG 1` を足す(bot.cpp が `#ifndef FC_TIME_LOG` で既定 0 にしている)。
    v5〜v7 は `static int TIME_LOG = 0;` の行を 1 にする。どちらも無ければ None。"""
    if "FC_TIME_LOG" in code:
        return "#define FC_TIME_LOG 1\n" + code
    new, k = re.subn(r"static int TIME_LOG = 0;", "static int TIME_LOG = 1;", code, count=1)
    return new if k else None


TIME_RE = re.compile(r"turn (\d+) ms (\d+(?:\.\d+)?)(?: units (\d+))?(?: evals (\d+))?")


def parse_time_log(text):
    """TIME_LOG の行(「turn N ms M units U evals E ...」)を [(turn, ms, units, evals, 行), ...] にする。"""
    out = []
    for line in text.splitlines():
        m = TIME_RE.search(line)
        if m:
            out.append((int(m.group(1)), float(m.group(2)), int(m.group(3) or 0), int(m.group(4) or 0), line.strip()))
    return out


# ---------------------------------------------------------------- sim match

CSV_FIELDS = ["seed", "a_seat", "score_a", "score_b", "winner", "end", "loser", "turns", "frames", "max_ms_a", "max_ms_b"]


def run_match(sim, a_cmd, b_cmd, n, seed, league, csv_path, threads=4, log_dir=None, timeouts=None, with_stderr=False):
    """sim match を WSL で回し、csv_path(Windows / Linux のパス)に 1試合1行の CSV を書いて、その行を返す。
    timeouts: None(sim の既定 5000/1000ms)、'cg'(CodinGame と同じ 1000/50ms)、(first, turn)。

    並列は sim の --threads に任せる(1プロセスの中で threads 試合を同時に回す)。
    以前は Linux 版の sim で --threads 2 以上にすると、別の試合の bot にパイプが漏れて試合が終わらなくなることがあり
    (2026-11-04)、ここで「--threads 1 を seed を分けて複数プロセス」にして避けていた。
    simulator/src/process.cpp を直した(パイプを O_CLOEXEC で作る、bot をプロセスグループごと止める)ので元に戻した。
    念のため 1時間で終わらなければ止めて例外にする。"""
    tmp = csv_path + ".tmp"
    args = [sim, "match", "--a", a_cmd, "--b", b_cmd, "-n", str(n), "--seed", str(seed), "--league", str(league),
            "--threads", str(max(1, threads)), "--csv", to_wsl(tmp), "--quiet"]
    if log_dir:
        args += ["--log-dir", to_wsl(log_dir)]
        if with_stderr:
            args += ["--stderr"]
    if timeouts == "cg":
        args += ["--cg-time"]
    elif timeouts:
        args += ["--timeout-first", str(timeouts[0]), "--timeout", str(timeouts[1])]
    try:
        r = wsl_run(args, cwd=cache_dir(), timeout=3600)
    except subprocess.TimeoutExpired:
        raise RuntimeError(f"{a_cmd} vs {b_cmd}: 1時間で終わらない")
    errors = [l for l in (r.stderr or "").splitlines() if l.startswith("error:")]
    rows = []
    if os.path.exists(tmp):
        with open(tmp, encoding="utf-8") as f:
            rows = list(csv.DictReader(f))
    if errors or len(rows) != 2 * n:
        if os.path.exists(tmp):
            os.remove(tmp)
        msg = Counter(errors).most_common(3)
        raise RuntimeError(f"{a_cmd} vs {b_cmd}: {len(rows)} 試合(期待 {2 * n})。{msg}\n{(r.stdout or '')[-800:]}")
    os.replace(tmp, csv_path)
    return rows


def end_kind(row, me="A"):
    """me 側から見た終わり方。"""
    e = row["end"].lower()
    loser = row["loser"]
    if not loser:
        w = row["winner"]
        return "200ターン 引き分け" if w == "draw" else ("200ターン 勝ち" if w == me else "200ターン 負け")
    side = "相手" if loser != me else "自分"
    if "dominated" in e:
        k = "80%支配された"
    elif "no units or triangles" in e:
        k = "全滅"
    elif "score any more" in e:
        k = "得点不能"
    elif "timeout" in e:
        k = "時間切れ"
    else:
        k = "その他(" + row["end"] + ")"
    return f"{side}が{k}"


def default_threads():
    return max(1, (os.cpu_count() or 4) // 2)
