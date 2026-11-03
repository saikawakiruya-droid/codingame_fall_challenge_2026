# 練習相手の bot(sparring)

提出用ではなく、**偏った行動をとる相手**に、こちらの bot がどう対応できるかを確かめるための対戦相手。
シミュレーター(`simulator/`)で「標準入出力でやりとりする bot」として使う。

## 起動方法

**対戦テスト(シミュレーター)には C++ 版を使う。** Python 版は同じ動きを読みやすく書いたもの(読む用。実行も可)。

### C++ 版のビルド(Windows の g++、`simulator/build.ps1` と同じ)

ゲームのフォルダ(`fall_challenge_2026/`)から:

```powershell
powershell -ExecutionPolicy Bypass -File simulator\build.ps1                                       # sim.exe
powershell -ExecutionPolicy Bypass -File simulator\build.ps1 -Bot ..\sparring\sparring.cpp -Out build\sparring.exe
powershell -ExecutionPolicy Bypass -File simulator\build.ps1 -Bot ..\versions\v1\bot.cpp -Out build\bot_v1.exe
```

### 動かし方

```
simulator\build\sparring.exe --style <種類> [--seed N]
simulator\build\sparring.exe --list                     # 種類の一覧
python sparring/sparring.py --style <種類> [--seed N]     # Python 版(同じオプション)
```

