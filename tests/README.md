# テストの入口

bot のテストは、すべてこのリポジトリのスクリプトを実行して行う。その場でコマンドを組み立てたり、一時フォルダにスクリプトを書いたりしない。足りない道具は、まずここにスクリプトとして足す。

## 共通の約束

- **シミュレーターと bot は WSL(Ubuntu の g++)でビルドし、WSL の中で動かす。** Windows の Python から実行しても、スクリプトが `wsl -d Ubuntu --exec ...` を通す(`simlib.py`)。Windows でビルドした新しい exe はアプリ制御に止められることがあるため。止められても、ファイル名や場所を変えて回避しない
- ビルドは自動。実行ファイルは WSL のホームの `~/.cache/fc2026_sim/bin/` に、ソースのハッシュ付きの名前で置く(git の外)。ソースが変わらなければ作り直さない
- WSL が起動しない時は、外付けの D ドライブ(WSL の格納先)が接続されているかを確かめる。`wsl -d Ubuntu -- g++ --version` で確認できる
- **ログと結果はメインの作業フォルダ**(develop をチェックアウトしている本体。`git rev-parse --git-common-dir` の親)の `logs/`・`reports/` に置く。worktree から実行しても、worktree を片付けた時に消えない
- どのスクリプトも、どのフォルダから実行してもよい。bot の指定は共通: `v3`(`versions/v3/bot.cpp`)、`current`(作業中の `bot.cpp`)、`mimic_spawner` などのまね bot、`spawn_spam` などの練習相手、`path/to/bot.cpp`、`名前=path/to/bot.cpp`
- 対戦テストは C++ の bot どうしで行う。Python 版は読む用で、動かさない
- このフォルダは、プロジェクトのコード(`bot.cpp`、`simulator/src/`、`sparring/*.cpp`)をパスで参照するだけで、変更しない。フォルダごと外しても bot とシミュレーターは動く

## 一覧

