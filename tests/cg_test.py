"""CodinGame のテストゲームを API で回す(手元のシミュレーターではなく、本物のサーバーで対戦する)。

使い方(どのフォルダからでもよい):
    python tests/cg_test.py --list-opponents                   # 対戦できる相手の一覧(順位、リーグ、ボス)
    python tests/cg_test.py v3 --opponent boss                 # versions/v3/bot.cpp をボスと 1試合
    python tests/cg_test.py current --opponent Shymohn -n 2     # 作業中の bot.cpp、相手はニックネームで指定
    python tests/cg_test.py v3 --opponent 6839085 --opponent orangebird -n 4 --seed 12
    python tests/cg_test.py path/to/bot.cpp --name v4_try1 --opponent boss

  bot          current(bot.cpp)/ v3 / versions/v3 / ファイルのパス。言語は拡張子から(--lang C++ / Python3 で指定も可)
  --opponent   boss(自分のリーグのボス)/ lowest(自分のリーグの最下位のプレイヤー)/ agent_id /
               ニックネーム(--list-opponents の名前。大文字小文字は問わない)。複数指定すると順番に回す
  -n           試合数(既定 1)   --seed  マップの seed(game_options の seed=N)
  --wait       回数の上限に当たった時、止まらずに空くまで待つ
  --time-log   bot の時間の記録(TIME_LOG)を標準エラーに出させて送る。bot.cpp は書き換えず、送るソースだけをメモリの上で変える
               (v8 以降は先頭に `#define FC_TIME_LOG 1`、v5〜v7 は `static int TIME_LOG = 0;` を 1 に)。
               試合の後に、ログの標準エラーから 1ターンの ms(最大・1ターン目)と締め切りを過ぎた時間(over_us)を出す

自動で守るルール:
  - **テストゲームは全部合わせて 1時間に 30 回以内**(相手を問わない。全エージェント共通)。メインの作業フォルダの
    logs/cg_test_games.jsonl(git 管理外)に始めた試合を記録し、直近 1時間の数を数える。30 回なら止まる(--wait なら待つ)。
    記録の読み書きはロックファイルで1つずつ行うので、複数のエージェントが同時に使っても数え漏れない
  - CodinGame の制限(1分10回、5分20回、15分30回、1時間80回、1日600回): 始める前に GET /limits を見て、
    残りが 0 の窓があれば空くまで待つ。429 が返ったら Retry-After だけ待つ
  - ログはメインの作業フォルダの logs/test_<game_id>_<bot名>.log に保存する
トークンは ~/.config/codingame/token から読み、表示・出力・ファイルへの記載をしない。
"""

import argparse
import datetime
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402

API = "https://www.codingame.com/api/v1"
CHALLENGE = "fall-challenge-2026"
HOURLY_CAP = 30  # 全部合わせて 1時間にこの回数まで(ユーザーの指示)
WINDOW = 3600
LANGS = {".cpp": "C++", ".py": "Python3"}


def token():
    with open(os.path.expanduser("~/.config/codingame/token"), encoding="utf-8") as f:
        return f.read().strip()


class Api:
    def __init__(self):
        self._tok = token()

    def call(self, method, path, body=None):
        """(status, json, headers)。429 は Retry-After だけ待ってやり直す。"""
        while True:
            data = json.dumps(body).encode() if body is not None else None
            req = urllib.request.Request(API + path, data=data, method=method, headers={
                "Authorization": f"Bearer {self._tok}", "Content-Type": "application/json",
                "User-Agent": "fc2026-cg-test"})
            try:
                with urllib.request.urlopen(req, timeout=90) as r:
                    return r.status, json.loads(r.read().decode("utf-8") or "{}"), r.headers
            except urllib.error.HTTPError as e:
                try:
                    d = json.loads(e.read().decode("utf-8") or "{}")
                except ValueError:
                    d = {}
                if e.code == 429:
                    wait = int(e.headers.get("Retry-After") or d.get("retry_after_seconds") or 30)
                    print(f"  429 rate-limited({(d.get('rate_limit') or {}).get('name', '?')})。{wait} 秒待つ", flush=True)
                    time.sleep(wait + 1)
                    continue
                return e.code, d, e.headers
            except urllib.error.URLError as e:
                print(f"  通信エラー: {e.reason}。30 秒後にやり直す", flush=True)
                time.sleep(30)


