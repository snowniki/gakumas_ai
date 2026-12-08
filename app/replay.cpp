// 再現モード: ゲームで実際に起きたこと(引いたカード・使った操作・画面の数値)を書いた csv を読み、
// シミュレーターで同じように進めて、数値がずれた場所を報告する
//
//   使い方: ./replay 再現.csv --run 挑戦の設定.csv [--quiet]
//      または ./replay 再現.csv --deck デッキ.csv --exam 試験.csv [--items 持ち込み.csv] [--quiet]
//     例: ./replay data/replay_sample.csv --run data/runs/hif_r1_ume_motivation.csv
//     --quiet を付けると、詳しい記録を出さずに比べた結果だけを出す
//     --shuffle-report 出力.csv を付けると、シャッフルの調査用に「並べ替える前の順番」と「実際に引いた順番」を書き出す
//       (python tools/shuffle_compare.py で、何枚のときにどう並べ替えられたかを比べられる)
//
// 再現用の csv(type,turn,value,note)
//   attrs : 各ターンの属性を / 区切りで(例 Da/Da/Vo/Vi/Vo/Da/Vi/Vo/Da)。省略すると乱数
//   draw  : 引いたカードの名前。書いた順に引く(ターン開始時・効果で引いたときの両方)
//   pick  : ランダムに選ぶ効果(証明し続ける一番星の「ランダムなメンタルカードを山札の一番上へ」など)で選ばれたカード
//   use   : 使ったスキルカードの名前
//   drink : 使ったPドリンクの名前
//   rest  : 休んだ
//   check : 画面の数値。「元気=46;やる気=12」のように書く(書いたものだけ比べる)。
//           その行までの操作が終わった時点の数値と比べる(ターンが終わる操作のあとは、次のターンの開始後)
//   turn 列は確認用。書いてあれば、そのターンにいるかを確かめる
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

#include "csv.hpp"
#include "game.hpp"
#include "loader.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

// 「元気=46;やる気=12」→ {元気:46, やる気:12}
std::map<std::string, int> parse_check(const std::string& text) {
    std::map<std::string, int> out;
    std::stringstream ss(text);
    std::string item;
    while (std::getline(ss, item, ';')) {
        if (item.empty()) continue;
        size_t eq = item.find('=');
        if (eq == std::string::npos) throw std::runtime_error("check の書き方が違います(例 元気=46): " + item);
        std::string key = item.substr(0, eq);
        while (!key.empty() && key.front() == ' ') key.erase(key.begin());
        while (!key.empty() && key.back() == ' ') key.pop_back();
        out[key] = std::stoi(item.substr(eq + 1));
    }
    return out;
}

