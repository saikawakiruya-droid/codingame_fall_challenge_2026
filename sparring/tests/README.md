# 練習相手の bot の動作確認

練習相手(`sparring/`)が「落ちずに200ターン動くか」「審判に却下されるコマンドを出さないか」を確かめる道具。
練習相手のコードからは独立していて、このフォルダごと外しても練習相手は動く。

どれもゲームのフォルダ(`fall_challenge_2026/`)から実行する。問題があれば終了コード 1。

## sim_check.py(シミュレーターで確かめる。これが正式な確認)

C++ どうしで対戦させる。`simulator/build/` に `sim.exe`・`sparring.exe`(C++ 版の練習相手)・`bot_v1.exe` をビルドしておく
(手順は [../README.md](../README.md))。シミュレーターのコードは変更しない。

```
python sparring/tests/sim_check.py                          # 全種類 × v1、リーグ1、3マップ×座席入れ替え
python sparring/tests/sim_check.py --league 3 -n 5
python sparring/tests/sim_check.py --opponent "simulator/build/sparring.exe --style random --seed 9" --out simulator/out/vs_random
python sparring/tests/sim_check.py --opponent simulator/build/bot.exe
```

`--opponent` / `--bot` の実行ファイルのパスは、`/` 区切りでも `\` 区切りに直してから sim に渡す。
1試合も回らなかった時も問題として数える。

ログは `simulator/out/sparring/L<リーグ>_<種類>/`(git に入れない)。ログの summary から、練習相手の側の
エラーを「却下」(Invalid / Task can't be applied / Unknown command / timeout など)と「リーグ外」(Command not available in your league)に分けて数える。

## run_all.py と mini_referee.py(Python 版を、シミュレーターなしで確かめる)

シミュレーターができる前に、Python 版の確認に使ったもの。今の正式な確認は `sim_check.py`(C++ どうし)。

`mini_referee.py` は、審判のうち bot の確認に要る所だけを Python で写した小さな審判。シミュレーターの代わりではない。
CodinGame のログ 37 本の両者のコマンドを流し込んで、33 本で最終スコアが一致した(残り4本は終盤の数点だけ違う)。
コマンドの受理・却下の判定は審判の `parseTask` と同じ条件にしている。

```
python sparring/tests/run_all.py                                   # 全種類 × v1、tests/maps の4マップ
python sparring/tests/run_all.py --league 3 --styles add_path
python sparring/tests/run_all.py --opponent "python sparring/sparring.py --style no_move"
python sparring/tests/mini_referee.py --map sparring/tests/maps/game_915824890.txt "python sparring/sparring.py --style rush" "python versions/v1/bot.py" -v
```

## maps/

CodinGame のテストゲームのログ(`options:` の nodes / edges / units)から取った初期状態。ファイル名はゲーム ID。
