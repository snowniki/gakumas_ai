// design.md の「確認用の例」を自動で確かめる
//   使い方: ./test_examples(gakumas_ai フォルダで実行する)
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>

#include "game.hpp"
#include "loader.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

int g_failed = 0;
int g_passed = 0;

void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) {
        ++g_passed;
        std::cout << "  OK   " << name << "\n";
    } else {
        ++g_failed;
        std::cout << "  NG   " << name << "  " << detail << "\n";
    }
}

void check_eq(int actual, int expected, const std::string& name) {
    check(actual == expected, name,
          "(期待 " + std::to_string(expected) + "、実際 " + std::to_string(actual) + ")");
}

struct Fixture {
    CardDb db;
    std::vector<DeckCard> deck;
    Exam exam;
    mutable Rng rng{7};

    Fixture() {
        db = load_cards("data/cards.csv");
        load_effects("data/effects.csv", db);
        deck = load_deck("data/deck_sense_first.csv", db);
        set_card_pool(card_pool(db));
        exam.max_turn = 8;
        exam.max_hp = 30;
        exam.start_hp = 30;
        exam.score_bonus_percent = 100;
    }

    int uid_of(const std::string& name) const {
        for (const DeckCard& c : deck) {
            if (c.def->name == name) return c.uid;
        }
        throw std::runtime_error("デッキにないカード: " + name);
    }

    // デッキに関係なく、名前で指定したカードを1枚だけ持った状態を作る
    State state_with_any(const std::string& card_name, bool plus = false) const {
        for (const auto& [id, def] : db) {
            if (def.name != card_name) continue;
            DeckCard c;
            c.uid = 0;
            c.card_id = id;
            c.def = &def;
            c.plus = plus;
            State s;
            s.exam = exam;
            s.turn = 1;
            s.hp = 30;
            s.uses_left = 1;
            s.cards.push_back(c);
            s.hand.push_back(0);
            return s;
        }
        throw std::runtime_error("cards.csv にないカード: " + card_name);
    }

