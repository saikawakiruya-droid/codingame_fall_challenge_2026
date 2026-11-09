# ローカルシミュレーター(roadmap E-17)

手元で bot どうしを対戦させる道具。審判プログラム([TryAngle-Catch](https://github.com/eulerscheZahl/TryAngle-Catch))の Java のソースを C++ にそのまま移植したゲームエンジンと、bot を子プロセスとして動かす仕組みでできている。

- CodinGame の実際のログ 38 本を再生し、全フレームの summary(captured / spawned / surrounded / エラー / 負け)と最終スコアが**順番まで完全に一致**した
- seed からのマップ生成も審判と同じ(`java.util.Random` を移植)。ログ 38 本すべてで、ログの seed から同じマップ(家・道・初期ユニット)ができた
- ATTACK / ADD_PATH / REMOVE_PATH は実際のログに出てこないため、審判リポジトリのユニットテスト(`BoardTest.java`、90 チェック)を移植して確かめた

## ビルド

**2026-11-04 から、ビルドと対戦は WSL(Ubuntu の g++)で行うのが標準。** Windows でビルドした新しい exe(`sparring.exe`・`mimic.exe`・新しい bot など)が、Windows のアプリ制御ポリシーに止められて起動できなかったため(ファイル名や場所を変えて回避はしない)。
テストのスクリプト(`tests/`、[../tests/README.md](../tests/README.md))が WSL で自動でビルドし、WSL の中で `sim` を動かす。実行ファイルは WSL のホームの `~/.cache/fc2026_sim/bin/` に置く。
手で動かす時は `sh simulator/build.sh`(WSL の中で)。以下の Windows の手順と比較は、以前の記録として残している。

以前の手順: **Windows の g++(WinLibs MinGW-w64)を使う。** WSL と比べた結果は下の「ビルド環境の選び方」。

```powershell
# 1回だけ: コンパイラを入れる
winget install BrechtSanders.WinLibs.POSIX.UCRT

# シミュレーター → simulator\build\sim.exe
powershell -ExecutionPolicy Bypass -File simulator\build.ps1
# bot → 任意の場所に exe を作る
powershell -ExecutionPolicy Bypass -File simulator\build.ps1 -Bot ..\bot.cpp -Out build\bot.exe
powershell -ExecutionPolicy Bypass -File simulator\build.ps1 -Bot ..\versions\v1\bot.cpp -Out build\bot_v1.exe
# エンジンのユニットテスト → simulator\build\engine_tests.exe
powershell -ExecutionPolicy Bypass -File simulator\build.ps1 -Tests
```

`build.ps1` は g++ を PATH か winget のフォルダから探す。ユーザー名に空白があるとリンカーが失敗する(`default-manifest.o` が見つからない)ので、GCC のフォルダを 8.3 形式の短いパスにして `GCC_EXEC_PREFIX` を設定している。

Linux / WSL では `sh simulator/build.sh`(`build/sim`)、`sh simulator/build.sh tests`、`sh simulator/build.sh ../bot.cpp build/bot` が使える。

`simulator/build/` と `simulator/out/` は git に入れない。

### ビルド環境の選び方(2026-11-03 に計測)

同じ対戦を両方で回した。

| 内容 | Windows (g++ 16.2) | WSL Ubuntu (g++ 15.2、ファイルは /mnt/c) |
|---|---|---|
| シミュレーターのビルド | 11.0 秒 | 8.1 秒 |
| v1(C++)どうし 20 試合、1 スレッド | 1.78 秒 | 1.34〜1.39 秒 |
| v1(C++)どうし 20 試合、8 スレッド | 0.54 秒 | 0.27 秒 |
| v1 C++ 対 v1 Python 10 試合、1 スレッド | **3.58 秒** | 4.77 秒 |
| 起動(WSL が止まっているとき) | 0 | 約 16 秒 |

C++ どうしでは WSL が少し速いが、どちらも 20 試合 2 秒以内で差は小さい。Python の bot を混ぜると WSL の方が遅く、WSL は外付けの D ドライブが無いと起動できないので、**Windows を選んだ**。勝敗は両方で同じだった。

## 使い方

コマンドはすべて `simulator\build\sim.exe`(以下 `sim`)。bot は「コマンドライン」で渡す(`build\bot.exe`、`python ..\bot.py` など)。

### 1 試合

```powershell
sim play --p0 build\bot.exe --p1 "python ..\versions\v1\bot.py" --seed 42 --log out\game.log
```

- マップ: `--seed S`(審判と同じ生成)、`--map ログ`(CodinGame のログの `options:` の初期状態)、どちらも無ければ時刻から seed を作る
- `--league 1..4`(既定 **1**)。審判のリーグレベル。2 以上で ATTACK、3 以上で ADD_PATH / REMOVE_PATH と入力の `linkable` が有効。Bronze のテストゲームはレベル 1 の動き(ATTACK が「Command not available in your league」で却下され、summary に出るだけ)だった
- `--log FILE`: CodinGame のログと同じ形式で保存(フレームごとの stdout と summary、最後に scores)。`--stderr` を付けると bot の標準エラーも残す
- 制限時間: 既定は 1 ターン目 5000 ms、以降 1000 ms(手元の Python でも落ちないように長め)。`--cg-time` で CodinGame と同じ 1000 / 50 ms、`--timeout-first MS` / `--timeout MS` で個別に指定、0 は無制限。超えると審判と同じく `timeout` で負け
- 出力例: `seed=42 scores: 0=2003 1=1834 winner=0 end=turn limit turns=200 frames=472 maxms=11/38`

### N 試合の比較(v1 対 v2 など)

```powershell
sim match --a build\bot_v2.exe --b build\bot_v1.exe -n 100 --seed 1 --league 1 --log-dir out\logs --csv out\result.csv
```

- seed `S, S+1, …, S+N-1` の各マップで、A と B の座席を入れ替えた 2 試合ずつ行う(計 2N 試合)。`--no-swap` で A を常に player 0 にする
- `--threads T` で並列実行(既定: 論理コア数の半分)。1 試合に bot のプロセスが 2 つずつ動く。Linux / WSL でも 2 以上にしてよい(2026-11-04 に下の「Linux 版の並列実行の不具合」を直した)
- 結果: 勝ち数・勝率、座席ごとの勝率、平均スコア差(全試合 / 200 ターンまで続いた試合)、平均ターン数、最大応答時間、終わり方の内訳(`B is dominated`、`A no units or triangles left`、`turn limit, A won` など)
- `--csv` で 1 試合 1 行の表、`--log-dir` で全試合のログ(`game_<seed>_AB.log` は A が player 0)

### CodinGame のログの再生(検証)

```powershell
sim replay ..\logs                        # フォルダ内の *.log / *.json を全部
sim replay ..\logs\test_915824890_cpp.log -v
```

ログの初期状態から始め、各フレームで両者が実際に出したコマンドを流し込む。全フレームの summary(順番も含む)、最後のフレーム番号、最終スコアを比べ、`OK` / `FAIL` と違いを出す。リーグレベルはログから推定する(却下された ATTACK があれば 1、ADD_PATH / REMOVE_PATH / ATTACK が通っていれば 3)。`--league N` で指定もできる。API の結果の JSON(`test1.json` のように `log` を持つもの)もそのまま読める。

### マップ生成

```powershell
sim genmap --seed 42          # options の units / edges / nodes を出す
sim findseed ..\logs          # ログの seed から同じマップができるか確かめる
```

## 審判のソースとの対応

| 審判(Java) | ここ |
|---|---|
| `Referee.gameTurn` / `killPlayer` | `src/engine.cpp` の `Game::gameTurn` / `Game::killPlayer` |
| `Board`(マップ生成、`finalizeTurn`、`applyActions`、`getInput`、囲み、三角形の取得) | `Board` |
| `Node` / `Edge` / `Triangle` | `Board` のメソッド(`bfs`、`ownerOf`、`isCrossing`、`canUse`、`use`、`capture` …) |
| `Task.parseTask` と各 `*Task`(`canApply`、`apply`、優先度、コスト、必要リーグ) | `parseTask`、`Board::canApply` / `apply`、`Task` |
| `TaskManager` | `TaskManager` |
| `Player.popErrors` | `Board::popErrors` |
| `java.util.Random` | `src/java_random.hpp` |
| ゲームのログ形式 | `src/cglog.cpp` |
| bot のプロセス | `src/process.cpp`(Windows は CreateProcess、Linux は fork) |

移植で特に合わせたところ:

- 1 ターンの流れ: 確定処理(囲み → 三角形の取得を、起きなくなるまで 1 フレームずつ)→ 得点 → 入力 → コマンドの処理。コマンドは ATTACK → MOVE → SPAWN → ADD_PATH → REMOVE_PATH の順に 1 フレームずつ処理し、ATTACK / ADD_PATH / REMOVE_PATH は 1 フレームに 1 人 1 つずつ。ADD_PATH は距離の短い順。それぞれ審判と同じく 200 ターンの上限を 1 つずつ延ばす
- 囲みは 1 ターンに 1 回だけ。囲みが起きたフレームでは三角形の取得をしない
- 取った三角形はそのターンの得点のあとから使える(`initialOwner`)。使った三角形は持ち主がいなくなり、3 つの角から自分のユニットがいなくなるまで取り直せない
- 道の追加・削除で三角形を計算し直すとき、残った三角形は状態(持ち主など)を引き継ぐ。コマンドが指している三角形は、消えた後も同じもの(Java のオブジェクトの参照)として扱う
- summary は Java の `HashMap` の並び順で出す(順番まで一致する)。エラーは同じ種類が 4 つ以上なら 2 つ + 「n more errors of that type」
- 負け: ユニットも三角形も無い、ユニット 1 つで三角形なし・点で負けている、相手が三角形の 80% 以上、時間切れ、未知のコマンド。負けた側は -1 点
- `MOVE` は 1 ターンに 1 歩。目的地からの BFS 距離が縮む隣の家のうち、番号の最も小さい家へ進む。`LINE` / `RECT` / `CIRCLE` / `TEXT` / `MSG` / `WAIT` は受け付けて何もしない

## 分かっている違い

- **ADD_PATH に存在しない家の番号を書いた場合**: 審判は `canConnect(null, …)` で例外になる(審判が落ちる)。ここでは「適用できないコマンド」として扱う
- **時間の計り方**: 入力を書いてから 1 行が返るまでの実時間。CodinGame とは環境も計り方も違うので、`--cg-time` を付けても完全には同じにならない
- **マップ生成の角度の計算**: `Math.acos` を C++ の `std::acos` にしている。160 度ちょうど付近で結果が変わる可能性はあるが、38 本のログでは違いは出ていない
- **リーグ 4**: 審判のコードにはレベル 3 と 4 の違いが無い(どちらも全ルール)
- ログの `frame N agent X` の番号の付け方は CodinGame のログに合わせた(入力のあるターンは答えた人数ぶんのフレーム、それ以外は 1 フレーム)。ビューアー向けの情報(アニメーション、ツールチップの細部)は出さない

## Linux 版の並列実行の不具合(2026-11-04 に修正)

**症状**: Linux / WSL で `sim match --threads 2` 以上にすると、まれに試合が終わらなくなり、`sim` が止まったままになった(総当たりで発生。`rush` 対 `no_move` の 600 試合を `--threads 16` で回すと再現した)。それまでは `tests/simlib.py` の `run_match` で「`--threads 1` の `sim` を seed を分けて複数同時に動かす」形にして避けていた。

**原因**(`src/process.cpp` の Linux 版。2つが重なっていた):

1. パイプを `pipe()` で作り、親で後から `fcntl(FD_CLOEXEC)` を付けていた。その間に別のスレッドが別の試合の bot を `fork` すると、この試合のパイプの端がその bot に引き継がれた。Windows 版は起動を mutex で1つずつにしていたが、Linux 版には何も無かった
2. bot は `/bin/sh -c "<コマンド>"` で起動する。WSL の Ubuntu の `sh`(dash)は bot を `exec` せず子プロセスとして起動するため、試合の終わりに `sh` だけを `SIGKILL` すると、bot 本体が残った

残った bot は、漏れた先の bot が自分の標準入力の書き込み側を持っているので EOF が来ず、入力を待ち続ける。その bot が標準出力を開いたままなので、試合を終える `stop()` が読み取りスレッドの終わりを待ち続けて止まる。

**直し方**:

- 6 つのパイプの端をすべて `pipe2(..., O_CLOEXEC)` で作る(作ると同時に付くので、ほかのスレッドの `fork` との間に隙間が無い)。子では `dup2` で 0 / 1 / 2 に付け替える(`dup2` の先には `O_CLOEXEC` が付かないので、bot には自分の標準入出力だけが残る)
- 子を自分のプロセスグループにし(`setpgid`)、`stop()` ではグループごと `SIGKILL` する(`sh` と、`sh` が起動した bot の両方が止まる)
- `SIGPIPE` の無視は最初の1回だけ設定し、子では既定に戻してから `exec` する

ゲームの処理(`engine.cpp`)は変えていないので、審判と同じ結果になることは変わらない(`tests/run_tests.py` のログの再生・マップ生成は修正前と同じ結果)。Windows 版のコードは触っていない。

**確認**(`python simulator/tests/thread_check.py`。同じ seed で `--threads 1` と `--threads T` を回し、全試合のスコア・勝者・終わり方・ターン数が一致し、どちらも最後まで終わることを確かめる。リーグ 2、seed 1〜200、座席入れ替えで 400 試合):

| 組 | `--threads 1` | `--threads 8` | 結果 |
|---|---|---|---|
| rush 対 no_move | 26.1 秒 | 5.3 秒 | 400 試合すべて一致 |
| v1 対 v2 | 9.5 秒 | 2.3 秒 | 400 試合すべて一致 |
| spawn_spam 対 defend | 15.1 秒 | 3.5 秒 | 400 試合すべて一致 |
| mimic_spawner 対 no_spawn | 10.0 秒 | 2.3 秒 | 400 試合すべて一致 |
| rush 対 no_move(seed 1〜300、`--threads 16`) | 45.3 秒 | 4.9 秒(16 スレッド) | 600 試合すべて一致(修正前は止まった) |

締め切りまで探索する bot(v3 以降)は、実行のたびに時間の都合で結果が変わることがあるので、この比較には決まった動きの bot を使う。

## テスト

`tests/` にまとめている。[tests/README.md](tests/README.md) を参照。
