# gakumas-ai

学園アイドルマスターの試験を再現するシミュレーターと、スコアを最大化する AI を作るプロジェクト。

## 今できること
- 全プラン(センス・ロジック・アノマリー)のカード 880 種類(無印と+を別に数える)のうち 873 種類の効果を実装済み
  - 対応状況は `docs/coverage.md`。わからないルールを仮に決めたところは `docs/rules.md` の最後にまとめてある
- 好きなデッキの CSV で、試験をブラウザまたはターミナルで遊べる(サンプル: センス、ロジックやる気22枚、アノマリー)
- たくさんの試験を自動で回して、エラーがないか・平均スコアはどのくらいかを調べられる(`app/simulate.cpp`)
- H.I.F 本戦(ラウンド1・2)を再現できる。カスタマイズ・H.I.F専用アビリティ・ターンごとのスコアボーナス・Pドリンク(28種)・Pアイテムに対応
- 計算式の確認用の例を、自動テストで確かめられる

## フォルダ構成
```
data/    カード・効果・デッキ・試験の設定(CSV)
docs/    ルール(rules.md)、設計(design.md)、方針(decisions.md)、TODO
src/     シミュレーター本体
app/     遊ぶためのプログラム(server.cpp はブラウザ用、main.cpp はターミナル用)
web/     ブラウザの画面
tests/   自動テスト
tools/   cards.csv の効果の文章から effects.csv を作るスクリプト
```

## カードの効果を変えたとき
`data/cards.csv` の効果の文章を直したら、次のコマンドで `data/effects.csv` と `docs/coverage.md` を作り直す。

```bash
python tools/compile_effects.py
```

## ビルドと実行
C++17 に対応した g++ が必要。`gakumas_ai` フォルダで実行する。

```bash
# テスト
g++ -std=c++17 -Wall -Wextra -O2 -Isrc src/*.cpp tests/test_examples.cpp -o test_examples
./test_examples

# ブラウザで遊ぶ(Windows は -lws2_32 が必要)。起動したら http://localhost:8080 を開く
g++ -std=c++17 -Wall -Wextra -O2 -Isrc src/*.cpp app/server.cpp -o server -lws2_32
./server
./server 8080 data/deck_logic_sample.csv   # デッキを指定するとき

# ターミナルで遊ぶ(シード値は省略可。同じ値なら同じ展開を再現できる)
g++ -std=c++17 -Wall -Wextra -O2 -Isrc src/*.cpp app/main.cpp -o gakumas
./gakumas 7
./gakumas 7 data/deck_anomaly_sample.csv   # デッキを指定するとき

# 自動で大量に試験を回す(数字は1プランあたりの試験数)
g++ -std=c++17 -Wall -Wextra -O2 -Isrc src/*.cpp app/simulate.cpp -o simulate
./simulate 2000

# デッキと試験を指定して回す(--trace で1試験を1手ずつ表示)
./simulate --deck data/deck_logic_motivation_sample.csv --exam data/exam_hif_round1.csv --items data/loadout_logic_motivation_sample.csv 1000 --trace

# ブラウザ・ターミナルでも試験を指定できる
./server 8080 data/deck_logic_motivation_sample.csv data/exam_hif_round1.csv data/loadout_logic_motivation_sample.csv
./gakumas 7 data/deck_logic_motivation_sample.csv data/exam_hif_round2.csv data/loadout_logic_motivation_sample.csv
# ターミナル版は、カードを引いた・トリガーが発動した・スコアが増えた などを1つずつ表示する。ドリンクは d1、d2 … で使う
```

## ゲームとのずれを探す(再現モード)
ゲームで起きたこと(引いたカード・使ったカード・画面の数値)を csv に書くと、シミュレーターで同じように進めて、数値がずれた場所を教えてくれる。書き方は docs/replay.md。

```bash
g++ -std=c++17 -Wall -Wextra -O2 -Isrc src/*.cpp app/replay.cpp -o replay
./replay data/replay_sample.csv --deck data/deck_logic_motivation_sample.csv --exam data/exam_hif_round1.csv --items data/loadout_logic_motivation_sample.csv
```

## デッキの csv の書き方
| 列 | 意味 |
|---|---|
| id, name | cards.csv の id と名前 |
| plus | yes なら+版 |
| count | 枚数 |
| custom | カスタマイズ(省略可)。例 `genki_param:2`。使えるキーは data/customs.csv |
| hif | H.I.F 専用アビリティ(省略可)。sleepy / uses_draw / uses |

custom を書き換えたら `python tools/compile_effects.py` を実行し直す。

## Pドリンク・Pアイテム
| ファイル | 中身 |
|---|---|
| data/drinks.csv | Pドリンク全28種 |
| data/pitems.csv | Pアイテム(全種ではない。必要なものを足していく) |
| data/item_effects.csv | 上の2つから自動で作られる効果(手で直さない) |
| data/loadout_logic_motivation_sample.csv | 持ち込むドリンクとPアイテム |
