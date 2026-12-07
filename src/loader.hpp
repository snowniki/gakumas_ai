// CSV からカード・デッキ・試験の設定を読み込む
#pragma once

#include <map>
#include <string>
#include <vector>

#include "card.hpp"
#include "game.hpp"

// id → カードの定義。std::map なので、あとから要素を足しても CardDef のアドレスは変わらない
using CardDb = std::map<std::string, CardDef>;

// 1. cards.csv を読む
CardDb load_cards(const std::string& path);
// 2. effects.csv を読み、効果と使用条件を CardDb に入れる
void load_effects(const std::string& path, CardDb& db);
// 3. デッキの csv を読み、枚数分の DeckCard を作る
std::vector<DeckCard> load_deck(const std::string& path, const CardDb& db);
// 生成効果で使うカードの一覧(set_card_pool に渡す)
std::vector<const CardDef*> card_pool(const CardDb& db);
// デッキの custom 列を、variants.csv のキーと同じ形にそろえる
std::string normalize_variant(const std::string& spec);
// Pドリンク・Pアイテム(drinks.csv、pitems.csv、item_effects.csv)を読む
using ItemDb = std::map<std::string, ItemDef>;
ItemDb load_items(const std::string& drinks_path, const std::string& pitems_path, const std::string& effects_path);
// 持ち込むドリンクとPアイテムの csv(kind,id,name,plus,count)を読む
Loadout load_loadout(const std::string& path, const ItemDb& items);
// 挑戦の設定(data/runs/*.csv)。コンテンツ(data/contents.csv)とアイドル(data/idols.csv)の決まりを組み合わせて
// 試験の設定を作る
struct RunConfig {
    Exam exam;
    std::string deck_path;
    std::string items_path;  // 空なら持ち込みなし
    std::string content_name;
    std::string idol_name;
};
RunConfig load_run(const std::string& path);
// 試験の設定(key,value 形式)を読む
Exam load_exam(const std::string& path);