| テスト | 何を確かめるか | 実行 | 結果の置き場所 |
|---|---|---|---|
| シミュレーターの検証 | シミュレーターが審判と同じ結果を出すか(エンジンのユニットテスト 90 チェック、CodinGame のログの再生、seed からのマップ生成、C++ どうしの試合が最後まで動いて再生できるか) | `python simulator/tests/run_tests.py` | 画面のみ。詳しくは [simulator/tests/README.md](../simulator/tests/README.md) |
| 練習相手の検証 | 練習相手 12 種類が落ちずに動き、審判に却下されるコマンドを出さないか | `python sparring/tests/sim_check.py [--league 2] [-n 5] [--opponent v2]` | `logs/sparring_check/`。[sparring/tests/README.md](../sparring/tests/README.md) |
| まね bot の一致率 | まね bot が、まねた上位プレイヤーと同じ手を出すか(実際のログの各ターンで比べる) | `python tests/mimic_compare.py mimic_spawner [--players Arnaud.Net]` | 画面のみ |
| 総当たり | 全 bot(v1、v2、まね bot 3、練習相手 12 の 17 個。`--add v3` で追加)どうしの勝率表・順位表 | `python tests/round_robin.py [--league 2] [-n 20]` | `logs/round_robin/L<リーグ>_s<seed>n<数>/`(組ごとの CSV と `summary.md`) |
| **標準評価** | 新しいバージョンを、決まった相手・seed・試合数・リーグで前のバージョンと同じ物差しで測る | `python tests/evaluate.py v3`(下を参照) | `reports/eval/`(Markdown・CSV・`history.csv`) |
| 負けの診断 | CodinGame のログ(ランキング戦など)で、負けがいつ・何で決まったか(ユニット差・三角形差の推移、囲み・ATTACK で失った数の区間別、序盤で離された / 後で崩れた の型、相手の順位の帯別、相手の ADD_PATH)。`--boards` で ATTACK の構え・機会・撃った割合も(v9 の診断) | `python tests/loss_study.py --glob "battle_v7_*.log" [--boards] [--games]` | 画面 |
| **囲まれて失ったユニットの診断**(v10〜) | 自分のユニットが囲まれて消えた手番を 1 つずつ再生し、その盤面で bot の予測(深さ 2、既定は CodinGame 相当の計算量)を作り直して、(a) 予測で見えていた / (b) 見えていなかった / (c) 逃げ道なし に分ける。`--features` で、相手が囲める家(ホールの条件)が実際に囲まれる割合を盤面の特徴ごとに(v10 の `SUR_P` の元) | `python tests/surround_study.py --glob "battle_v8_*.log" [--bot v8] [--features] [--csv FILE]`。シミュレーターのログは `--me-name A`(`loss_study.py` も同じ) | 画面(`--csv` で 1 件 1 行) |
| 重みの比べ方 | 1つの bot の設定(`NAME=VALUE` の引数)をいくつか、同じ相手・seed で順番に回して 1つの表にする(試作の途中用。標準評価の代わりではない) | `python tests/sweep.py current --cfg base= --cfg "sur4=W_SUR=4" --only v5,v4 [--league 3] [-n 50] [--cg-compute]` | `logs/sweep/<名前>_<条件>_<日時>/summary.md`(と設定・相手ごとの CSV、写した bot のソース) |
| CodinGame のテストゲーム | 本物のサーバーで、ボスや他のプレイヤーと対戦する | `python tests/cg_test.py v3 --opponent boss`(下を参照) | `logs/test_<game_id>_<bot名>.log` |
| ランキング戦のログの取得 | 提出した bot のランキング戦のログを集める(テストゲームの回数を使わない) | `python tools/fetch_battles.py`(取得する提出は中の `SUBS` で指定。スクリプトのあるチェックアウトの `logs/` に書くので、メインの作業フォルダで実行する) | `logs/battle_<版>_<game_id>.log`、`logs/battles_index.json` |
| **応答時間**(v8〜) | 実際の試合のログの盤面で、bot の 1ターンの応答時間を測る(外から測った ms、bot が測った ms、締め切りを過ぎた時間、遅いターン)。CodinGame と同じ最適化なしのビルドも選べる | `python tests/timing.py v7 --cg-build --limit 80 [--glob "battle_v7_*.log"] [--args "SEARCH_MS=38"]`(下を参照) | `logs/timing/<bot>[_cgb]_<日時>.md` と `.csv`(1ターン1行) |
| **時間切れの調べ**(v10t〜) | ランキング戦のログから自分が時間切れした試合をすべて探し(座席 0・1 とも)、ターン・座席・ユニット数・直前の SPAWN・時間切れのフレームに残った出力の長さを、同じログの全ターンの分布と並べる | `python tests/timeout_study.py [--glob "battle_v8_*.log"]`(既定: v7 と v8 のランキング戦) | 画面 |
| ログ分析 | ログ(CodinGame・シミュレーター)を再生し、序盤の取得数・SPAWN・MOVE・1体 MOVE・囲まれた数などを出す(E-21 の指標) | `python tests/log_stats.py [ログ or フォルダ] [--player top\|me\|0\|1\|名前]` | 画面。`--csv` で 1ターン1行 |
| 盤面の特徴と勝ち負け | ログの各ターン開始時の盤面から局所的な特徴(持っている三角形、取られうる三角形、囲まれうるユニット、ATTACK されうるユニット、取れそうな三角形など)を数え、勝ち負けとの関係(AUC・ロジスティック回帰)と、脅威の当たり具合を出す(v6 の盤面評価の材料) | `python tests/board_study.py [--glob "battle_v5_*.log"] [--out <md>]`(既定: v4 の Gold のランキング戦 + v5 のランキング戦) | 画面(`--out` で Markdown)。盤面は `log_replay --dump` で `logs/board_study/dump.jsonl` |

## 標準評価(`evaluate.py`)

```
python tests/evaluate.py v3                    # versions/v3
python tests/evaluate.py current               # 作業中の bot.cpp
python tests/evaluate.py path/to/bot.cpp --name v4_try1
python tests/evaluate.py v3 --extra all        # 練習相手 12 種類も足す
python tests/evaluate.py v3 --cg-time          # CodinGame と同じ制限時間(1000 / 50ms)
python tests/evaluate.py v5 --cg-compute       # CodinGame 相当の計算量(自分も相手も)
python tests/evaluate.py v5 --league 3 --cg-compute --gold   # Gold の条件: Gold 型まね bot 3種類を足す
```

