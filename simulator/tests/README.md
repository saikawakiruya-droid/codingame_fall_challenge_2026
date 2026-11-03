# シミュレーターのテスト

シミュレーター(`../`)が審判と同じ結果を出すかを確かめる。このフォルダは `sim` の実行ファイルとログのフォルダをパスで受け取るだけなので、ほかの場所に移しても動く。

## 中身

| ファイル | 内容 |
|---|---|
| `run_tests.py` | まとめて実行する(下の 1〜5) |
| `engine_tests.cpp` | 審判リポジトリのユニットテスト(`src/test/java/engine/BoardTest.java`)を C++ のエンジンに書き直したもの。ATTACK・ADD_PATH・REMOVE_PATH・二重使用・同時の道の追加など、90 チェック |
| `random_bot.py` | すべての種類のコマンド(わざと間違ったものも)をランダムに出すテスト用の bot |

## 実行

```powershell
cd simulator
powershell -ExecutionPolicy Bypass -File build.ps1
powershell -ExecutionPolicy Bypass -File build.ps1 -Tests
powershell -ExecutionPolicy Bypass -File build.ps1 -Bot ..\versions\v1\bot.cpp -Out build\bot_v1.exe
python tests\run_tests.py --logs <CodinGame のログのフォルダ>
```

`--logs` の既定はプロジェクト直下の `logs/`(git 管理外)。ほかに `--sim`、`--tests-exe`、`--bot-cpp`、`--bot-py`、`--games N` を指定できる。

## 確かめること

1. **エンジンのユニットテスト**: `engine_tests` が 0 failures
2. **CodinGame のログの再生**: `sim replay <フォルダ>`。全ログで、全フレームの summary(順番も)、最後のフレーム番号、最終スコアが一致
3. **マップ生成**: `sim findseed <フォルダ>`。ログの seed から生成したマップが、ログの nodes / edges / units と一致
4. **v1 C++ 対 v1 Python**: 座席を入れ替えて最後まで動くこと。保存したログを再生して同じ結果になること
5. **リーグ 3 のランダム bot どうし**: ATTACK / ADD_PATH / REMOVE_PATH / エラーを含む試合が最後まで動き、ログの再生で同じ結果になること(正しさの基準は 1 のユニットテスト)

一時ファイルは OS の一時フォルダに作り、終わったら消す。

## 2026-11-03 の結果

- ユニットテスト: 90 チェック、失敗 0
- ログの再生: 38 / 38 一致(Bronze 上位プレイヤーとの対戦、却下された ATTACK を含むログも含む)
- マップ生成: 38 / 38 一致
- v1 C++ 対 v1 Python、ランダム bot: すべて PASS