    // 指定したカードだけを手札に持った状態を作る
    State state_with(const std::string& card_name) const {
        State s;
        s.exam = exam;
        s.turn = 1;
        s.cards = deck;
        s.hp = 30;
        s.uses_left = 1;
        s.hand.push_back(uid_of(card_name));
        return s;
    }
};

}  // namespace

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        Fixture f;
        std::cout << "デッキ読み込み\n";
        check_eq(static_cast<int>(f.deck.size()), 15, "デッキは15枚");

        std::cout << "design.md の確認用の例\n";
        {  // 例1
            State s = f.state_with("アピールの基本");
            use_card(s, s.hand[0], f.rng);
            check_eq(s.hp, 26, "例1 体力30・元気0でアピールの基本 → 体力26");
            check_eq(s.score, 9, "例1 スコア+9");
        }
        {  // 例2
            State s = f.state_with("アピールの基本");
            s.genki = 2;
            use_card(s, s.hand[0], f.rng);
            check_eq(s.genki, 0, "例2 元気2でアピールの基本 → 元気0");
            check_eq(s.hp, 28, "例2 体力28");
            check_eq(s.score, 9, "例2 スコア+9");
        }
        {  // 例3
            State s = f.state_with("ハイタッチ");
            s.good_condition = 2;
            s.concentration = 3;
            use_card(s, s.hand[0], f.rng);
            check_eq(s.score, 33, "例3 好調2・集中3でハイタッチ → スコア+33");
        }
        {  // 例3b(レッスンで確認済み)
            State s = f.state_with("ハイタッチ");
            s.good_condition = 10;
            s.perfect_condition = 4;
            s.concentration = 1;
            use_card(s, s.hand[0], f.rng);
            check_eq(s.score, 48, "例3b 好調10・絶好調4・集中1でハイタッチ → スコア+48");
        }
        {  // 例4
            State s = f.state_with("挑戦");
            check(!can_use(s, s.hand[0]), "例4 好調0では挑戦を使えない");
            check(legal_actions(s).size() == 1, "例4 選べる行動は休むだけ");
        }
        {  // 例5
            State s = f.state_with("勢い任せ");
            use_card(s, s.hand[0], f.rng);
            check_eq(s.score, 6, "例5 好調0で勢い任せ → スコア+6");
            check_eq(s.concentration, 0, "例5 集中は増えない");
        }
        {  // 例6
            State s = f.state_with("勢い任せ");
            s.good_condition = 1;
            use_card(s, s.hand[0], f.rng);
            check_eq(s.score, 9, "例6 好調1で勢い任せ → スコア+9");
            check_eq(s.concentration, 3, "例6 集中+3");
        }
        {  // 例7
            State s = f.state_with("試行錯誤");
            s.good_condition = 2;
            s.concentration = 1;
            use_card(s, s.hand[0], f.rng);
            check_eq(s.score, 28, "例7 好調2・集中1で試行錯誤 → スコア+28");
        }
        {  // 例8
            State s = f.state_with("アピールの基本");
            s.hp = 29;
            rest(s, f.rng);
            check_eq(s.hp, 30, "例8 体力29で休む → 体力30(最大体力を超えない)");
        }

        std::cout << "カードの移動とターンの処理\n";
        {
            State s = f.state_with("表現の基本");
            int uid = s.hand[0];
            use_card(s, uid, f.rng);
            check(s.exile.size() == 1 && s.exile[0] == uid, "レッスン中1回のカードは除外へ");
        }
        {
            State s = f.state_with("アピールの基本");
            int uid = s.hand[0];
            use_card(s, uid, f.rng);
            check(s.discard.size() == 1 && s.discard[0] == uid, "それ以外のカードは捨て札へ");
        }
        {
            State s = f.state_with("振る舞いの基本");
            use_card(s, s.hand[0], f.rng);
            check_eq(s.good_condition, 2, "振る舞いの基本で好調2");
            end_turn(s, f.rng);
            check_eq(s.good_condition, 2, "付いたターンの終了時には減らない(要確認)");
            end_turn(s, f.rng);
            check_eq(s.good_condition, 1, "次のターンの終了時に1減る");
        }
        {
            State s = f.state_with("アピールの基本");
            s.genki = 3;
            s.hp = 0;
            check(!can_use(s, s.hand[0]), "元気3・体力0ではコスト4のカードを使えない");
        }
        {
            Rng rng(1);
            State s = init_state(f.deck, f.exam, rng);
            start_turn(s, rng);
            check_eq(static_cast<int>(s.hand.size()), 3, "1ターン目は3枚引く");
            check_eq(static_cast<int>(s.deck.size()), 12, "山札は残り12枚");
            s.discard = s.deck;  // 山札をすべて捨て札に移す
            s.deck.clear();
            s.hand.clear();
            draw(s, 3, rng);
            check(s.hand.size() == 3 && s.deck.size() == 9 && s.discard.empty(),
                  "山札が空なら捨て札をシャッフルして山札にする");
        }

        std::cout << "ロジック・アノマリーの仕組み(仮のルール。要確認)\n";
        {
            State s = f.state_with_any("ファーストステップ");
            s.genki = 0;
            use_card(s, s.hand[0], f.rng);
            check(s.genki > 0, "ファーストステップで元気が増える");
        }
        {
            State s = f.state_with_any("アピールの基本");
            s.good_impression = 5;
            end_turn(s, f.rng);
            check_eq(s.score, 5, "好印象5ならターン終了時にパラメータ+5");
            check_eq(s.good_impression, 4, "そのあと好印象が1減る");
        }
        {
            State s = f.state_with_any("アピールの基本");
            s.full_power = 10;
            s.turn = 0;
            end_turn(s, f.rng);
            start_turn(s, f.rng);
            check(s.stance == Stance::Full, "全力値10でターン開始 → 全力");
            check_eq(s.full_power, 0, "全力値を10消費");
            end_turn(s, f.rng);
            check(s.stance == Stance::None, "全力はそのターンの終了時に解除");
        }
        {
            State s = f.state_with_any("アピールの基本");
            s.stance = Stance::Strong1;
            check_eq(calc_param(s, 9), 18, "強気はパラメータ2倍");
            s.stance = Stance::Full;
            check_eq(calc_param(s, 9), 27, "全力はパラメータ3倍");
        }
        {
            Rng rng(3);
            State s = init_state(f.deck, f.exam, rng);
            start_turn(s, rng);
            std::string err = check_invariants(s);
            check(err.empty(), "初期状態でカードの重複・紛失がない", err);
        }

        std::cout << "カスタマイズと H.I.F\n";
        {
            std::vector<DeckCard> hdeck = load_deck("data/deck_logic_motivation_sample.csv", f.db);
            check_eq(static_cast<int>(hdeck.size()), 23, "やる気サンプルデッキは23枚");
            const DeckCard* todoite = nullptr;
            for (const DeckCard& c : hdeck) {
                if (c.def->name == "届いて!") todoite = &c;
            }
            check(todoite && todoite->version().text.find("500%") != std::string::npos,
                  "届いて!+ を元気分パラメータ+でカスタマイズすると 500%");
            State s;
            s.exam = f.exam;
            s.turn = 1;
            s.hp = 30;
            s.uses_left = 1;
            s.cards = hdeck;
            s.hand.push_back(todoite->uid);
            s.genki = 10;
            use_card(s, todoite->uid, f.rng);
            check_eq(s.score, 50, "元気10で届いて!+[カスタム] → スコア+50");
            check_eq(s.genki, 0, "元気は0になる");

            Exam ex = load_run("data/runs/hif_r1_ume_motivation.csv").exam;
            ex.trend_bonus = {2000, 1500, 1000};
            Rng rng(5);
            State h = init_state(hdeck, ex, rng);
            check_eq(h.motivation, 6, "H.I.F ラウンド1はやる気6から始まる");
            check_eq(h.good_impression, 6, "好印象6から始まる");
            check_eq(static_cast<int>(h.turn_trend.size()), 9, "9ターン分の属性が決まる");
            int cnt[3] = {0, 0, 0};
            for (int t : h.turn_trend) ++cnt[t];
            check(cnt[0] == 4 && cnt[1] == 3 && cnt[2] == 2, "流行ごとのターン数は 4/3/2");
            int n = static_cast<int>(h.turn_trend.size());
            check(h.turn_trend[0] == 0 && h.turn_trend[n - 3] == 2 && h.turn_trend[n - 2] == 1 && h.turn_trend[n - 1] == 0,
                  "1ターン目は流行1、最後の3ターンは流行3→流行2→流行1");
            start_turn(h, rng);
            bool wakuwaku = false;
            for (int uid : h.hand) {
                if (h.cards[uid].def->name == "ワクワクが止まらない") wakuwaku = true;
            }
            check(wakuwaku, "開始時手札に入るカスタマイズで、ワクワクが止まらないが1ターン目の手札にある");
            h.turn_trend[0] = 1;  // 1ターン目を流行2(1500%)にして好印象のスコアを確かめる
            int before = h.score;
            end_turn(h, rng);
            check_eq(h.score - before, 90, "好印象6 × 1500% → ターン終了時にスコア+90");
            h.score = 1001;
            check_eq(static_cast<int>(rating_points(h)), 1201, "ラウンド1の獲得点はスコア×1.2(切り捨て)");

            Exam fill = ex;
            std::vector<DeckCard> small(hdeck.begin(), hdeck.begin() + 15);
            State fs = init_state(small, fill, rng);
            check_eq(static_cast<int>(fs.cards.size()), 22, "15枚のデッキは応援棒で22枚になる");
        }
        {
            State s = f.state_with_any("アピールの基本");
            s.cards[0].hif = HifAbility::Uses;
            s.cards[0].hif_left = 2;
            s.genki = 10;
            use_card(s, 0, f.rng);
            check_eq(s.uses_left, 1, "HIFアビリティ(使用数追加)でもう1枚使える");
            check_eq(s.cards[0].hif_left, 1, "残り1回");
        }

        std::cout << "Pドリンク・Pアイテム\n";
        {
            ItemDb items = load_items("data/drinks.csv", "data/pitems.csv", "data/item_effects.csv");
            check_eq(static_cast<int>(std::count_if(items.begin(), items.end(),
                                                    [](const auto& kv) { return kv.second.kind == "drink"; })),
                     28, "Pドリンクは28種");
            Loadout lo = load_loadout("data/loadout_logic_motivation_sample.csv", items);
            check_eq(static_cast<int>(lo.drinks.size()), 4, "持ち込みドリンクは4本");
            check_eq(static_cast<int>(lo.pitems.size()), 2, "Pアイテムは2つ");

            std::vector<DeckCard> hdeck = load_deck("data/deck_logic_motivation_sample.csv", f.db);
            check_eq(static_cast<int>(hdeck.size()), 23, "証明し続ける一番星を入れて23枚");
            Exam ex = load_run("data/runs/hif_r1_ume_motivation.csv").exam;
            ex.turn_order = {1, 1, 2, 1, 2, 3, 2, 3, 1};  // 流行1(Da)は1・2・4・9ターン目
            Rng rng(9);
            State s = init_state(hdeck, ex, rng, &lo);
            start_turn(s, rng);
            // 特製ハツボシエキス: 体力-2、消費体力増加、次のアクティブを2回発動
            int hp = s.hp;
            int idx = -1;
            for (int i = 0; i < static_cast<int>(s.drinks.size()); ++i) {
                if (s.drinks[i]->name == "特製ハツボシエキス") idx = i;
            }
            use_drink(s, idx, rng);
            check_eq(s.hp, hp - 2, "特製ハツボシエキスで体力-2");
            check_eq(s.double_next, 1, "次のアクティブスキルカードを2回発動");
            check_eq(static_cast<int>(s.drinks.size()), 3, "ドリンクは3本に減る");
            check_eq(s.uses_left, 1, "ドリンクはスキルカードの使用数を減らさない");

            // 夢を創るステッキ: 3ターン目の終了時に元気の110%分パラメータ上昇、元気0
            State t = init_state(hdeck, ex, rng, &lo);
            t.turn = 3;
            t.genki = 100;
            t.good_impression = 0;
            t.uses_left = 0;
            for (ActiveTrigger& tr : t.triggers) tr.counter = 2;  // 2回のターン終了は済んだことにする
            end_turn(t, rng);
            check_eq(t.score, 110 * ex.trend_bonus[1] / 100, "3ターン目の終了時に元気100の110%分 × 流行2(Vo)のボーナス");
            check_eq(t.genki, 0, "元気は0になる");

            // 寝心地は良好: ダンスターンにやる気が増えると、好印象・やる気増加量増加+50%
            State d = init_state(hdeck, ex, rng, &lo);
            d.turn = 4;  // Da(流行1)のターン
            d.hand.clear();
            d.deck.clear();
            for (const DeckCard& c : d.cards) {
                if (c.def->name == "イメトレ") d.hand.push_back(c.uid);
                else d.discard.push_back(c.uid);
            }
            d.uses_left = 1;
            d.motivation = 0;
            use_card(d, d.hand[0], rng);
            bool buffed = false;
            for (const Buff& b : d.buffs) buffed = buffed || (b.kind == kMotGainUp && b.value == 50);
            check(buffed, "ダンスターンにやる気が増えると、やる気増加量増加+50%が付く");
        }

        {  // あたしがいるよ: 「元気を0にする」で減った元気も、消費した元気に数える
            std::vector<DeckCard> hdeck = load_deck("data/deck_logic_motivation_sample.csv", f.db);
            State s;
            s.exam = f.exam;
            s.turn = 1;
            s.hp = 30;
            s.cards = hdeck;
            int atashi = -1, todoite = -1;
            for (const DeckCard& c : hdeck) {
                if (c.def->name == "あたしがいるよ") atashi = c.uid;
                else if (c.def->name == "届いて!") todoite = c.uid;
                else s.discard.push_back(c.uid);
            }
            s.hand = {atashi, todoite};
            s.uses_left = 2;
            use_card(s, atashi, f.rng);  // 元気+2・やる気+3 → 元気5
            s.genki = 50;
            use_card(s, todoite, f.rng);  // 元気50を0にする
            check_eq(s.consumed_genki, 50, "届いて!で0にした元気50を、消費した元気に数える");
            end_turn(s, f.rng);
            // 引いたカードの効果が混ざらないよう、ほかのカードは除外に置く
            s.exile.insert(s.exile.end(), s.discard.begin(), s.discard.end());
            s.discard.clear();
            int before = s.genki;
            start_turn(s, f.rng);
            check_eq(s.genki - before, 40, "次のターン開始時、元気0なら消費した元気50の80%(40)元気が増える");
        }

        {  // トラブルカード
            State s = f.state_with_any("眠気");
            check(can_use(s, 0), "眠気は使える");
            int score = s.score, hp = s.hp;
            use_card(s, 0, f.rng);
            check(s.exile.size() == 1 && s.score == score && s.hp == hp, "眠気を使うと何も起こらず除外に移動");
        }

        {  // せのびの魔法を先に使っても、ターン開始時は あたしがいるよ が先に発動する(ゲームで確認済み)
            std::vector<DeckCard> hdeck = load_deck("data/deck_logic_motivation_sample.csv", f.db);
            State s;
            s.exam = f.exam;
            s.turn = 1;
            s.hp = 30;
            s.cards = hdeck;
            int atashi = -1, senobi = -1;
            for (const DeckCard& c : hdeck) {
                if (c.def->name == "あたしがいるよ") atashi = c.uid;
                else if (c.def->name == "せのびの魔法") senobi = c.uid;
                else s.exile.push_back(c.uid);
            }
            s.hand = {senobi, atashi};
            s.uses_left = 2;
            use_card(s, senobi, f.rng);
            use_card(s, atashi, f.rng);
            s.genki = 0;
            s.motivation = 0;
            s.consumed_genki = 50;
            s.logging = true;
            end_turn(s, f.rng);
            start_turn(s, f.rng);
            int ia = -1, is = -1;
            for (int i = 0; i < static_cast<int>(s.log.size()); ++i) {
                if (s.log[i].rfind("[発動] あたしがいるよ", 0) == 0 && ia < 0) ia = i;
                if (s.log[i].rfind("[発動] せのびの魔法", 0) == 0 && is < 0) is = i;
            }
            check(ia >= 0 && is > ia, "ターン開始時は あたしがいるよ → せのびの魔法 の順");
            check_eq(s.genki, 40 + 2, "元気0 → あたしがいるよ +40(消費した元気50の80%) → せのび +2");
        }

        std::cout << "再現モード\n";
        {
            std::vector<DeckCard> hdeck = load_deck("data/deck_logic_motivation_sample.csv", f.db);
            Exam ex = load_run("data/runs/hif_r1_ume_motivation.csv").exam;
            Rng rng(11);
            State s = init_state(hdeck, ex, rng);
            s.forced_draws = {"アイドル魂", "届いて!", "せのびの魔法"};
            start_turn(s, rng);
            std::vector<std::string> names;
            for (int u : s.hand) names.push_back(s.cards[u].def->name);
            check(names.size() == 3 && names[1] == "届いて!" && names[2] == "せのびの魔法",
                  "指定した順番どおりにカードを引く");
            check(s.replay_errors.empty(), "指定どおりに引けたのでエラーなし");
            check(same_card_name("届いて！+[C]", "届いて!"), "名前の+・[C]・全角！の違いは無視して比べる");
        }

        std::cout << "コンテンツとアイドルの設定\n";
        {
            RunConfig rc = load_run("data/runs/hif_r1_ume_motivation.csv");
            check(rc.exam.trend_attr == std::vector<std::string>{"Da", "Vo", "Vi"}, "花海佑芽は流行1が Da");
            check_eq(rc.exam.max_turn, 9, "H.I.F ラウンド1は9ターン");
            check_eq(rc.exam.rating_percent, 120, "ラウンド1の獲得点は1.2倍");
            check_eq(rc.exam.trend_bonus[0], 4000, "流行1のスコアボーナス");
            RunConfig r2 = load_run("data/runs/hif_r2_ume_motivation.csv");
            check(r2.exam.max_turn == 12 && r2.exam.trend_turns == std::vector<int>{5, 4, 3}, "ラウンド2は12ターン、5/4/3");
            {
                std::ofstream out("tests/tmp_run.csv");
                out << "key,value\ncontent,hif_r2\nidol,temari\ndeck,data/deck_logic_motivation_sample.csv\n"
                       "bonus_1,3000\nbonus_2,2000\nbonus_3,1000\n";
            }
            RunConfig t = load_run("tests/tmp_run.csv");
            std::remove("tests/tmp_run.csv");
            check(t.exam.trend_attr == std::vector<std::string>{"Vo", "Da", "Vi"}, "月村手毬に変えると流行1が Vo");
            check(t.exam.trend_turns == std::vector<int>{6, 3, 3}, "手毬は突出型なのでラウンド2は 6/3/3");
            check_eq(t.exam.max_hp, 36, "手毬の最大体力(アイドルの設定から)");
            check_eq(t.exam.start_hp, 36, "開始時の体力を書かなければ最大体力");
        }

        std::cout << "Pアイドルとアイドルへの道\n";
        {
            auto write_run = [](const std::string& body) {
                std::ofstream out("tests/tmp_run.csv");
                out << "key,value\n" << body;
            };
            // 千奈(Campus mode): 初期23。特訓5・才能開花4なら +3 +3 +3 = 32
            write_run("content,hif_r1\np_idol,china_campus\ndeck,data/deck_logic_motivation_sample.csv\n"
                      "bonus_1,1\nbonus_2,1\nbonus_3,1\n");
            RunConfig a = load_run("tests/tmp_run.csv");
            check_eq(a.exam.max_hp, 23, "千奈(特訓0・才能開花0)の最大体力は初期値23");
            check(a.exam.trend_attr == std::vector<std::string>{"Da", "Vi", "Vo"}, "Pアイドルからキャラクター(千奈)の流行が決まる");
            std::remove("tests/tmp_run.csv");

            RunConfig u = load_run("data/runs/hif_r1_ume_motivation.csv");
            check(u.unique_card_plus, "佑芽(特訓6)は固有スキルカード あたしがいるよ が+");
            check(!u.unique_pitem_plus, "佑芽(才能開花0)は固有Pアイテム 夢を創るステッキ が無印");

            RunConfig road = load_run("data/runs/road_mot1_09_ume.csv");
            check_eq(road.exam.max_turn, 16, "アイドルへの道 やる気ステージ9は16ターン");
            std::vector<DeckCard> rdeck = load_deck(road.deck_path, f.db);
            ItemDb items = load_items("data/drinks.csv", "data/pitems.csv", "data/item_effects.csv");
            Loadout lo = load_loadout(road.items_path, items);
            apply_run(road, rdeck, lo, items);
            check_eq(static_cast<int>(road.exam.stage_events.size()), 5, "応援・トラブル6つのうち読み取れた5つが入る");
            Rng rng(3);
            State s = init_state(rdeck, road.exam, rng, &lo);
            start_turn(s, rng);
            check_eq(s.cost_up_turns, 16, "1ターン目: 消費体力増加16ターン");
        }
        {  // アイドルへの道 ステージ24(やる気): ターンの並び・応援/トラブル・初星ライト
            RunConfig r = load_run("data/runs/road_s24_mot_ume.csv");
            check_eq(r.exam.max_turn, 18, "ステージ24は18ターン");
            check(r.exam.trend_turns == std::vector<int>{7, 6, 5}, "佑芽(バランス型)のターン配分は 7/6/5");
            check(r.exam.trend_bonus == std::vector<int>{100, 100, 100}, "bonus_mode=none ならスコアボーナスなし(100%)");
            RunConfig rf = load_run("data/runs/road_s24_mot_ume.csv", {{"bonus_mode", "fixed"}});
            check(rf.exam.trend_bonus == std::vector<int>{2407, 1864, 423}, "--set bonus_mode=fixed で bonus_1〜3 を使う");
            RunConfig rr = load_run("data/runs/road_s24_mot_ume.csv", {{"bonus_mode", "random"}});
            {
                Rng br(11);
                State bs = init_state(f.deck, rr.exam, br);
                check(bs.exam.trend_bonus[0] >= 1000 && bs.exam.trend_bonus[0] <= 3000 && bs.exam.trend_bonus[2] >= 200 &&
                          bs.exam.trend_bonus[2] <= 2000,
                      "bonus_mode=random なら幅の中から乱数で決まる");
                const auto& tt = bs.turn_trend;
                check(tt.size() == 18 && tt[15] == 2 && tt[16] == 1 && tt[17] == 0, "最後の3ターンは流行3→2→1");
            }
            std::vector<DeckCard> d = load_deck(r.deck_path, f.db);
            ItemDb items = load_items("data/drinks.csv", "data/pitems.csv", "data/item_effects.csv");
            Loadout lo = load_loadout(r.items_path, items);
            apply_run(r, d, lo, items);
            check_eq(static_cast<int>(r.exam.stage_events.size()), 5, "ステージ24(やる気)の応援・トラブル5つ");
            check_eq(static_cast<int>(lo.pitems.size()), 4, "初星ライト(紫)(オレンジ)が足される");
            Rng rng(5);
            State s = init_state(d, r.exam, rng, &lo);
            start_turn(s, rng);
            s.motivation = 3;
            step(s, PlayerAction::rest(), rng);  // 2ターン目開始: やる気2以上なら好印象+10
            check(s.good_impression >= 10, "2ターン目開始: やる気2以上で好印象+10");
            int before = static_cast<int>(s.cards.size());
            int deck_before = static_cast<int>(s.deck.size());
            // アクティブを使うと初星ライト(紫)で手札1枚が山札の一番下に複製される
            std::vector<int> hand = s.hand;
            for (int uid : hand) {
                const DeckCard& c = s.cards[uid];
                if (c.def->type == CardType::Active && s.hand.size() >= 2 && can_use(s, uid)) {
                    step(s, PlayerAction::use(uid), rng);
                    check_eq(static_cast<int>(s.cards.size()), before + 1, "初星ライト(紫): カードが1枚複製される");
                    check(std::find(s.deck.begin(), s.deck.end(), before) != s.deck.end() || std::find(s.hand.begin(), s.hand.end(), before) != s.hand.end(), "複製は山札に入る");
                    (void)deck_before;
                    break;
                }
            }
        }
        {  // 最後まで休み続けても止まらないこと
            Rng rng(42);
            State s = init_state(f.deck, f.exam, rng);
            start_turn(s, rng);
            int guard = 0;
            while (!is_end(s) && guard++ < 100) step(s, PlayerAction::rest(), rng);
            check(is_end(s) && s.turn == f.exam.max_turn + 1, "8ターンで試験が終わる");
        }
    } catch (const std::exception& e) {
        std::cout << "エラー: " << e.what() << "\n";
        return 1;
    }

    std::cout << "\n" << g_passed << " 件成功、" << g_failed << " 件失敗\n";
    return g_failed == 0 ? 0 : 1;
}
