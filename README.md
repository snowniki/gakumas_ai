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
./simulate --run data/runs/hif_r1_ume_motivation.csv 1000 --trace

# ブラウザ・ターミナルでも試験を指定できる
./server 8080 --run data/runs/hif_r1_ume_motivation.csv
./gakumas 7 --run data/runs/hif_r2_ume_motivation.csv
# ターミナル版は、カードを引いた・トリガーが発動した・スコアが増えた などを1つずつ表示する。ドリンクは d1、d2 … で使う
```

## 挑戦の設定(コンテンツ・アイドルの切り替え)
試験の決まりは次のファイルを組み合わせて作る。上の行の決まりを、下の行が上書きする(runs が一番強い)。

| ファイル | 中身 |
|---|---|
| data/contents.csv | コンテンツごとの決まり(H.I.F ラウンド1・2、アイドルへの道 など)。ターン数、流行ごとのターン数、獲得点の倍率 |
| data/idols.csv | キャラクターごとの決まり。審査基準(バランス/突出)、流行1〜3の属性、最大体力 |
| data/p_idols.csv | Pアイドル(曲・衣装ごと)。体力(初期値とボーナス)、固有カード・固有Pアイテム、自分の特訓・才能開花の段階 |
| data/p_idol_rules.csv | 特訓・才能開花の何段階で固有カード・固有Pアイテムが+になるか |
| data/road_stages.csv | アイドルへの道のステージ(ターン数、何ターン目にどんな応援・トラブルがあるか) |
| data/runs/*.csv | 挑戦の設定。どのコンテンツ・Pアイドル・デッキ・持ち込みで、体力・スコアボーナスはいくつか |

アイドルを変えるときは、runs の csv の `p_idol` を書き換える(例 `p_idol,china_campus`)。キャラクターの流行・最大体力・固有カードとPアイテムの+が自動で変わる。
特訓・才能開花が上がったら、data/p_idols.csv の training・bloom を書き換える。
アイドルへの道は runs に `content,road` と `stage,mot1_09` のように書く(例 data/runs/road_mot1_09_ume.csv)。
アプリはすべて `--run data/runs/〇〇.csv` で動く。

## ゲームとのずれを探す(再現モード)
ゲームで起きたこと(引いたカード・使ったカード・画面の数値)を csv に書くと、シミュレーターで同じように進めて、数値がずれた場所を教えてくれる。書き方は docs/replay.md。

```bash
g++ -std=c++17 -Wall -Wextra -O2 -Isrc src/*.cpp app/replay.cpp -o replay
./replay data/replay_sample.csv --run data/runs/hif_r1_ume_motivation.csv
```

## AI の計画
docs/ai_plan.md。

## ゲームと同じ動きにするための調査
画面(録画)から数値やカード名を読み取る道具と、山札のシャッフルの決まりを突き止める道具がある。docs/investigation.md を参照。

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
