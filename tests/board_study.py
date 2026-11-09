"""盤面の局所的な特徴と勝ち負けの関係を、ゲームのログ(ランキング戦・テストゲーム・シミュレーター)から調べる(v6 の盤面評価の材料)。

ログを tests/log_replay.cpp(--dump)で最初から再生し、各ターン開始時の盤面から、両方のプレイヤーについて
下の特徴を数える。その「自分 - 相手」の差で、そのプレイヤーが勝ったかをロジスティック回帰で説明し、
ターンの区間ごとに、特徴 1 つあたりの重み(勝ちやすさの対数オッズ)と、特徴 1 つだけでの当てやすさ(AUC)を出す。

使い方(どのフォルダからでもよい):
    python tests/board_study.py                                   # 既定: v4 の Gold のランキング戦 + v5 のランキング戦
    python tests/board_study.py --glob "battle_v5_*.log"
    python tests/board_study.py <ログ or フォルダ> ... --agent 6849502
    python tests/board_study.py --out reports/2026-11-06_v6_board_study.md   # 結果を Markdown にも書く

特徴(プレイヤー p、相手 q、ターン開始時の盤面。v6 の bot の手順 7 の点数と同じ定義。bot.cpp の evalBoard):
    tri        p が持っている三角形
    tri_risk   p の三角形のうち、q が次のターンに 3 つの角すべてを取れうるもの
               (角 c で、q が次のターンに c に置けるユニット = c とその隣の q のユニット全部 が、c の p のユニットより多い)
    tri_near   p がまだ持っていない、p が取れる三角形のうち、3 つの角すべてで p が次のターンに上回れうるもの
               (角が p の家、または c とその隣の p のユニット全部 > c の q のユニット)
    units      p のユニット数
    sur_can    q がこのターンの動きと SPAWN で、実際に囲める p のユニット(ホールの条件で確かめる。下の sur_can())
    sur_risk   q が次のターンに囲みうる p のユニット(v5 の W_RISK と同じ: 家 h の隣のどの家 v でも、
               v の q のユニット + v の隣で一番多い q のユニット > v の p のユニット)
    atk_risk   q の三角形で、3 つの角すべてに q のユニットがいるもの(次のターン ATTACK できる)の角の隣の家にいる p のユニット
    atk_pow    p が次のターン ATTACK できる三角形の角の隣にいる、q のユニットが一番多い家のユニット数
    houses     p の家の数
    spawnable  p が持っている三角形の角に、q のユニットが 2 歩以内にいないもの(安全に SPAWN できる)
    ready      誰のものでもなく、p が取れる三角形(使った後に角が空いて、取り直せるもの)
    contest    角のある家(三角形の角になっている家)のうち、p の届く数(その家と隣の p のユニット)が q より多い家
    score      p の点数(盤面の特徴ではないが、比べるために入れる)
"""

import argparse
import fnmatch
import json
import math
import os
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import simlib  # noqa: E402
from log_stats import me_agent  # noqa: E402

FEATURES = ["tri", "tri_risk", "tri_near", "units", "sur_risk", "sur_can", "atk_risk", "atk_pow", "houses", "spawnable",
            "ready", "contest", "score"]
BUCKETS = [(1, 4), (5, 8), (9, 12), (13, 18), (19, 30), (31, 200)]