- **標準の条件**: リーグ 2(Silver: MOVE・SPAWN・ATTACK)、seed 1〜50、座席入れ替えで 1相手 100 試合。相手はまね bot 3種類・spawn_spam・`versions/` の全バージョン(自分を除く。`--versions prev` で直前だけ、`none` で無し)。制限時間は sim の既定(1ターン目 5000ms、以降 1000ms)
- リーグが変わったら `--league` を変える。標準の条件そのものを変える時は `evaluate.py` の `STANDARD` を直し、ここにも書く
- 表: 勝・敗・分、勝率、座席ごとの勝ち、平均スコア差(自分 - 相手。負けて消えた側は -1 点)、平均ターン、最大応答時間、終わり方の内訳(相手が 80%支配された / 全滅 / 得点不能 / 200ターンで勝ち など)、負けた seed
- 試作の途中の確認: `--only mimic_silver,mimic_silver_banker` で相手をそれだけにする(標準の条件とは見なさない)。`--out` で結果の置き場所を変えられる(例: メインの作業フォルダの `logs/v4_dev`)。bot に引数を付けて重みを変える時は `"名前=path/to/bot.cpp W_UNSAFE=8"` のように書く(`v3 W_PRED=0` も可)
- 保存: `reports/eval/<bot>_L2_s1n50_<日時>.md` と `.csv`(1試合1行)。`history.csv` に相手ごとの1行を足し、レポートの最後に「同じ条件の過去の結果」を並べる
- 並列: 3 相手を同時に、それぞれ「コア数 / 3」スレッドで回す(`--jobs`、`--threads`。`--threads` は sim match の `--threads` にそのまま渡す。2026-11-04 の一時期は sim の不具合を避けるため「1 スレッドの sim を seed を分けて複数」にしていたが、sim を直して戻した。結果は同じで、速さは評価 23 秒 → 18 秒、総当たり 53 秒 → 37 秒)。`--save-logs` で全試合のログを `logs/eval/<実行名>/` に残す

- **CodinGame 相当の計算量(`--cg-compute`)**: CodinGame は C++ を最適化なしでコンパイルし、1ターンの評価の回数は手元の約 1/17(`#pragma GCC optimize("O3")` で約 1/8)。そこで自分と相手の bot の持ち時間を縮める(`simlib.cg_compute`: `TIME_SCALE` を読む bot(v5 以降)は 12%、pragma の無い v3・v4 は `SEARCH_MS=2`、まね bot は `--set searchMs=4`、時間を使わない bot はそのまま)。条件の名前に `_cgc` が付き、標準の条件とは別。新しい版は標準評価とこの条件の両方で測る(2026-11-06、versions/v5/README.md)
- **Gold の条件(`--league 3 --cg-compute --gold`、2026-11-06)**: 標準の相手に、Gold 型のまね bot 3種類(`mimic_gold`・`mimic_gold_saver`・`mimic_gold_strong`、`simlib.MIMIC_GOLD`)を足す。v4 の Gold のランキング戦 249 試合をもとにし、この条件で **v4 は mimic_gold に 44%(本物の Gold で 44%)**。手元の計算量(`--cg-compute` なし)では v4 が 100% 勝ってしまい本物とかけ離れるので、Gold 型は必ず `--cg-compute` と一緒に使う。`--gold` は相手を足すだけなので、ほかの相手の結果(history.csv の相手ごとの行)は前と比べられる。条件の名前は `L3_s1n50_cgc`(合計の行は `--gold` の有無で変わる)。詳しくは [sparring/README.md](../sparring/README.md) の「Gold 上位型」
- `--stderr`(`--save-logs` と一緒に): ログに bot の標準エラーも入れる(`TIME_LOG=1` の時間・評価の回数を見る時など)。`log_stats.py --boards` で、ログの各ターン開始時の盤面と両者の手を標準エラーに出せる

## 時間の記録を出す(bot.cpp を書き換えない。2026-11-07、v8)

`TIME_LOG` を 1 にしたコピーを作らずに、1ターンの時間を bot の標準エラーに出させる道具。