# ---------------------------------------------------------------- 回数の記録(全エージェント共通)

def record_path():
    return os.path.join(simlib.logs_dir(), "cg_test_games.jsonl")


class FileLock:
    def __init__(self, path):
        self.path = path + ".lock"

    def __enter__(self):
        t0 = time.time()
        while True:
            try:
                self.fd = os.open(self.path, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
                return self
            except FileExistsError:
                # 10分以上残っているロックは、落ちたプロセスのものとみなす
                try:
                    if time.time() - os.path.getmtime(self.path) > 600:
                        os.remove(self.path)
                        continue
                except OSError:
                    pass
                if time.time() - t0 > 900:
                    sys.exit(f"ロックが取れない: {self.path}")
                time.sleep(1)

    def __exit__(self, *a):
        os.close(self.fd)
        try:
            os.remove(self.path)
        except OSError:
            pass


def read_records():
    p = record_path()
    if not os.path.exists(p):
        return []
    out = []
    with open(p, encoding="utf-8") as f:
        for line in f:
            try:
                out.append(json.loads(line))
            except ValueError:
                pass
    return out


def recent(records, now):
    return sorted(r["epoch"] for r in records if now - r["epoch"] < WINDOW)


def add_record(rec):
    with open(record_path(), "a", encoding="utf-8") as f:
        f.write(json.dumps(rec, ensure_ascii=False) + "\n")


# ---------------------------------------------------------------- 相手

def opponents(api):
    s, d, _ = api.call("GET", f"/challenges/{CHALLENGE}/opponents")
    if s != 200:
        sys.exit(f"相手の一覧が取れない: {s} {d.get('detail') or d.get('title')} {d.get('hint', '')}")
    return d.get("opponents", [])


def nick(o):
    return "自分" if o.get("me") else (o.get("nickname") or f"agent_{o.get('agent_id')}")


def resolve_opponent(spec, opps, league):
    """-> (API に送る値, 表示名, ボスか)。league は自分のリーグ。"""
    low = spec.lower()
    if low in ("boss", "default"):
        boss = [o for o in opps if o.get("boss") and o.get("league") == league]
        if not boss:
            others = ", ".join(f"{nick(o)}({o.get('league')})" for o in opps if o.get("boss"))
            sys.exit(f"{league} リーグにボスがいない(一覧のボス: {others or 'なし'})。"
                     "--opponent lowest で同じリーグの最下位のプレイヤーを指定できる")
        return boss[0]["agent_id"], nick(boss[0]), True
    if low == "me":
        return "me", "自分", True
    if low == "lowest":
        same = [o for o in opps if o.get("league") == league and not o.get("boss") and not o.get("me") and "rank" in o]
        if not same:
            sys.exit(f"{league} リーグのプレイヤーが一覧にいない")
        o = max(same, key=lambda o: o["rank"])
        return o["agent_id"], nick(o), False
    for o in opps:
        if str(o.get("agent_id")) == spec or (o.get("nickname") or "").lower() == low:
            return o["agent_id"], nick(o), bool(o.get("boss"))
    if spec.isdigit():
        return int(spec), spec, False  # 一覧に無い agent_id(最近のランキング戦の相手など)
    sys.exit(f"相手が見つからない: {spec}(--list-opponents で確かめる)")


# ---------------------------------------------------------------- bot

def resolve_bot(spec, name, lang):
    if spec in ("current", "bot"):
        path = os.path.join(simlib.REPO, "bot.cpp")
    elif re.fullmatch(r"(versions[/\\])?v\d+", spec):
        path = os.path.join(simlib.REPO, "versions", re.sub(r"^versions[/\\]", "", spec), "bot.cpp")
    else:
        path = os.path.abspath(spec)
    if not os.path.isfile(path):
        sys.exit(f"bot のファイルが無い: {spec}")
    if not name:
        parent = os.path.basename(os.path.dirname(path))
        name = parent if re.fullmatch(r"v\d+", parent) else (
            "current" if os.path.dirname(path) == simlib.REPO else os.path.splitext(os.path.basename(path))[0])
    lang = lang or LANGS.get(os.path.splitext(path)[1])
    if not lang:
        sys.exit("言語が分からない(--lang C++ など)")
    with open(path, encoding="utf-8") as f:
        return name, lang, f.read()


# ---------------------------------------------------------------- 1試合

def wait_cg_limits(api):
    s, d, _ = api.call("GET", f"/limits?challenge={CHALLENGE}")
    if s != 200:
        return
    full = [w for w in d.get("test_games", []) if w.get("remaining", 1) <= 0]
    if full:
        wait = max(w.get("resets_in_seconds", 30) for w in full)
        print(f"  CodinGame の制限 {', '.join(w['name'] for w in full)} が埋まっている。{wait} 秒待つ", flush=True)
        time.sleep(wait + 1)


def start_game(api, args, bot, lang, code, opp_value, opp_name, is_boss):
    """全体の回数を確かめてから 1試合始める。-> test_game_id"""
    while True:
        wait_cg_limits(api)
        with FileLock(record_path()):
            now = time.time()
            rec = recent(read_records(), now)
            if len(rec) >= HOURLY_CAP:
                wait = int(rec[0] + WINDOW - now) + 1
                if not args.wait:
                    sys.exit(f"直近1時間のテストゲームが {len(rec)} 回(上限 {HOURLY_CAP})。あと {wait} 秒で 1回空く。"
                             "待つなら --wait")
                ready = False
            else:
                body = {"language": lang, "code": code, "opponents": [opp_value]}
                if args.seed is not None:
                    body["game_options"] = f"seed={args.seed}"
                s, d, _ = api.call("POST", f"/challenges/{CHALLENGE}/test-games?wait=0", body)
                if s in (200, 202) and d.get("test_game_id"):
                    add_record({"time": datetime.datetime.now().astimezone().isoformat(timespec="seconds"),
                                "epoch": time.time(), "test_game_id": d["test_game_id"], "bot": bot,
                                "opponent": opp_name, "boss": is_boss, "by": "tests/cg_test.py"})
                    return d["test_game_id"]
                ready = True
        if not ready:
            print(f"  直近1時間が上限({HOURLY_CAP} 回)。{wait} 秒待つ", flush=True)
            time.sleep(wait)
            continue
        if s == 409 and d.get("test_game_id"):
            print(f"  別のテストゲーム {d['test_game_id']} が実行中。終わるのを待つ", flush=True)
            poll(api, d["test_game_id"])
            continue
        sys.exit(f"始められない: {s} {d.get('title')} {d.get('detail', '')} {d.get('hint', '')}")


def poll(api, gid):
    while True:
        s, d, _ = api.call("GET", f"/test-games/{gid}?wait=30&format=json")
        if s == 200 and d.get("status") in ("done", "failed"):
            return d
        if s not in (200, 202):
            return {"status": "failed", "failure": f"{s} {d.get('title')}", "hint": d.get("hint", "")}


def log_text(log):
    """format=json の log(dict)を、テキストのログ(format=text と同じ形。sim replay・log_stats が読める)にする。"""
    if isinstance(log, str):
        return log
    out = [f"game {log.get('game_id', '')}"]
    opts = (log.get("game_options") or "").splitlines()
    if opts:
        out.append("options: " + opts[0])
        out += ["    " + o for o in opts[1:]]
    out.append("agents:")
    for a in log.get("agents", []):
        extra = ["me"] if a.get("me") else []
        extra.append(f"agent_id {a.get('agent_id')}")
        if "rank" in a:
            extra.append(f"rank {a['rank']}")
        out.append(f"  {a.get('index')} {a.get('name')} ({', '.join(extra)})")
    for fr in log.get("frames", []):
        out.append(f"frame {fr['frame']}" + (f" agent {fr['agent']}" if "agent" in fr else ""))
        summ = (fr.get("summary") or "").splitlines()
        if summ:
            out.append("  summary: " + summ[0])
            out += ["      " + x for x in summ[1:]]
        if "stdout" in fr:
            out.append("  stdout: " + fr["stdout"])
        if fr.get("stderr"):
            err = fr["stderr"].splitlines()
            out.append("  stderr: " + (err[0] if err else ""))
            out += ["      " + x for x in err[1:]]
    out.append("result")
    sc = log.get("scores") or []
    out.append("  scores: " + " ".join(f"{i}={int(x)}" for i, x in enumerate(sc)))
    if "ranking" in log:
        out.append("  ranking (agent indexes, winner first): " + " ".join(map(str, log["ranking"])))
    for t in log.get("tooltips", []):
        out.append(f"  tooltips: frame {t.get('frame')}: {t.get('text')}")
    return "\n".join(out) + "\n"


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bot", nargs="?", default="current")
    ap.add_argument("--name", default="", help="ログのファイル名に使う bot の名前")
    ap.add_argument("--lang", default="")
    ap.add_argument("--opponent", action="append", default=[])
    ap.add_argument("-n", type=int, default=1)
    ap.add_argument("--seed", type=int)
    ap.add_argument("--wait", action="store_true")
    ap.add_argument("--list-opponents", action="store_true")
    ap.add_argument("--time-log", action="store_true", help="送るソースで TIME_LOG を有効にする(ファイルは変えない)")
    args = ap.parse_args()

    api = Api()
    s, ch, _ = api.call("GET", f"/challenges/{CHALLENGE}")  # セッションを開く(これが無いと limits が出ない)
    if s != 200:
        sys.exit(f"コンテストの情報が取れない: {s} {ch.get('detail') or ch.get('title')}")
    opps = opponents(api)
    if args.list_opponents:
        print(f"リーグ: {ch.get('league', '?')}")
        for o in opps:
            tag = "ボス" if o.get("boss") else ("自分" if o.get("me") else "")
            print(f"  {str(o.get('rank', '-')):>4}  {nick(o):24s} {o.get('league', ''):8s} agent_id {o['agent_id']}  {tag}")
        return 0
    if not args.opponent:
        sys.exit("--opponent を指定する(boss / agent_id / ニックネーム)")
    bot, lang, code = resolve_bot(args.bot, args.name, args.lang)
    if args.time_log:
        code = simlib.with_time_log_source(code)
        if code is None:
            sys.exit("この bot には時間の記録(TIME_LOG)が無い")
        if not args.name:
            bot += "_tl"
    targets = [resolve_opponent(o, opps, ch.get("league")) for o in args.opponent]
    rec = recent(read_records(), time.time())
    print(f"bot {bot}({lang})、{args.n} 試合、直近1時間のテストゲーム {len(rec)} / {HOURLY_CAP}")
    wins = 0
    for i in range(args.n):
        value, oname, is_boss = targets[i % len(targets)]
        gid = start_game(api, args, bot, lang, code, value, oname, is_boss)
        d = poll(api, gid)
        if d.get("status") != "done":
            print(f"game {gid} vs {oname}: 失敗 {d.get('failure', '')} {d.get('hint', '')}")
            continue
        text = log_text(d.get("log", ""))
        path = os.path.join(simlib.logs_dir(), f"test_{gid}_{bot}.log")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        m = re.search(r"scores: 0=(-?\d+) 1=(-?\d+)", text)
        won = bool(m) and int(m.group(1)) > int(m.group(2))
        wins += won
        turns = len(re.findall(r"^frame \d+ agent 0", text, re.M))
        errs = sorted({l.strip() for l in text.splitlines()
                       if re.search(r"\$0: |timeout|Unknown command|can't be applied|not available", l)})
        print(f"game {gid} vs {oname}: {'勝ち' if won else '負け'} {m.group(1) + ' - ' + m.group(2) if m else '?'}"
              f"(自分のターン {turns})  ログ: logs/{os.path.basename(path)}")
        for e in errs[:5]:
            print("    ", e)
        if args.time_log:
            # 自分の側の標準エラーだけ(相手の標準エラーはログに入らない)
            tl = simlib.parse_time_log(text)
            later = [x for x in tl if x[0] > 1]
            first = [x for x in tl if x[0] == 1]
            over = [int(m.group(1)) for x in later for m in [re.search(r"over_us (-?\d+)", x[4])] if m]
            if tl:
                worst = max(later, key=lambda x: x[1]) if later else None
                print(f"    時間: 記録 {len(tl)} ターン、1ターン目 {first[0][1] if first else '-'}ms、"
                      f"2ターン目以降の最大 {worst[1] if worst else '-'}ms(ターン {worst[0] if worst else '-'}、"
                      f"ユニット {worst[2] if worst else '-'})" + (f"、締め切りを過ぎた最大 {max(over)}µs" if over else ""))
        lim = (d.get("limits") or {}).get("test_games") or {}
        if lim:
            print(f"    CodinGame の残り: {lim.get('remaining')}({lim.get('name')})")
    print(f"{wins} / {args.n} 勝  直近1時間のテストゲーム {len(recent(read_records(), time.time()))} / {HOURLY_CAP}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