シミュレーターで使う例(実行ファイルのパスは `\` 区切りで書く。`/` 区切りだと sim が起動できない):

```
simulator\build\sim.exe play --p0 "simulator\build\sparring.exe --style spawn_spam" --p1 simulator\build\bot_v1.exe --seed 42
simulator\build\sim.exe match --a simulator\build\bot.exe --b "simulator\build\sparring.exe --style surround" -n 20
simulator\build\sim.exe play --p0 simulator\build\bot.exe --p1 "simulator\build\sparring.exe --style add_path" --league 3
```

## 種類

| # | `--style` | すること | 意味のあるリーグ | 確かめたいこと |
|---|---|---|---|---|
| 1 | `no_spawn` | SPAWN しない。MOVE だけで三角形を取りに行く。取った三角形は角を離れても自分のままなので、相手が近くにいる角だけ守り、残りは次の三角形へ | 1〜 | ユニット数で勝る展開で、取られた三角形を取り返し、相手を押し切れるか |
| 2 | `no_move` | MOVE しない。最初の位置から動かず、三角形があれば SPAWN だけする(出したユニットも動かさない)。多くのマップでは最初の3軒が三角形にならず、実質 `wait` と同じ | 1〜 | 動かない相手を、時間をかけずに倒せるか(囲み・80%支配まで持っていけるか) |
| 3 | `wait` | 何もしない。毎ターン `WAIT` | 1〜 | 抵抗のない相手に、どれだけ速く・確実に勝てるか。基準線 |
| 4 | `spawn_spam` | 持っている三角形から毎ターン全部 SPAWN。使った三角形の角からはすぐユニットを退かせ、取り直して また SPAWN する回転を最優先 | 1〜 | **E-18 で負けた Bronze 上位プレイヤーの戦い方**(1ターンに大量 SPAWN、多くの MOVE)を極端にしたもの。ユニット数で押される展開に耐えられるか |
| 5 | `rush` | 全ユニットを一番多い家に集め、8割集まったら相手ユニットの一番多い家(いなければ相手の三角形の角)へ一直線 | 1〜 | 大きな塊の突撃を、囲んで倒せるか・角を守れるか |
| 6 | `surround` | 相手ユニットのいる家の隣を全部押さえて囲み倒すことだけを狙う。数が足りない間は三角形を取って SPAWN で数を増やす | 1〜 | 少人数で深入りしたユニットが囲まれないか |
| 7 | `defend` | 三角形を1つ取ったら、全ユニットをその角に張り付けてほとんど動かない。SPAWN もしない | 1〜 | 固い守りの三角形を崩せるか。崩せないなら、ほかの三角形で点差をつけられるか |
| 8 | `scatter` | ユニットを1体ずつ、できるだけ多くの家に散らす。三角形を取って SPAWN し、散らす数を増やす | 1〜 | 薄く広がった相手を、効率よく囲んで減らせるか |
| 9 | `random` | 合法な MOVE と SPAWN をランダムに出す(`--seed` で再現) | 1〜 | 予想外の動きでも落ちない・おかしな判断をしないか(頑健さ) |
| 10 | `attack_spam` | 使える三角形があれば、届く範囲で相手ユニットの一番多い家に ATTACK | **2〜** | ATTACK で大きな塊を消される展開。塊を分ける判断ができるか |
| 11 | `remove_path` | 自分の三角形の角から出ている道のうち、相手の三角形(なければ相手が取れる三角形)の辺になっている道を REMOVE_PATH で消す | **3〜** | 三角形を道ごと消されても立て直せるか |
| 12 | `add_path` | `linkable` の道を ADD_PATH でつなぎ、新しい三角形を作る | **3〜** | 相手がマップを書き換えて三角形を増やす展開 |

### 10〜12 について

- **Bronze(審判のレベル1)では ATTACK・ADD_PATH・REMOVE_PATH は使えない。** 出しても審判に「Command not available in your league」で却下されるだけ(負けにはならない)。シミュレーターで `--league 2`(ATTACK)、`--league 3`(ADD_PATH / REMOVE_PATH)にして使う前提
- これらのコマンドは角から1体ずつ、計3体のユニットを使う。最初の3体で使うと全滅して負けるので、**ユニットが6体以上ある時だけ**使い、それまでは SPAWN で数を増やす
- 使える三角形の角のユニットは、そのターン動かさずに残しておく(審判は「動いていないユニット」を要求するため)

## 不正なコマンドを出さない仕組み

`common.py` の `Orders` がコマンドを集め、審判に却下される形のものは出さない。

- MOVE: 出発の家と行き先が違い、道でつながっていて、数がそのターンに動かせる数を超えない
- SPAWN: 自分の三角形(入力で owner=0。ターン開始時に自分のものなので、そのターンに使える)を1回だけ使う
- ATTACK / ADD_PATH / REMOVE_PATH: 審判と同じ条件(的が三角形の角の隣、`linkable` にある組、角の隣で三角形の角でない家など)を確かめ、角のユニットを残す
- 行動を決める関数の中で例外が起きても、落ちずにそれまでのコマンド(なければ `WAIT`)を出す。標準エラーに `strategy error` と出る

## ファイル

| ファイル | 内容 |
|---|---|
| `sparring.cpp` | **C++ 版**(対戦テスト用)。1ファイルに全部入り。`--style` で種類を選ぶ |
| `sparring.py` | Python 版の起動口(読む用) |
| `common.py` | Python 版の共通部分: 入力の読み取り、距離、家の持ち主、`Orders`、三角形を貪欲に取る動き |
| `styles.py` | Python 版の種類ごとの行動(1関数 = 1種類) |
| `tests/` | 動作確認の道具(→ [tests/README.md](tests/README.md)) |

C++ 版と Python 版は同じ考え方で書いているが、実行して一致するかは確かめていない(タイブレークなど細部は違いうる)。

新しい種類を足す時は、`sparring.cpp` に `style名前` 関数を書いて `STYLES` に登録する(Python 版にも同じものを足すと読みやすい)。`tests/sim_check.py` の `STYLES` にも足す。

## v1 との対戦結果(参考)

2026-11-03、シミュレーターで C++ 版の練習相手と C++ でビルドした v1(`versions/v1/bot.cpp`)を対戦
(`python sparring/tests/sim_check.py -n 5`)。seed 1〜5 のマップで座席を入れ替えて10試合ずつ。
**全種類・全試合で、却下されたコマンドは 0、落ちた試合も 0**。

| 種類 | リーグ1: v1 相手 | 平均ターン | リーグ3: v1 相手 | 平均ターン | メモ |
|---|---|---|---|---|---|
| no_spawn | 0勝10敗 | 40.2 | 0勝10敗 | 40.2 | |
| no_move | 0勝10敗 | 83.7 | 0勝10敗 | 83.7 | |
| wait | 0勝10敗 | 83.7 | 0勝10敗 | 83.7 | |
| spawn_spam | **3勝7敗** | 193.2 | **3勝7敗** | 193.2 | 唯一 v1 に勝てる。上位プレイヤーの型が v1 に効くことの再現 |
| rush | 0勝10敗 | 114.0 | 0勝10敗 | 114.0 | |
| surround | 0勝10敗 | 200.0 | 0勝10敗 | 200.0 | |
| defend | 0勝10敗 | 41.0 | 0勝10敗 | 41.0 | |
| scatter | 0勝10敗 | 156.6 | 0勝10敗 | 156.6 | |
| random | 0勝10敗 | 40.4 | 0勝10敗 | 40.4 | |
| attack_spam | 0勝10敗 | 140.5 | 0勝10敗 | 138.8 | リーグ1では ATTACK が「リーグ外」で却下(382回)。リーグ3で ATTACK 39回、すべて適用 |
| remove_path | 0勝10敗 | 140.5 | 0勝10敗 | 89.3 | リーグ3で REMOVE_PATH 41回、すべて適用 |
| add_path | 0勝10敗 | 140.5 | 0勝10敗 | 110.0 | リーグ3で ADD_PATH 42回、すべて適用 |

練習相手どうし(リーグ3、相手 `no_move` / `random --seed 9`、リーグ1、相手 `spawn_spam`)でも各6試合回し、200ターンまで続く試合を含めて却下 0・落ちた試合 0。
シミュレーターの「最大応答」は 16〜34ms(8並列での実時間。CodinGame の 50ms 制限より下)。