| どこで | やり方 | 仕組み |
|---|---|---|
| 手元の評価 | `python tests/evaluate.py v8 --league 3 --cg-time --time-log` | 評価する bot に引数 `TIME_LOG=1` を渡す(v5 以降が読む)。ログと標準エラーを `logs/eval/<実行名>/` に残し、レポートの最後に「1ターンの時間」の表(1ターン目・2ターン目以降の最大 ms、締め切りを過ぎた最大 µs、遅いターン)を足す |
| CodinGame のテストゲーム | `python tests/cg_test.py v8 --time-log --opponent <名前>` | 送るソースだけをメモリの上で変える(v8 以降は先頭に `#define FC_TIME_LOG 1`、v5〜v7 は `static int TIME_LOG = 0;` を 1 に)。ファイルは書かない。試合の後に 1ターン目・2ターン目以降の最大 ms と、締め切りを過ぎた最大 µs を出す。ログの名前は `<bot>_tl` |
| 実際のログの盤面 | `python tests/timing.py v8 --cg-build` | 下の「応答時間」 |

- `TIME_LOG` の行: `turn N ms M units U evals E plan_us P refine_us R plans K`。v8 からは `over_us`(持ち時間 SEARCH_MS の締め切りから、出力を書くまでの µs。負なら前)と `hard_cuts`(ターンの絶対の締め切り HARD_MS で止めた回数)も出る
- 時間を調べる道具の共通部分は `simlib.py` の `cg_build`・`time_log`・`with_time_log_source`・`parse_time_log`

## 応答時間(`timing.py`)

```
python tests/timing.py v7 --glob "battle_v7_917588851.log" --glob "battle_v7_917591058.log" --cg-build   # 時間切れした試合
python tests/timing.py current --cg-build --limit 80 --jobs 2      # v7 のランキング戦のうち大きい 80 本
python tests/timing.py current --cg-build --args "SEARCH_MS=40 HARD_MS=1000"
```

- `log_replay --shadow` で、ログの各ターンに、自分の側(ログの「me」)と同じ入力を bot にも渡す(bot の手は盤面に反映しない)。外から測った ms(sim が入力を書いてから出力の行を読むまで)と、bot の `TIME_LOG` の行(`log_replay --shadow-stderr`)を 1ターン1行に並べる
- `--cg-build`: CodinGame と同じく最適化のフラグなしでビルドする(`simlib.CG_FLAGS`。bot の `#pragma GCC optimize` だけが効く)。手元の CPU は CodinGame より速いので計算の量は合わないが、締め切りの後にどれだけ延びるかを見るのに使う
- 手元で他の作業(別のエージェントの評価など)が CPU を使っていると、外から測った ms が数 ms〜十数 ms 延びる。比べる時は同じ時間帯に続けて回す。`--jobs` は小さめ(2)に

## CodinGame のテストゲーム(`cg_test.py`)

```
python tests/cg_test.py --list-opponents                    # 対戦できる相手(順位・リーグ・ボス)
python tests/cg_test.py v3 --opponent boss                  # 自分のリーグのボス
python tests/cg_test.py v3 --opponent lowest                # 自分のリーグの最下位のプレイヤー(ボスがいない時の確認用)
python tests/cg_test.py current --opponent Shymohn -n 2 --seed 12
python tests/cg_test.py v3 --opponent 6839085 --opponent orangebird -n 4    # 相手を順番に回す
```

- **テストゲームは全部合わせて 1時間に 30 回以内**(相手を問わない。全エージェント共通)。スクリプトが始めた試合を `logs/cg_test_games.jsonl`(git 管理外)に記録し、直近 1時間の数を数える。30 回なら止まる(`--wait` なら空くまで待つ)。記録はロックファイルを取って1つずつ書く。**このスクリプトを通さずに始めたテストゲームは数えられない**ので、テストゲームは必ずこれで回す
- CodinGame の制限(1分10回、5分20回、15分30回、1時間80回、1日600回)は、始める前に `GET /limits` を見て、残りが 0 の窓があれば待つ。429 は `Retry-After` だけ待つ
- 言語は拡張子から(`.cpp` → C++、`.py` → Python3。`--lang` で指定も可)。ログはテキストの形式で保存するので、`sim replay`・`log_stats.py` でそのまま読める
- トークンは `~/.config/codingame/token` から読み、表示・出力・ファイルに書かない
- 旧版の `run_test.py`(ゲームのフォルダ直下)は、引数を直してこれを呼ぶだけ

## ログ分析(`log_stats.py`)