bool actual_value(const State& s, const std::string& key, int& v) {
    static const std::map<std::string, int State::*> fields = {
        {"スコア", &State::score}, {"体力", &State::hp}, {"元気", &State::genki}, {"やる気", &State::motivation},
        {"好印象", &State::good_impression}, {"好調", &State::good_condition}, {"絶好調", &State::perfect_condition},
        {"集中", &State::concentration}, {"全力値", &State::full_power}, {"ターン", &State::turn},
    };
    auto it = fields.find(key);
    if (it != fields.end()) {
        v = s.*(it->second);
        return true;
    }
    if (key == "手札") v = static_cast<int>(s.hand.size());
    else if (key == "山札") v = static_cast<int>(s.deck.size());
    else if (key == "捨て札") v = static_cast<int>(s.discard.size());
    else if (key == "除外") v = static_cast<int>(s.exile.size());
    else return false;
    return true;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::string replay_path, deck_path, exam_path, items_path, run_path, shuffle_report;
    bool quiet = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--deck" && i + 1 < argc) deck_path = argv[++i];
        else if (a == "--exam" && i + 1 < argc) exam_path = argv[++i];
        else if (a == "--items" && i + 1 < argc) items_path = argv[++i];
        else if (a == "--run" && i + 1 < argc) run_path = argv[++i];
        else if (a == "--shuffle-report" && i + 1 < argc) shuffle_report = argv[++i];
        else if (a == "--quiet") quiet = true;
        else if (a == "--set" && i + 1 < argc) ++i;  // load_run で使う
        else replay_path = a;
    }
    if (replay_path.empty() || (run_path.empty() && (deck_path.empty() || exam_path.empty()))) {
        std::cerr << "使い方: ./replay 再現.csv --run 挑戦の設定.csv [--quiet]\n"
                     "   または ./replay 再現.csv --deck デッキ.csv --exam 試験.csv [--items 持ち込み.csv] [--quiet]\n";
        return 1;
    }
    try {
        CardDb db = load_cards("data/cards.csv");
        load_effects("data/effects.csv", db);
        set_card_pool(card_pool(db));
        Exam exam;
        RunConfig rc;
        if (!run_path.empty()) {
            rc = load_run(run_path, parse_set_args(argc, argv));
            deck_path = rc.deck_path;
            if (items_path.empty()) items_path = rc.items_path;
            exam = rc.exam;
        } else {
            exam = load_exam(exam_path);
        }
        std::vector<DeckCard> deck = load_deck(deck_path, db);
        ItemDb items = load_items("data/drinks.csv", "data/pitems.csv", "data/item_effects.csv");
        Loadout loadout;
        if (!items_path.empty()) loadout = load_loadout(items_path, items);
        if (!run_path.empty()) {
            apply_run(rc, deck, loadout, items);
            exam = rc.exam;
        }

        CsvTable t = read_csv(replay_path);
        Rng rng(1);
        State s = init_state(deck, exam, rng, &loadout);
        s.logging = true;
        {
            // 試験開始時のシャッフル(0回目)の記録。並べ替える前の順番は「デッキの csv の順」と考える(仮説)
            ShuffleRecord first;
            for (const DeckCard& c : s.cards) {
                if (c.version().start_in_hand) first.inserted.push_back(c.uid);  // 最初から手札に入るカードは除く
                else first.input.push_back(c.uid);
            }
            s.shuffles.push_back(first);
        }
        for (const CsvRow& r : t.rows) {
            const std::string& type = t.get(r, "type");
            if (type == "draw") s.forced_draws.push_back(t.get(r, "value"));
            if (type == "pick") s.forced_picks.push_back(t.get(r, "value"));
            if (type == "attrs") {
                // 属性名から流行の番号に直す
                std::vector<int> trend;
                std::stringstream ss(t.get(r, "value"));
                std::string a;
                while (std::getline(ss, a, '/')) {
                    int idx = -1;
                    for (size_t k = 0; k < exam.trend_attr.size(); ++k) {
                        if (exam.trend_attr[k] == a) idx = static_cast<int>(k);
                    }
                    if (idx < 0) throw std::runtime_error(t.where(r) + "知らない属性です: " + a);
                    trend.push_back(idx);
                }
                s.turn_trend = trend;
            }
        }

        size_t shown = 0;
        auto flush = [&] {
            for (; shown < s.log.size(); ++shown) {
                if (!quiet) std::cout << "    " << s.log[shown] << "\n";
            }
        };
        start_turn(s, rng);
        flush();
        for (const std::string& e : s.replay_errors) std::cout << "  ★" << e << "\n";
        s.replay_errors.clear();

        int checks = 0, ng = 0;
        bool stopped = false;
        for (const CsvRow& r : t.rows) {
            const std::string& type = t.get(r, "type");
            const std::string& value = t.get(r, "value");
            std::string turn_s = t.get_or(r, "turn");
            if (type == "draw" || type == "pick" || type == "attrs" || type.empty()) continue;
            if (is_end(s) && type != "check") {
                std::cout << t.where(r) << "試験はもう終わっています\n";
                stopped = true;
                break;
            }
            if (!turn_s.empty() && type != "check" && std::stoi(turn_s) != s.turn) {
                std::cout << t.where(r) << "★ターンがずれています(ファイルはターン" << turn_s << "、シミュレーターはターン"
                          << s.turn << ")\n";
            }
            if (type == "use") {
                int uid = -1;
                for (int u : s.hand) {
                    if (same_card_name(s.cards[u].display_name(), value)) uid = u;
                }
                if (uid < 0) {
                    std::cout << t.where(r) << "★「" << value << "」が手札にありません。手札:";
                    for (int u : s.hand) std::cout << " " << s.cards[u].display_name();
                    std::cout << "\n";
                    stopped = true;
                    break;
                }
                if (!can_use(s, uid)) {
                    std::cout << t.where(r) << "★「" << value << "」はシミュレーターでは使えません\n";
                    stopped = true;
                    break;
                }
                std::cout << "[ターン" << s.turn << "] 使う: " << value << "\n";
                step(s, PlayerAction::use(uid), rng);
            } else if (type == "drink") {
                int idx = -1;
                for (int k = 0; k < static_cast<int>(s.drinks.size()); ++k) {
                    if (same_card_name(s.drinks[k]->name, value)) idx = k;
                }
                if (idx < 0 || !can_drink(s, idx)) {
                    std::cout << t.where(r) << "★ドリンク「" << value << "」を使えません\n";
                    stopped = true;
                    break;
                }
                std::cout << "[ターン" << s.turn << "] ドリンク: " << value << "\n";
                step(s, PlayerAction::drink(idx), rng);
            } else if (type == "rest") {
                std::cout << "[ターン" << s.turn << "] 休む\n";
                step(s, PlayerAction::rest(), rng);
            } else if (type == "check") {
                flush();
                std::map<std::string, int> want = parse_check(value);
                std::string line;
                bool ok = true;
                for (const auto& [key, v] : want) {
                    int actual = 0;
                    if (!actual_value(s, key, actual)) throw std::runtime_error(t.where(r) + "知らない項目です: " + key);
                    ++checks;
                    if (actual != v) {
                        ok = false;
                        ++ng;
                        line += "  " + key + " ゲーム" + std::to_string(v) + " / シミュ" + std::to_string(actual);
                    }
                }
                std::cout << (ok ? "  ✓ 一致 " : "  ★ずれ ") << "(ターン" << s.turn << ")" << (ok ? "" : line) << "\n";
                continue;
            } else {
                throw std::runtime_error(t.where(r) + "type が知らない値です: " + type);
            }
            flush();
            for (const std::string& e : s.replay_errors) std::cout << "  ★" << e << "\n";
            s.replay_errors.clear();
        }
        flush();
        if (!shuffle_report.empty()) {
            // 1回のシャッフルごとに: 何回目か、枚数、並べ替える前の順番、引いたカードが並べ替える前の何番目だったか
            std::ofstream out(shuffle_report, std::ios::binary);
            out << "\xEF\xBB\xBF" << "replay,cycle,n,input,positions,note\n";
            for (const ShuffleRecord& sr : s.shuffles) {
                std::string input, positions;
                for (size_t k = 0; k < sr.input.size(); ++k) input += (k ? "/" : "") + s.cards[sr.input[k]].display_name();
                int skipped = 0;
                for (int uid : sr.drawn) {
                    if (std::find(sr.inserted.begin(), sr.inserted.end(), uid) != sr.inserted.end()) {
                        ++skipped;  // 効果で上に置かれたカードは並べ替えと関係ない
                        continue;
                    }
                    auto it = std::find(sr.input.begin(), sr.input.end(), uid);
                    positions += (positions.empty() ? "" : "/") +
                                 (it == sr.input.end() ? std::string("?") : std::to_string(it - sr.input.begin()));
                }
                out << replay_path << "," << sr.cycle << "," << sr.input.size() << "," << input << "," << positions << ","
                    << (skipped ? "効果で山札の上に置かれたカード" + std::to_string(skipped) + "枚を除いた" : "") << "\n";
            }
            std::cout << "シャッフルの記録を " << shuffle_report << " に書き出しました(" << s.shuffles.size() << "回分)\n";
        }
        std::cout << "\n比べた数値 " << checks << " 個のうち、ずれ " << ng << " 個";
        if (stopped) std::cout << "(途中で止まりました)";
        std::cout << "\n最終スコア " << s.score << "\n";
        return ng == 0 && !stopped ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "エラー: " << e.what() << "\n";
        return 1;
    }
}
