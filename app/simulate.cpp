// たくさんの試験を自動で回して、エラーが出ないか・平均スコアはどのくらいかを調べる
//   gakumas_ai フォルダ(data/ がある場所)で実行する
//
//   使い方1(全カードの動作確認): ./simulate [1プランあたりの試験数(既定 2000)]
//     - プランごとに、効果を読み取れたカードからランダムに15枚のデッキを作る
//   使い方2(挑戦の設定を指定): ./simulate --run data/runs/hif_r1_ume_motivation.csv [試験数] [--trace] [--seed N]
//   使い方3(デッキと試験を指定): ./simulate --deck デッキ.csv --exam 試験.csv [--items 持ち込み.csv] [試験数] [--trace]
//     - 例: ./simulate --run data/runs/hif_r1_ume_motivation.csv 1000
//     - --trace を付けると、貪欲方針の1試験を1手ずつ表示する(--seed N でシード値を指定、--export 出力.csv で再現用の記録を保存)
//
//   どちらも「ランダムに選ぶ」と「1手先だけ見てスコアが一番伸びるものを選ぶ(貪欲)」の2つの方針で遊び、
//   毎手 check_invariants でカードの紛失・重複などを調べ、例外も記録する
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

#include "game.hpp"
#include "loader.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

constexpr int kDeckSize = 15;

bool usable_def(const CardDef& d) {
    return d.type != CardType::Trouble && d.base.exists && d.base.has_effects;
}

std::vector<DeckCard> random_deck(const std::vector<const CardDef*>& candidates, Rng& rng) {
    std::vector<DeckCard> deck;
    std::set<std::string> taken;
    std::uniform_int_distribution<size_t> pick(0, candidates.size() - 1);
    std::uniform_int_distribution<int> coin(0, 1);
    int guard = 0;
    while (static_cast<int>(deck.size()) < kDeckSize && guard++ < 10000) {
        const CardDef* d = candidates[pick(rng)];
        if (d->no_duplicate && taken.count(d->id)) continue;
        taken.insert(d->id);
        DeckCard c;
        c.uid = static_cast<int>(deck.size());
        c.card_id = d->id;
        c.def = d;
        c.plus = coin(rng) == 1 && d->plus.exists && d->plus.has_effects;
        deck.push_back(c);
    }
    return deck;
}

// 1手先を試して「スコア + 少しの状態の良さ」が一番高い行動を選ぶ
long long state_value(const State& s) {
    return 100LL * s.score + 3 * s.hp + 2 * s.genki + 20 * s.good_condition + 20 * s.perfect_condition +
           15 * s.concentration + 30 * s.good_impression + 10 * s.motivation + 10 * s.full_power;
}

// 1手先を試して「スコア + 少しの状態の良さ」が一番高い行動を選ぶ。
// ドリンクは「ドリンクを飲んでから一番良いカードを使う」までを試して比べる
long long try_action(const State& s, const PlayerAction& a, Rng& rng, int depth) {
    State copy = s;
    Rng r = rng;
    step(copy, a, r);
    if (a.type != PlayerAction::Type::UseDrink || depth > 0 || is_end(copy)) return state_value(copy);
    long long best = state_value(copy);
    for (const PlayerAction& b : legal_actions(copy)) {
        if (b.type == PlayerAction::Type::UseDrink) continue;
        best = std::max(best, try_action(copy, b, r, depth + 1));
    }
    return best;
}

PlayerAction greedy(const State& s, Rng& rng) {
    std::vector<PlayerAction> actions = legal_actions(s);
    PlayerAction best = actions.back();
    long long best_value = -1;
    long long without_drink = -1;
    for (const PlayerAction& a : actions) {
        long long value = try_action(s, a, rng, 0);
        if (a.type != PlayerAction::Type::UseDrink) without_drink = std::max(without_drink, value);
        if (value > best_value) {
            best_value = value;
            best = a;
        }
    }
    // ドリンクは、使わない場合より良くなるときだけ使う
    if (best.type == PlayerAction::Type::UseDrink && best_value <= without_drink) {
        for (const PlayerAction& a : actions) {
            if (a.type != PlayerAction::Type::UseDrink && try_action(s, a, rng, 0) == without_drink) return a;
        }
    }
    return best;
}

