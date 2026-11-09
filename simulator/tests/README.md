# シミュレーターのテスト

シミュレーター(`../`)が審判と同じ結果を出すかを確かめる。このフォルダは `sim` の実行ファイルとログのフォルダをパスで受け取るだけなので、ほかの場所に移しても動く。

## 中身

| ファイル | 内容 |
|---|---|
| `run_tests.py` | まとめて実行する(下の 1〜5) |
| `engine_tests.cpp` | 審判リポジトリのユニットテスト(`src/test/java/engine/BoardTest.java`)を C++ のエンジンに書き直したもの。ATTACK・ADD_PATH・REMOVE_PATH・二重使用・同時の道の追加など、90 チェック |
| `thread_check.py` | `sim match` を同じ seed で `--threads 1` と `--threads T`(既定 8)で回し、どちらも最後まで終わり、全試合の結果が一致するかを確かめる(Linux 版の並列実行の不具合の確認用。[../README.md](../README.md) の「Linux 版の並列実行の不具合」) |
| `random_bot.py` | すべての種類のコマンド(わざと間違ったものも)をランダムに出すテスト用の bot |

## 実行

```
python simulator/tests/run_tests.py [--logs <CodinGame のログのフォルダ>] [--games N]
```

シミュレーター・エンジンのテスト・bot は WSL(Ubuntu の g++)で自動でビルドし、WSL の中で動かす(`tests/simlib.py`。テスト全体の入口は [../../tests/README.md](../../tests/README.md))。どのフォルダから実行してもよい。
`--logs` の既定はメインの作業フォルダの `logs/`(git 管理外)。ゲームのログでない JSON(ランキング戦の一覧など)は飛ばす。

## 確かめること

1. **エンジンのユニットテスト**: `engine_tests` が 0 failures
2. **CodinGame のログの再生**: `sim replay <フォルダ>`。全ログで、全フレームの summary(順番も)、最後のフレーム番号、最終スコアが一致
3. **マップ生成**: `sim findseed <フォルダ>`。ログの seed から生成したマップが、ログの nodes / edges / units と一致
4. **v1 対 v2(どちらも C++)**: 座席を入れ替えて最後まで動くこと。保存したログを再生して同じ結果になること
5. **リーグ 3 の練習相手どうし(C++)**: attack_spam / remove_path / add_path / random で、ATTACK / ADD_PATH / REMOVE_PATH を含む試合が最後まで動き、ログの再生で同じ結果になること(正しさの基準は 1 のユニットテスト)。`--python-random` を付けると、旧版の `random_bot.py`(間違ったコマンドも出す Python の bot)どうしの試合も足す(対戦テストは C++ どうしで行う方針なので、既定では動かさない)

2026-11-04 に WSL で実行: ユニットテスト 90 チェック失敗 0、ログの再生 275 / 275 一致、マップ生成 275 / 275 一致、4・5 とも PASS。

一時ファイルは OS の一時フォルダに作り、終わったら消す。

2026-11-04(並列実行の修正後)に WSL で実行: ユニットテスト失敗 0、ログの再生 286 / 288 一致(1 つはゲームのログでない JSON。もう 1 つの `test_916364664_v3.log` は 5 フレームで相手が時間切れになったログで、修正前の sim でも同じく FAIL。修正とは関係ない)、マップ生成 287 / 287 一致、4・5 とも PASS。

### 並列実行の確認

```
python simulator/tests/thread_check.py [--a v1] [--b v2] [-n 200] [--seed 1] [--league 1] [--threads 8] [--timeout-sec 900]
```

決まった動きの bot(v1、v2、練習相手、まね bot)で使う。締め切りまで探索する bot(v3 以降)は時間の都合で結果が変わることがある。

## 2026-11-03 の結果

- ユニットテスト: 90 チェック、失敗 0
- ログの再生: 38 / 38 一致(Bronze 上位プレイヤーとの対戦、却下された ATTACK を含むログも含む)
- マップ生成: 38 / 38 一致
- v1 C++ 対 v1 Python、ランダム bot: すべて PASS
