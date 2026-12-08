// ターミナルで自分が操作して試験を遊ぶ
//   使い方: ./gakumas [シード値] --run 挑戦の設定.csv
//      または ./gakumas [シード値] [デッキのcsv] [試験のcsv] [持ち込みのcsv]
//   ドリンクは d1、d2 … と入力すると使える
//   gakumas_ai フォルダ(data/ がある場所)で実行する
#include <iostream>
#include <stdexcept>
#include <string>

#include "game.hpp"
#include "loader.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

const char* stance_name(Stance st) {
    switch (st) {
        case Stance::Strong1: return "強気";
        case Stance::Strong2: return "強気2段階目";
        case Stance::Conserve1: return "温存";
        case Stance::Conserve2: return "温存2段階目";
        case Stance::Relax: return "のんびり";
        case Stance::Full: return "全力";
        default: return "なし";
    }
}

void print_state(const State& s) {
    const Exam& exam = s.exam;
    std::cout << "\n========== ターン " << s.turn << " / " << last_turn(s) << " " << turn_attr_name(s, s.turn)
              << "(スコアボーナス " << current_bonus_percent(s) << "%) ==========\n";
    std::cout << "スコア " << s.score << "  体力 " << s.hp << "/" << exam.max_hp << "  元気 " << s.genki
              << "  好調 " << s.good_condition << "  絶好調 " << s.perfect_condition << "  集中 "
              << s.concentration << "\n";
    std::cout << "好印象 " << s.good_impression << "  やる気 " << s.motivation << "  全力値 " << s.full_power
              << "  指針 " << stance_name(s.stance) << "  保留 " << s.hold.size() << "枚\n";
    std::vector<EffectStatus> effects = active_effects(s);
    if (!effects.empty()) {
        std::cout << "続いている効果:\n";
        for (const EffectStatus& e : effects) std::cout << "  ・" << e.name << "  [" << e.detail << "]\n";
    }
    std::cout << "山札 " << s.deck.size() << "枚  捨て札 " << s.discard.size() << "枚  除外 "
              << s.exile.size() << "枚\n";
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  // 日本語の文字化け対策
    SetConsoleCP(CP_UTF8);
#endif
    try {
        unsigned seed = argc > 1 ? static_cast<unsigned>(std::stoul(argv[1])) : std::random_device{}();

        CardDb db = load_cards("data/cards.csv");
        load_effects("data/effects.csv", db);
        set_card_pool(card_pool(db));
        std::string deck_path = argc > 2 ? argv[2] : "data/deck_sense_first.csv";
        std::string exam_path = argc > 3 ? argv[3] : "data/exam_sample.csv";
        std::string items_path = argc > 4 ? argv[4] : "";
        Exam exam;
        RunConfig rc;
        bool use_run = argc > 3 && std::string(argv[2]) == "--run";
        if (use_run) {
            rc = load_run(argv[3], parse_set_args(argc, argv));
            deck_path = rc.deck_path;
            items_path = rc.items_path;
            exam = rc.exam;
            std::cout << rc.content_name << " / " << rc.idol_name << "\n";
        } else {
            exam = load_exam(exam_path);
        }
        std::vector<DeckCard> deck = load_deck(deck_path, db);

        ItemDb items = load_items("data/drinks.csv", "data/pitems.csv", "data/item_effects.csv");
        Loadout loadout;
        if (!items_path.empty()) loadout = load_loadout(items_path, items);
        if (use_run) {
            apply_run(rc, deck, loadout, items);
            exam = rc.exam;
        }

        Rng rng(seed);
        State s = init_state(deck, exam, rng, &loadout);
        s.logging = true;  // 起きたことを1つずつ表示する
        if (!s.pitem_names.empty()) {
            std::cout << "Pアイテム:";
            for (const std::string& n : s.pitem_names) std::cout << " " << n;
            std::cout << "\n";
        }
        start_turn(s, rng);
        size_t shown = 0;
        auto flush_log = [&] {
            for (; shown < s.log.size(); ++shown) std::cout << s.log[shown] << "\n";
        };
        // 行動の前後で、数値がどう変わったかを1行で出す
        auto print_diff = [](const State& a, const State& b) {
            std::string out;
            auto add = [&](const char* name, int x, int y) {
                if (x != y) out += std::string("  ") + name + (y > x ? "+" : "") + std::to_string(y - x);
            };
            add("スコア", a.score, b.score);
            add("体力", a.hp, b.hp);
            add("元気", a.genki, b.genki);
            add("やる気", a.motivation, b.motivation);
            add("好印象", a.good_impression, b.good_impression);
            add("好調", a.good_condition, b.good_condition);
            add("集中", a.concentration, b.concentration);
            add("全力値", a.full_power, b.full_power);
            std::cout << "=> 変化:" << (out.empty() ? " なし" : out) << "\n";
        };
        std::cout << "シード値: " << seed << "(同じ値を指定すると同じ展開を再現できます)\n";

        while (!is_end(s)) {
            flush_log();
            print_state(s);
            std::cout << "手札:\n";
            for (size_t i = 0; i < s.hand.size(); ++i) {
                const DeckCard& c = s.cards[s.hand[i]];
                std::cout << "  " << i + 1 << ". " << c.display_name() << "(コスト "
                          << c.version().cost << ")" << (can_use(s, c.uid) ? "" : " [使えない]")
                          << "\n      " << c.version().text << "\n";
            }
            for (size_t i = 0; i < s.drinks.size(); ++i) {
                std::cout << "  d" << i + 1 << ". [ドリンク] " << s.drinks[i]->name
                          << (can_drink(s, static_cast<int>(i)) ? "" : " [使えない]") << "\n";
            }
            std::cout << "  0. 休む(体力+" << kRestHeal << ")\n";
            std::cout << "番号を入力 > " << std::flush;

            std::string line;
            if (!std::getline(std::cin, line)) return 0;
            if (!line.empty() && line[0] == 'd') {
                int d = -1;
                try {
                    d = std::stoi(line.substr(1)) - 1;
                } catch (...) {
                }
                if (can_drink(s, d)) {
                    State before = s;
                    step(s, PlayerAction::drink(d), rng);
                    flush_log();
                    print_diff(before, s);
                } else {
                    std::cout << "そのドリンクは使えません\n";
                }
                continue;
            }
            int choice = -1;
            try {
                choice = std::stoi(line);
            } catch (...) {
            }

            State before = s;
            if (choice == 0) {
                step(s, PlayerAction::rest(), rng);
                flush_log();
                print_diff(before, s);
            } else if (choice >= 1 && choice <= static_cast<int>(s.hand.size()) &&
                       can_use(s, s.hand[choice - 1])) {
                step(s, PlayerAction::use(s.hand[choice - 1]), rng);
                flush_log();
                print_diff(before, s);
            } else {
                std::cout << "その番号は選べません\n";
            }
        }

        flush_log();
        std::cout << "\n========== 試験終了 ==========\n";
        std::cout << "最終スコア: " << s.score << "  獲得点: " << rating_points(s) << "\n";
    } catch (const std::exception& e) {
        std::cerr << "エラー: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