PlayerAction random_policy(const State& s, Rng& rng) {
    std::vector<PlayerAction> actions = legal_actions(s);
    std::uniform_int_distribution<size_t> pick(0, actions.size() - 1);
    return actions[pick(rng)];
}

struct Stats {
    long long games = 0, total = 0, errors = 0;
    int best = 0;
};

const char* stance_name(Stance st) {
    switch (st) {
        case Stance::Strong1: return "強気";
        case Stance::Strong2: return "強気2";
        case Stance::Conserve1: return "温存";
        case Stance::Conserve2: return "温存2";
        case Stance::Relax: return "のんびり";
        case Stance::Full: return "全力";
        default: return "なし";
    }
}

// デッキと試験を指定して回す
int run_deck(const std::string& deck_path, const std::string& exam_path, const std::string& items_path, int games,
             bool trace, unsigned trace_seed, RunConfig* rc, const std::string& export_path) {
    CardDb db = load_cards("data/cards.csv");
    load_effects("data/effects.csv", db);
    set_card_pool(card_pool(db));
    std::vector<DeckCard> deck = load_deck(deck_path, db);
    Exam exam = rc ? rc->exam : load_exam(exam_path);
    ItemDb items = load_items("data/drinks.csv", "data/pitems.csv", "data/item_effects.csv");
    Loadout loadout;
    if (!items_path.empty()) loadout = load_loadout(items_path, items);
    if (rc) {
        apply_run(*rc, deck, loadout, items);  // Pアイドルの特訓・才能開花、ステージの応援・トラブル
        exam = rc->exam;
    }

    std::cout << exam.name << "(" << exam.max_turn << "ターン)  デッキ " << deck.size() << "枚  " << games
              << " 試験 × 2方針\n";
    if (!items_path.empty()) {
        std::cout << "ドリンク:";
        for (const ItemDef* d : loadout.drinks) std::cout << " " << d->name;
        std::cout << "\nPアイテム:";
        for (const auto& [d, plus] : loadout.pitems) std::cout << " " << d->name << (plus ? "+" : "");
        std::cout << "\n";
    }
    if (!exam.trend_attr.empty()) {
        std::cout << "スコアボーナス(" << exam.bonus_mode << "):";
        for (size_t i = 0; i < exam.trend_attr.size(); ++i) {
            std::cout << " " << exam.trend_attr[i] << " ";
            if (i < exam.bonus_ranges.size()) {
                std::cout << exam.bonus_ranges[i].first << "〜" << exam.bonus_ranges[i].second << "%";
            } else {
                std::cout << exam.trend_bonus[i] << "%";
            }
            std::cout << "(" << exam.trend_turns[i] << "ターン)";
        }
        std::cout << "\n";
    }
    std::cout << "\n";

    if (trace) {
        Rng rng(trace_seed);
        State s = init_state(deck, exam, rng, &loadout);
        s.logging = true;  // 起きたことを1つずつ表示する
        size_t shown = 0;
        start_turn(s, rng);
        while (!is_end(s)) {
            int turn = s.turn;
            std::cout << "ターン" << turn << "(" << turn_attr_name(s, turn) << " " << current_bonus_percent(s)
                      << "%) ドリンク残り" << s.drinks.size() << " 体力" << s.hp << " 元気" << s.genki << " やる気" << s.motivation << " 好印象"
                      << s.good_impression << " 指針" << stance_name(s.stance) << "\n  手札:";
            for (int uid : s.hand) std::cout << " " << s.cards[uid].display_name();
            std::cout << "\n";
            while (s.turn == turn && !is_end(s)) {
                PlayerAction a = greedy(s, rng);
                int before = s.score;
                std::string name = a.type == PlayerAction::Type::Rest       ? "休む"
                                   : a.type == PlayerAction::Type::UseDrink ? "[ドリンク] " + s.drinks[a.uid]->name
                                                                            : s.cards[a.uid].display_name();
                step(s, a, rng);
                std::cout << "  → " << name << "  スコア +" << (s.score - before) << "(計 " << s.score << ")\n";
                for (; shown < s.log.size(); ++shown) std::cout << "      " << s.log[shown] << "\n";
            }
        }
        std::cout << "最終スコア " << s.score << "  獲得点 " << rating_points(s) << "\n\n";
        if (!export_path.empty()) {
            std::ofstream out(export_path, std::ios::binary);
            out << "\xEF\xBB\xBF" << history_csv(s);
            std::cout << "再現用の記録を " << export_path << " に書き出しました\n\n";
        }
    }

    std::cout << std::left << std::setw(10) << "方針" << std::right << std::setw(12) << "平均" << std::setw(12)
              << "中央値" << std::setw(12) << "最高" << std::setw(12) << "平均獲得点" << std::setw(8) << "エラー"
              << "\n";
    std::map<std::string, std::string> first_error;
    for (int policy = 0; policy < 2; ++policy) {
        std::vector<int> scores;
        long long rating_total = 0;
        int errors = 0;
        for (int g = 0; g < games; ++g) {
            Rng rng(static_cast<unsigned>(g * 7919 + policy * 104729 + 17));
            std::string where;
            try {
                State s = init_state(deck, exam, rng, &loadout);
                start_turn(s, rng);
                int guard = 0;
                while (!is_end(s)) {
                    if (++guard > 1000) throw std::runtime_error("行動が多すぎます(無限ループ?)");
                    PlayerAction a = policy == 0 ? random_policy(s, rng) : greedy(s, rng);
                    where = a.type == PlayerAction::Type::Rest       ? "休む"
                            : a.type == PlayerAction::Type::UseDrink ? s.drinks[a.uid]->name
                                                                     : s.cards[a.uid].display_name();
                    step(s, a, rng);
                    std::string err = check_invariants(s);
                    if (!err.empty()) throw std::runtime_error(err);
                }
                scores.push_back(s.score);
                rating_total += rating_points(s);
            } catch (const std::exception& e) {
                ++errors;
                if (!first_error.count(e.what())) first_error[e.what()] = "直前の行動: " + where;
            }
        }
        std::sort(scores.begin(), scores.end());
        long long total = 0;
        for (int x : scores) total += x;
        size_t n = scores.size();
        std::cout << std::left << std::setw(10) << (policy == 0 ? "random" : "greedy") << std::right
                  << std::setw(12) << (n ? total / static_cast<long long>(n) : 0) << std::setw(12)
                  << (n ? scores[n / 2] : 0) << std::setw(12) << (n ? scores.back() : 0) << std::setw(12)
                  << (n ? rating_total / static_cast<long long>(n) : 0) << std::setw(8) << errors << "\n";
    }
    if (!first_error.empty()) {
        std::cout << "\nエラーの種類:\n";
        for (const auto& [msg, ctx] : first_error) std::cout << "  " << msg << "(" << ctx << ")\n";
        return 1;
    }
    std::cout << "\nエラーなし\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::string deck_path, exam_path, items_path, run_path, export_path;
    bool trace = false;
    unsigned trace_seed = 1;
    int games = -1;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--deck" && i + 1 < argc) deck_path = argv[++i];
        else if (arg == "--exam" && i + 1 < argc) exam_path = argv[++i];
        else if (arg == "--items" && i + 1 < argc) items_path = argv[++i];
        else if (arg == "--run" && i + 1 < argc) run_path = argv[++i];
        else if (arg == "--export" && i + 1 < argc) export_path = argv[++i];
        else if (arg == "--trace") trace = true;
        else if (arg == "--set" && i + 1 < argc) ++i;  // load_run で使う
        else if (arg == "--seed" && i + 1 < argc) trace_seed = static_cast<unsigned>(std::stoul(argv[++i]));
        else games = std::stoi(arg);
    }
    if (!run_path.empty()) {
        try {
            RunConfig rc = load_run(run_path, parse_set_args(argc, argv));
            return run_deck(rc.deck_path, "", items_path.empty() ? rc.items_path : items_path, games < 0 ? 1000 : games,
                            trace, trace_seed, &rc, export_path);
        } catch (const std::exception& e) {
            std::cerr << "エラー: " << e.what() << "\n";
            return 1;
        }
    }
    if (!deck_path.empty() || !exam_path.empty()) {
        if (deck_path.empty()) deck_path = "data/deck_sense_first.csv";
        if (exam_path.empty()) exam_path = "data/exam_sample.csv";
        try {
            return run_deck(deck_path, exam_path, items_path, games < 0 ? 1000 : games, trace, trace_seed, nullptr, export_path);
        } catch (const std::exception& e) {
            std::cerr << "エラー: " << e.what() << "\n";
            return 1;
        }
    }
    if (games < 0) games = 2000;
    try {
        CardDb db = load_cards("data/cards.csv");
        load_effects("data/effects.csv", db);
        set_card_pool(card_pool(db));
        Exam exam = load_exam("data/exam_sample.csv");

        std::map<std::string, int> used;  // カードごとの使用回数
        std::map<std::string, std::string> first_error;
        int total_supported = 0;
        for (const auto& [id, d] : db) {
            if (usable_def(d)) {
                used[d.name] = 0;
                ++total_supported;
            }
        }

        std::cout << "1プランあたり " << games << " 試験 × 2方針\n\n";
        std::cout << std::left << std::setw(10) << "プラン" << std::setw(10) << "方針" << std::right
                  << std::setw(10) << "平均" << std::setw(10) << "最高" << std::setw(10) << "エラー" << "\n";

        for (const std::string plan : {"sense", "logic", "anomaly"}) {
            std::vector<const CardDef*> candidates;
            for (const auto& [id, d] : db) {
                if (usable_def(d) && (d.plan == plan || d.plan == "free")) candidates.push_back(&d);
            }
            for (int policy = 0; policy < 2; ++policy) {
                Stats st;
                for (int g = 0; g < games; ++g) {
                    Rng rng(static_cast<unsigned>(g * 7919 + policy * 104729 + plan.size()));
                    std::vector<DeckCard> deck = random_deck(candidates, rng);
                    std::string where;
                    try {
                        State s = init_state(deck, exam, rng);
                        start_turn(s, rng);
                        int guard = 0;
                        while (!is_end(s)) {
                            if (++guard > 500) throw std::runtime_error("行動が多すぎます(無限ループ?)");
                            PlayerAction a = policy == 0 ? random_policy(s, rng) : greedy(s, rng);
                            where = a.type == PlayerAction::Type::Rest ? "休む" : s.cards[a.uid].display_name();
                            if (a.type == PlayerAction::Type::UseCard) ++used[s.cards[a.uid].def->name];
                            step(s, a, rng);
                            std::string err = check_invariants(s);
                            if (!err.empty()) throw std::runtime_error(err);
                        }
                        ++st.games;
                        st.total += s.score;
                        st.best = std::max(st.best, s.score);
                    } catch (const std::exception& e) {
                        ++st.errors;
                        std::string key = std::string(e.what());
                        if (!first_error.count(key)) first_error[key] = plan + " / 直前の行動: " + where;
                    }
                }
                std::cout << std::left << std::setw(10) << plan << std::setw(10)
                          << (policy == 0 ? "random" : "greedy") << std::right << std::setw(10)
                          << (st.games ? st.total / st.games : 0) << std::setw(10) << st.best << std::setw(10)
                          << st.errors << "\n";
            }
        }

        int never = 0;
        std::vector<std::string> never_names;
        for (const auto& [name, n] : used) {
            if (n == 0) {
                ++never;
                never_names.push_back(name);
            }
        }
        std::cout << "\n効果を読み取れたカード " << total_supported << " 種のうち、一度も使われなかったもの: "
                  << never << " 種\n";
        for (size_t i = 0; i < never_names.size() && i < 30; ++i) std::cout << "  " << never_names[i] << "\n";

        if (!first_error.empty()) {
            std::cout << "\nエラーの種類:\n";
            for (const auto& [msg, ctx] : first_error) std::cout << "  " << msg << "(" << ctx << ")\n";
            return 1;
        }
        std::cout << "\nエラーなし\n";
    } catch (const std::exception& e) {
        std::cerr << "エラー: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
