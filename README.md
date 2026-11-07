# Fall Challenge 2026 (CodinGame)

CodinGame Fall Challenge 2026 の bot。家と道のマップで三角形を取り合う陣取りゲーム。

- **ルール**: [rulebook.md](rulebook.md)(日本語のルールブック)
- **リンク集**: [links.md](links.md)(コンテストのページ、リーダーボード、IDE、API の説明など)
- **改良リスト**: [roadmap.md](roadmap.md)
- **意思決定の記録**: [docs/decisions.md](docs/decisions.md)
- **会話ログ**: [docs/conversation_log/](docs/conversation_log/)(1セッション1ファイル)
- **レポート**: [E-18 上位プレイヤーとの対戦](reports/2026-11-03_E18_top_players.md)(v1 は Bronze 上位5人に30戦0勝)
- 審判プログラム: https://github.com/eulerscheZahl/TryAngle-Catch

## ファイル

| ファイル | 内容 |
|---|---|
| `bot.cpp` | 最新版(提出用、C++) |
| `bot.py` | 最新版(読む用、Python。`bot.cpp` と同じロジック) |
| `tests/` | **テストの入口**: 標準評価・総当たり・CodinGame のテストゲーム・ログ分析など。[tests/README.md](tests/README.md) |
| `run_test.py` | 旧版のテストゲームのスクリプト。今は `tests/cg_test.py` を呼ぶだけ |
| `sparring/` | 練習相手の bot(偏った行動をとる12種類。C++ 版で対戦テスト、Python 版は読む用)。[sparring/README.md](sparring/README.md) |
| `versions/vN/` | 各バージョンのコードと、戦略・分かったこと・結果 |
| `simulator/` | 手元で bot どうしを対戦させるシミュレーター(審判と同じルール、C++。WSL でビルドして動かす)。[使い方](simulator/README.md) |
| `logs/` | テストゲーム・シミュレーターのログ、テストゲームの回数の記録(git に入れない。worktree から実行してもメインの作業フォルダに置く) |
| `reports/eval/` | 標準評価の結果(`tests/evaluate.py` が書く) |

トークンは `~/.config/codingame/token` から読む(このフォルダには置かない)。

## バージョン

| 版 | 内容 | ボス相手のテスト | 上位5人との対戦 | 提出 | 提出後の順位 |
|---|---|---|---|---|---|
| [v1](versions/v1/README.md) | 三角形を貪欲に取りに行く + 序盤に SPAWN | 7戦7勝 | 30戦0勝([レポート](reports/2026-11-03_E18_top_players.md)) | ✅ 11-03(ID 41619941) | Bronze から Silver に昇格(最終スコアは未記録) |
| [v2](versions/v2/README.md) | 角を1つだけ守る + 持っている三角形をまとめて SPAWN して取り直す + 囲まれる家に入らない | 2戦2勝 | 1戦0勝(Shymohn のみ) | ✅ 11-03(ID 41621013) | Silver 184 / 294(全体 184 / 342)、スコア 17.67 |
| [v3](versions/v3/README.md) | 計画(角を囲んで取る・1体ずつ散らす・ATTACK)+ 各ユニットの1歩を局所探索(審判の規則でターンの終わりを採点)+ 相手の動きの予測 | なし(Silver のボスが一覧に出ない) | Silver 上位と10戦0勝(手元では v2・まね bot 3種に 194〜200勝 / 200戦) | 提出済み(2026-11-05 10:32、submission_id 41638633) | 最終(100%): Silver 内 488 / 666、スコア 16.09 |
| [v4](versions/v4/README.md) | v3 + 予測の深さ 3(予測なしの相手・こちらを予測する相手・こちらの予測まで読む相手の3通りを同じ重みで予測) | なし | Silver 1〜6 位に 6戦0勝、ランキング戦で v3 が負けた3人に 1勝2敗(手元の標準評価で v3 に 99%、Silver 型まね bot に 73〜92%) | 提出済み(2026-11-05 12:29、submission_id 41639047。2026-11-06 02:45 に v5 に入れ替え) | **Gold に昇格**(2026-11-05 18:07 日本時間)。最終値: Gold 内 301 / 405、スコア 11.6、ランキング戦 348 戦 142勝206敗(41%)。v3 は Silver 488 / 666 で止まった |
| [v5](versions/v5/README.md) | v4 + 高速化(結果は同じ)+ O3 の pragma(CodinGame は最適化なしでコンパイル)+ 予測の深さを計算量で選ぶ(CodinGame では 2)+ 40ms + `W_DIST` 1 + 予測した盤面での ATTACK への守り(B-6) | なし | Gold の 255〜268 位・3 位と v4 と同じ seed で: v5 5勝2敗、v4 3勝4敗。手元の標準評価で v4 に 68%、Silver 型まね bot に 85〜97%(v4 は 73〜92%) | 提出済み(2026-11-06 02:45 日本時間、submission_id 41644556) | 最終値: Gold 内 209 / 452、スコア 18.34、ランキング戦 372 戦 159勝213敗(42.7%)。23:39 に v7 に入れ替え |
| [v6](versions/v6/README.md) | v5 から相手の予測を消し、手順 7 を盤面の局所的な評価 1 つにした(相手は「今いる所からできること」で数える。ホールの条件で「このターンに実際に囲めるか」を数える `W_SUR`)。特徴は Gold のランキング戦から `tests/board_study.py` で調べた | なし | Gold の 271〜293 位・3 位と v5 と同じ seed で: v6 1勝6敗、v5 6勝1敗(v6 は囲まれて 1試合 20 体失う。v5 は 4.3 体)。手元でも v5 に 0〜2%、Gold 型まね bot に 10〜13% | **未提出**(v5 より弱い。ブランチ `feature/v6` に残した) | - |
| [v7](versions/v7/README.md) | v5 の予測を残し、v6 の盤面の項を補いに: 相手がこのターンに実際に囲めるユニット `W_SUR` 1 点(ホールの条件)を v5 の粗い `W_RISK` の代わりに、ATTACK されうる固まりの `W_ATKR` 3 → 1(実際に ATTACK される割合 11〜14% に合わせた)。C-10 の ATTACK を増やす変更は試して入れず | なし | Gold の 163〜168 位と v5 と同じ seed で: v7 3勝2敗、v5 1勝4敗(失ったユニット 9.4 対 22.8 / 試合)。手元の標準評価で v5 に 62%(リーグ 3 で 57%)、ほかは悪化なし | 提出済み(2026-11-06 23:39 日本時間、submission_id 41652383。v5 と入れ替え) | 最終値: Gold 内 196 / 478、スコア 20.15、ランキング戦 293 戦 138勝155敗(47.1%)。v5(209 / 452、18.34、42.7%)より上 |

提出したバージョンは `versions/` にそのまま残し、書き換えない(変更は新しいバージョンで行う)。