```
python tests/log_stats.py                                     # logs/ 全部。相手(自分でない側)を名前ごと
python tests/log_stats.py --glob "test_*_v2.log" --player me  # 自分の側
python tests/log_stats.py logs/eval/<実行名>/mimic_spawner --player A   # sim match のログ(A / B)
python tests/log_stats.py <ログ> --player me --shadow current # 同じ盤面で bot の応答時間を測る
python tests/log_stats.py --glob "battle_v4_*.log" --agent 6849502 --player me --result loss   # Gold の v4 が負けた試合だけ
```

- ログを `log_replay.cpp`(シミュレーターのエンジンを `#include`)で最初から再生し、各ターン開始時の盤面と両者の手、summary の事件(captured / surrounded / spawned / attacked / エラー)を 1ターン 1プレイヤー 1行にして集計する
- 出す数字: 勝率、取得の累計(ターン 3/5/8/10)、SPAWN(ターン10まで / 全体)、MOVE の数(ターン 1/4/8/12)、1体 MOVE の割合、ユニット数(ターン 6/12)、持っている三角形(ターン 12)、取得時に角にいる自分のユニットの数(3 / 2 / 0-1 の割合)、家 / ユニット(散らばり)、失った / 倒したユニット、ATTACK(回数と倒した体数)、ADD_PATH、REMOVE_PATH、エラー(summary の「$N: ...」行。却下・時間切れ・終了の理由を含む)、ターン数、`--shadow` の応答時間。表の後に、コマンドを1回以上使った試合の数と、勝ち・負け別の終わり方・終わったターンも出す。`--agent`(自分の agent_id で絞る。提出したリーグごとに変わる)、`--result win|loss`(勝ち・負けの試合だけ)
- E-21 の v2 の数字(取得 1.4 / 2.3 / 4.6 / 5.7)と同じ値が出ることを確かめた
- 旧版の `sparring/tests/mimic_stats.py` は、これを呼ぶだけ

## ファイル

| ファイル | 内容 |
|---|---|
| `simlib.py` | 共通部分: メインの作業フォルダの場所、WSL でのビルドと実行、bot の指定の解決、`sim match` の呼び出し、終わり方の分類 |
| `evaluate.py` | 標準評価 |
| `round_robin.py` | 総当たり |
| `cg_test.py` | CodinGame のテストゲーム |
| `log_replay.cpp` | ログを再生して 1ターン1行の CSV を出す(`log_stats.py` が使う)。`--dump FILE` で各ターン開始時の盤面を JSON 行で出す(`board_study.py` が使う)。`--shadow-stderr FILE` で shadow の bot の標準エラーを出す(`timing.py` が使う) |
| `timing.py` | 実際のログの盤面での応答時間 |
| `timeout_study.py` | 自分の時間切れの試合の一覧と、全ターンの分布との比べ |
| `board_study.py` | 盤面の特徴と勝ち負けの関係 |
| `sweep.py` | 重みの比べ方(設定を順番に回して 1つの表に) |
| `surround_study.py`・`surround_diag.cpp` | 囲まれて失ったユニットの診断(`surround_diag.cpp` はシミュレーターのエンジンと bot のソースを `#include` し、手番ごとに予測を作り直す。bot のソースは変えない) |
| `loss_study.py` | 負けの診断(いつ・何で負けが決まったか、ATTACK の構えと機会) |
| `log_stats.py` | ログ分析 |
| `mimic_compare.py` | まね bot の一致率(`sparring/tests/mimic_compare.cpp` をビルドして動かす) |

## 一時フォルダから取り込んだもの(2026-11-04)

過去のエージェントがその場で書いたスクリプトを、リポジトリの道具として作り直した(トークン・ローカルの絶対パスは入れていない)。

| もとのもの | ここでは |
|---|---|
| v2 の送信用(上位5人と順番に対戦し、制限に合わせて待つ) | `cg_test.py`(相手を複数指定して順番に回す、回数の制限を自動で守る) |
| ログから各ターンの盤面を再現して統計を取る道具(Python で審判を写した再現器) | `log_replay.cpp` + `log_stats.py`(シミュレーターのエンジンでの再生に置き換え。再現のずれが無い) |
| 実際のログの盤面で bot の応答時間を測る道具 | `log_stats.py --shadow` |
| 提出用のスクリプト | 取り込んでいない(提出はユーザーの了承を得てから、手で行う) |