def features(b, p):
    q = 1 - p
    units = b["units"]
    nb = b["nb"]
    tris = b["tri"]
    n = len(units)
    mu = [u[p] for u in units]
    ou = [u[q] for u in units]
    reach_me = [mu[v] + sum(mu[w] for w in nb[v]) for v in range(n)]
    reach_op = [ou[v] + sum(ou[w] for w in nb[v]) for v in range(n)]

    def owner(h, a, o):
        if nb[h]:
            if all(a[v] > o[v] for v in nb[h]):
                return 0
            if all(o[v] > a[v] for v in nb[h]):
                return 1
        return 0 if a[h] > o[h] else 1 if o[h] > a[h] else -1

    own = [owner(h, mu, ou) for h in range(n)]
    f = dict.fromkeys(FEATURES, 0)
    f["units"] = sum(mu)
    f["houses"] = sum(1 for o in own if o == 0)
    f["score"] = b["score"][p]
    # 2 歩以内の q のユニット
    near_op = [False] * n
    for h in range(n):
        if ou[h] or any(ou[v] for v in nb[h]) or any(ou[w] for v in nb[h] for w in nb[v]):
            near_op[h] = True
    corner = [False] * n
    atk_houses_q = set()
    atk_houses_p = set()
    for t in tris:
        c = t[:3]
        o = t[3]
        can = t[4 + p]
        for x in c:
            corner[x] = True
        if o == p:
            f["tri"] += 1
            if all(reach_op[x] > mu[x] for x in c):
                f["tri_risk"] += 1
            if not any(near_op[x] for x in c):
                f["spawnable"] += 1
            if all(mu[x] >= 1 for x in c):
                for x in c:
                    atk_houses_p.update(nb[x])
        else:
            if (o == q or can) and all(own[x] == 0 or reach_me[x] > ou[x] for x in c):
                f["tri_near"] += 1
            if o == -1 and can:
                f["ready"] += 1
            if o == q and all(ou[x] >= 1 for x in c):
                for x in c:
                    atk_houses_q.update(nb[x])
    f["atk_risk"] = sum(mu[h] for h in atk_houses_q)
    f["atk_pow"] = max([ou[h] for h in atk_houses_p] + [0])
    for h in range(n):
        if not mu[h] or not nb[h]:
            continue
        if all(ou[v] + max([ou[w] for w in nb[v]] + [0]) > mu[v] for v in nb[h]):
            f["sur_risk"] += mu[h]
    f["contest"] = sum(1 for h in range(n) if corner[h] and reach_me[h] > reach_op[h])
    spawn_op = [0] * n  # q の三角形 1 つにつき、角に 1 体 SPAWN できる
    for t in tris:
        if t[3] == q:
            for x in t[:3]:
                spawn_op[x] += 1
    for h in range(n):
        if mu[h] and sur_can(h, nb, mu, ou, spawn_op):
            f["sur_can"] += mu[h]
    return f


def sur_can(h, nb, mu, ou, spawn_op):
    """q がこのターンの動き(1 歩)と SPAWN で、家 h の p のユニットを囲めるか(v6 の bot の surroundable と同じ)。
    h の隣の家 v それぞれに mu[v] + 1 体の q のユニットが要る。q のユニットは今いる家 w から、w か w の隣に行ける。
    要る数を全部満たせるかを、ホールの条件(隣の家のどの組 S でも、S に届く q のユニット ≥ S で要る数)で確かめる。
    SPAWN は、角が S にある q の三角形 1 つにつき 1 体と数える(同じ三角形の 2 つの角が S にあると多めに数える)"""
    vs = nb[h]
    if not vs:
        return False
    k = len(vs)
    src = []  # v ごとの、届く q のユニットがいる家の集合
    for v in vs:
        src.append({w for w in [v] + nb[v] if ou[w] > 0})
    for m in range(1, 1 << k):
        need = 0
        sup = set()
        sp = 0
        for i in range(k):
            if m >> i & 1:
                need += mu[vs[i]] + 1
                sup |= src[i]
                sp += spawn_op[vs[i]]
        if sum(ou[w] for w in sup) + sp < need:
            return False
    return True


def auc(xs, ys):
    """xs の大きい方が勝ち(ys=1)になりやすいかの AUC(同点は 0.5)。"""
    pos = [x for x, y in zip(xs, ys) if y]
    neg = [x for x, y in zip(xs, ys) if not y]
    if not pos or not neg:
        return float("nan")
    allv = sorted(set(xs))
    rank = {}
    # 順位の平均で計算する(同点込み)
    srt = sorted(xs)
    i = 0
    while i < len(srt):
        j = i
        while j < len(srt) and srt[j] == srt[i]:
            j += 1
        rank[srt[i]] = (i + j + 1) / 2
        i = j
    del allv
    rs = sum(rank[x] for x in pos)
    return (rs - len(pos) * (len(pos) + 1) / 2) / (len(pos) * len(neg))


def logistic(X, y, l2=1.0, iters=200):
    """切片なし(差の特徴なので左右対称)のロジスティック回帰。ニュートン法。X は標準化済み。"""
    import numpy as np
    X = np.asarray(X, float)
    y = np.asarray(y, float)
    w = np.zeros(X.shape[1])
    for _ in range(iters):
        z = X @ w
        pr = 1 / (1 + np.exp(-z))
        g = X.T @ (pr - y) + l2 * w
        H = (X * (pr * (1 - pr))[:, None]).T @ X + l2 * np.eye(X.shape[1])
        step = np.linalg.solve(H, g)
        w -= step
        if np.abs(step).max() < 1e-8:
            break
    pr = 1 / (1 + np.exp(-(X @ w)))
    ll = float(np.mean(y * np.log(pr + 1e-12) + (1 - y) * np.log(1 - pr + 1e-12)))
    acc = float(np.mean((pr > 0.5) == (y > 0.5)))
    return w, ll, acc


def main():
    simlib.utf8_stdout()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--glob", default="", help="logs/ の中のファイル名(既定: battle_v4_*.log と battle_v5_*.log)")
    ap.add_argument("--agent", type=int, default=0, help="自分の agent_id がこれの CodinGame のログだけ")
    ap.add_argument("--no-gold-filter", action="store_true",
                    help="既定では battle_v4 は Gold の agent_id 6849502 のものだけにする。これで外す")
    ap.add_argument("--features", default=",".join(FEATURES), help="回帰に使う特徴(カンマ区切り)")
    ap.add_argument("--out", default="", help="結果を Markdown で保存するファイル")
    args = ap.parse_args()

    logs = simlib.logs_dir()
    paths = []
    srcs = args.paths or [logs]
    pats = [args.glob] if args.glob else ["battle_v4_*.log", "battle_v5_*.log"]
    for s in srcs:
        if os.path.isdir(s):
            for fn in sorted(os.listdir(s)):
                if fn.endswith(".log") and any(fnmatch.fnmatch(fn, pt) for pt in pats):
                    paths.append(os.path.join(s, fn))
        else:
            paths.append(s)
    keep = []
    for pth in paths:
        a = me_agent(pth)
        if args.agent and a != args.agent:
            continue
        if not args.agent and not args.no_gold_filter and os.path.basename(pth).startswith("battle_v4_") and a != 6849502:
            continue
        keep.append(pth)
    print(f"ログ {len(keep)} 本")
    exe = simlib.build_tool("log_replay", os.path.join(simlib.TESTS, "log_replay.cpp"))
    dump = os.path.join(simlib.logs_dir("board_study"), "dump.jsonl")
    rows = []
    events = {}  # (file, turn, player) -> そのターンの手の後の事件(lost = 囲まれた自分, attacked = 自分の ATTACK で倒した数)
    for i in range(0, len(keep), 60):  # コマンドラインが長くなりすぎないよう分ける
        chunk = keep[i:i + 60]
        r = simlib.wsl_run([exe, "--dump", simlib.to_wsl(dump)] + [simlib.to_wsl(p) for p in chunk])
        if r.returncode != 0:
            sys.exit("log_replay が失敗した\n" + (r.stderr or "")[-1000:])
        with open(dump, encoding="utf-8") as f:
            for line in f:
                rows.append(json.loads(line))
        import csv
        import io
        for e in csv.DictReader(io.StringIO(r.stdout)):
            events[(e["file"], int(e["turn"]), int(e["player"]))] = (int(e["lost"]), int(e["attacked_units"]))
    games = {r["file"] for r in rows}
    print(f"盤面 {len(rows)}(試合 {len(games)})")

    feats = [x.strip() for x in args.features.split(",") if x.strip()]
    data = defaultdict(list)  # バケット -> [(diff dict, win)]
    for b in rows:
        if b["result"] == "draw":
            continue
        f0 = features(b, 0)
        f1 = features(b, 1)
        win0 = b["result"] == "win"
        for lo, hi in BUCKETS:
            if lo <= b["turn"] <= hi:
                d = {k: f0[k] - f1[k] for k in FEATURES}
                data[(lo, hi)].append((d, 1 if win0 else 0, f0, f1))
                data[(lo, hi)].append(({k: -v for k, v in d.items()}, 0 if win0 else 1, f1, f0))
                break

    import numpy as np
    out = []
    out.append(f"ログ {len(keep)} 本、試合 {len(games)}、盤面 {len(rows)}。各盤面を両方のプレイヤーから数える(行は 2 倍)\n")
    out.append("## 特徴 1 つでの AUC(自分 - 相手 の差が大きいほど勝つか。0.5 = 無関係)\n")
    out.append("| ターン | 行 | " + " | ".join(FEATURES) + " |")
    out.append("|---|---|" + "---|" * len(FEATURES))
    for bk in BUCKETS:
        D = data.get(bk, [])
        if not D:
            continue
        ys = [y for _, y, _, _ in D]
        cells = [f"{auc([d[k] for d, _, _, _ in D], ys):.2f}" for k in FEATURES]
        out.append(f"| {bk[0]}〜{bk[1]} | {len(D)} | " + " | ".join(cells) + " |")
    out.append("\n## 平均(勝った側 / 負けた側)\n")
    out.append("| ターン | " + " | ".join(FEATURES) + " |")
    out.append("|---|" + "---|" * len(FEATURES))
    for bk in BUCKETS:
        D = data.get(bk, [])
        if not D:
            continue
        cells = []
        for k in FEATURES:
            w = [f0[k] for _, y, f0, _ in D if y]
            l = [f0[k] for _, y, f0, _ in D if not y]
            cells.append(f"{np.mean(w):.1f} / {np.mean(l):.1f}")
        out.append(f"| {bk[0]}〜{bk[1]} | " + " | ".join(cells) + " |")
    out.append(f"\n## ロジスティック回帰(特徴: {', '.join(feats)})\n")
    out.append("重みは「その特徴が 1 増えた時の勝ちの対数オッズ」(標準化を戻した値)。右に、tri の重みを 10 とした比も出す\n")
    out.append("| ターン | 行 | 対数尤度 | 正解率 | " + " | ".join(feats) + " |")
    out.append("|---|---|---|---|" + "---|" * len(feats))
    ratio_rows = []
    for bk in BUCKETS:
        D = data.get(bk, [])
        if len(D) < 50:
            continue
        X = np.array([[d[k] for k in feats] for d, _, _, _ in D], float)
        y = np.array([yy for _, yy, _, _ in D], float)
        sd = X.std(axis=0)
        sd[sd == 0] = 1
        w, ll, acc = logistic(X / sd, y)
        raw = w / sd
        out.append(f"| {bk[0]}〜{bk[1]} | {len(D)} | {ll:.3f} | {acc:.2f} | " + " | ".join(f"{v:+.3f}" for v in raw) + " |")
        if "tri" in feats and abs(raw[feats.index("tri")]) > 1e-9:
            t = raw[feats.index("tri")]
            ratio_rows.append(f"| {bk[0]}〜{bk[1]} | " + " | ".join(f"{10 * v / t:+.1f}" for v in raw) + " |")
    if ratio_rows:
        out.append("\n### tri = 10 とした比\n")
        out.append("| ターン | " + " | ".join(feats) + " |")
        out.append("|---|" + "---|" * len(feats))
        out += ratio_rows
    # 当たり具合: 「囲まれうる」「ATTACK されうる」「取られうる」が、次のターンに本当にどれだけ起きたか
    by_ft = {(b["file"], b["turn"]): b for b in rows}
    cal = defaultdict(lambda: [0, 0, 0, 0, 0, 0, 0])  # sur_risk, lost, atk_risk, attacked, tri_risk, tri_lost, sur_can
    for b in rows:
        nx = by_ft.get((b["file"], b["turn"] + 1))
        for p in (0, 1):
            ev = events.get((b["file"], b["turn"], p))
            evq = events.get((b["file"], b["turn"], 1 - p))
            if not ev or not evq or not nx:
                continue
            f = features(b, p)
            mu = [u[p] for u in b["units"]]
            ou = [u[1 - p] for u in b["units"]]
            reach_op = [ou[v] + sum(ou[w] for w in b["nb"][v]) for v in range(len(mu))]
            lost_t = 0
            for k, t in enumerate(b["tri"]):
                if (t[3] == p and all(reach_op[x] > mu[x] for x in t[:3]) and k < len(nx["tri"])
                        and nx["tri"][k][3] == 1 - p):
                    lost_t += 1
            for lo, hi in BUCKETS:
                if lo <= b["turn"] <= hi:
                    c = cal[(lo, hi)]
                    c[0] += f["sur_risk"]
                    c[1] += ev[0]
                    c[2] += f["atk_risk"]
                    c[3] += evq[1]
                    c[4] += f["tri_risk"]
                    c[5] += lost_t
                    c[6] += f["sur_can"]
                    break
    out.append("\n## 当たり具合(次のターンに本当に起きた数 ÷ 特徴の数)\n")
    out.append("lost = 囲まれて失ったユニット(囲まれうる家以外で失った分も含む)、attacked = 相手の ATTACK で失ったユニット、"
               "tri_lost = tri_risk の三角形のうち次のターンに相手のものになった数\n")
    out.append("| ターン | sur_can | lost / sur_can | sur_risk | lost | lost / sur_risk | atk_risk | attacked | attacked / atk_risk | tri_risk | tri_lost | 比 |")
    out.append("|---|---|---|---|---|---|---|---|---|---|---|---|")
    for bk in BUCKETS:
        c = cal.get(bk)
        if not c:
            continue
        r = lambda a, b: f"{a / b:.2f}" if b else "-"
        out.append(f"| {bk[0]}〜{bk[1]} | {c[6]} | {r(c[1], c[6])} | {c[0]} | {c[1]} | {r(c[1], c[0])} | {c[2]} | {c[3]} | {r(c[3], c[2])} "
                   f"| {c[4]} | {c[5]} | {r(c[5], c[4])} |")
    text = "\n".join(out)
    print(text)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            f.write("# 盤面の特徴と勝ち負け(tests/board_study.py)\n\n" + text + "\n")
        print(f"\n保存: {args.out}")


if __name__ == "__main__":
    main()
