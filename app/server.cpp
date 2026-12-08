// ブラウザで遊ぶためのサーバー
//   使い方: ./server [ポート番号(省略時 8080)] --run 挑戦の設定.csv
//      または ./server [ポート番号] [デッキのcsv] [試験のcsv] [持ち込みのcsv]
//   gakumas_ai フォルダ(data/ と web/ がある場所)で実行し、ブラウザで http://localhost:8080 を開く
//
// ルールの計算はすべて src/ の C++ で行い、ブラウザは表示と操作だけを担当する。
// 外部ライブラリを使わないよう、localhost 専用の最小限の HTTP サーバーを自前で書いている。
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
using socket_t = SOCKET;
#define CLOSE_SOCKET closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
#define INVALID_SOCKET (-1)
#define CLOSE_SOCKET close
#endif

#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "game.hpp"
#include "loader.hpp"

namespace {

// ---------- JSON を組み立てる小さな道具 ----------

std::string json_str(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    return out + "\"";
}

std::string json_bool(bool b) { return b ? "true" : "false"; }

// ---------- 試験の進行を管理する ----------

struct Game {
    CardDb db;
    std::vector<DeckCard> deck;
    Exam exam;
    ItemDb items;
    Loadout loadout;
    State state;
    Rng rng;
    unsigned seed = 0;
    std::vector<std::string> log;

    void load(const std::string& deck_path, const std::string& exam_path, const std::string& items_path,
              RunConfig* rc = nullptr) {
        items = load_items("data/drinks.csv", "data/pitems.csv", "data/item_effects.csv");
        if (!items_path.empty()) loadout = load_loadout(items_path, items);
        db = load_cards("data/cards.csv");
        load_effects("data/effects.csv", db);
        set_card_pool(card_pool(db));
        deck = load_deck(deck_path, db);
        if (rc) {
            apply_run(*rc, deck, loadout, items);
            exam = rc->exam;
        } else {
            exam = load_exam(exam_path);
        }
    }

    void new_game(unsigned s) {
        seed = s;
        rng.seed(seed);
        state = init_state(deck, exam, rng, &loadout);
        state.logging = true;  // 起きたことを記録して画面の「詳しい記録」に出す
        start_turn(state, rng);
        log.clear();
    }
};

const char* cost_type_name(CostType t) {
    switch (t) {
        case CostType::Normal: return "normal";
        case CostType::Hp: return "hp";
        case CostType::GoodCondition: return "good_condition";
        case CostType::Concentration: return "concentration";
        case CostType::PerfectCondition: return "perfect_condition";
        case CostType::Motivation: return "motivation";
        case CostType::GoodImpression: return "good_impression";
        case CostType::FullPower: return "full_power";
        default: return "other";
    }
}

// カードが使えない理由(使えるなら空文字)
std::string unusable_reason(const State& s, int uid) {
    if (can_use(s, uid)) return "";
    const DeckCard& c = s.cards[uid];
    const CardVersion& v = c.version();
    if (c.def->type == CardType::Trouble) return "トラブルカードは使えません";
    if (!v.has_effects) return "このカードの効果はまだ読み取れていません";
    if (!use_conditions_ok(s, uid)) return "使用条件を満たしていません";
    switch (v.cost_type) {
        case CostType::Normal:
        case CostType::Hp: return "体力が足りません";
        case CostType::GoodCondition: return "好調のターン数が足りません";
        case CostType::Concentration: return "集中が足りません";
        case CostType::PerfectCondition: return "絶好調のターン数が足りません";
        case CostType::Motivation: return "やる気が足りません";
        case CostType::GoodImpression: return "好印象が足りません";
        case CostType::FullPower: return "全力値が足りません";
    }
    return "使えません";
}

const char* stance_name(Stance st) {
    switch (st) {
        case Stance::Strong1: return "強気";
        case Stance::Strong2: return "強気2";
        case Stance::Conserve1: return "温存";
        case Stance::Conserve2: return "温存2";
        case Stance::Relax: return "のんびり";
        case Stance::Full: return "全力";
        default: return "";
    }
}

// カードを使ったらどう変わるかを、状態のコピーで試して返す
std::string preview_json(const Game& g, int uid) {
    State after = g.state;
    after.logging = false;
    Rng rng = g.rng;  // 本物の乱数を進めないようにコピーを使う
    use_card(after, uid, rng);
    const State& b = g.state;
    std::ostringstream o;
    o << "{\"score\":" << after.score - b.score << ",\"hp\":" << after.hp - b.hp
      << ",\"genki\":" << after.genki - b.genki
      << ",\"good_condition\":" << after.good_condition - b.good_condition
      << ",\"perfect_condition\":" << after.perfect_condition - b.perfect_condition
      << ",\"concentration\":" << after.concentration - b.concentration
      << ",\"good_impression\":" << after.good_impression - b.good_impression
      << ",\"motivation\":" << after.motivation - b.motivation
      << ",\"full_power\":" << after.full_power - b.full_power << "}";
    return o.str();
}

const char* hif_name(HifAbility h) {
    switch (h) {
        case HifAbility::SleepyExile: return "眠気除外";
        case HifAbility::UsesDraw: return "使用数+1・ドロー";
        case HifAbility::Uses: return "使用数+1";
        default: return "";
    }
}

int hif_max(HifAbility h) { return h == HifAbility::Uses ? 2 : h == HifAbility::None ? 0 : 1; }

std::string zone_of(const State& s, int uid) {
    auto in = [&](const std::vector<int>& z) { return std::find(z.begin(), z.end(), uid) != z.end(); };
    if (in(s.hand)) return "手札";
    if (in(s.deck)) return "山札";
    if (in(s.discard)) return "捨て札";
    if (in(s.exile)) return "除外";
    if (in(s.hold)) return "保留";
    return "";
}

std::string card_json(const Game& g, int uid, bool with_preview) {
    const DeckCard& c = g.state.cards[uid];
    const CardVersion& v = c.version();
    std::string reason = with_preview ? unusable_reason(g.state, uid) : "";
    std::ostringstream o;
    o << "{\"uid\":" << uid << ",\"name\":" << json_str(c.display_name())
      << ",\"type\":" << json_str(c.def->type == CardType::Active ? "active" : c.def->type == CardType::Mental ? "mental" : "trouble")
      << ",\"cost\":" << v.cost << ",\"cost_type\":" << json_str(cost_type_name(v.cost_type))
      << ",\"text\":" << json_str(v.text) << ",\"once\":" << json_bool(c.def->once_per_lesson)
      << ",\"hif\":" << json_str(hif_name(c.hif)) << ",\"hif_left\":" << c.hif_left;
    if (with_preview) {
        o << ",\"usable\":" << json_bool(reason.empty()) << ",\"reason\":" << json_str(reason);
        if (reason.empty()) o << ",\"preview\":" << preview_json(g, uid);
    }
    o << "}";
    return o.str();
}

std::string zone_json(const Game& g, const std::vector<int>& zone) {
    std::string out = "[";
    for (size_t i = 0; i < zone.size(); ++i) {
        if (i) out += ",";
        out += card_json(g, zone[i], false);
    }
    return out + "]";
}

std::string state_json(const Game& g) {
    const State& s = g.state;
    bool ended = is_end(s);
    std::ostringstream o;
    o << "{\"seed\":" << g.seed << ",\"ended\":" << json_bool(ended) << ",\"turn\":" << s.turn
      << ",\"max_turn\":" << last_turn(s) << ",\"score\":" << s.score << ",\"hp\":" << s.hp
      << ",\"max_hp\":" << g.exam.max_hp << ",\"genki\":" << s.genki
      << ",\"good_condition\":" << s.good_condition << ",\"perfect_condition\":" << s.perfect_condition
      << ",\"concentration\":" << s.concentration << ",\"good_impression\":" << s.good_impression
      << ",\"motivation\":" << s.motivation << ",\"full_power\":" << s.full_power
      << ",\"enthusiasm\":" << s.enthusiasm << ",\"stance\":" << json_str(stance_name(s.stance))
      << ",\"uses_left\":" << s.uses_left << ",\"bonus\":" << current_bonus_percent(s)
      << ",\"exam_name\":" << json_str(s.exam.name) << ",\"attrs\":[" << [&] {
             std::string a;
             for (int t = 1; t <= last_turn(s); ++t) a += (t > 1 ? "," : "") + json_str(turn_attr_name(s, t));
             return a;
         }() << "]" << ",\"rest_heal\":" << kRestHeal << ",\"hand\":[";
    for (size_t i = 0; i < s.hand.size(); ++i) {
        if (i) o << ",";
        o << card_json(g, s.hand[i], !ended);
    }
    // 山札は順番を見せないよう、uid の順に並べ替えて返す
    std::vector<int> deck_sorted = s.deck;
    std::sort(deck_sorted.begin(), deck_sorted.end());
    o << "],\"deck\":" << zone_json(g, deck_sorted) << ",\"discard\":" << zone_json(g, s.discard)
      << ",\"exile\":" << zone_json(g, s.exile) << ",\"hold\":" << zone_json(g, s.hold) << ",\"drinks\":[" << [&] {
             std::string a;
             for (size_t i = 0; i < s.drinks.size(); ++i) {
                 a += std::string(i ? "," : "") + "{\"index\":" + std::to_string(i) +
                      ",\"name\":" + json_str(s.drinks[i]->name) + ",\"text\":" + json_str(s.drinks[i]->base.text) +
                      ",\"usable\":" + json_bool(!ended && can_drink(s, static_cast<int>(i))) + "}";
             }
             return a;
         }() << "],\"hif_cards\":[" << [&] {
             std::string a;
             for (const DeckCard& c : s.cards) {
                 if (c.hif == HifAbility::None) continue;
                 a += std::string(a.empty() ? "" : ",") + "{\"name\":" + json_str(c.display_name()) +
                      ",\"ability\":" + json_str(hif_name(c.hif)) + ",\"left\":" + std::to_string(c.hif_left) +
                      ",\"max\":" + std::to_string(hif_max(c.hif)) + ",\"zone\":" + json_str(zone_of(s, c.uid)) + "}";
             }
             return a;
         }() << "],\"effects\":[" << [&] {
             std::string a;
             for (const EffectStatus& e : active_effects(s)) {
                 a += std::string(a.empty() ? "" : ",") + "{\"label\":" + json_str(e.name) +
                      ",\"when\":" + json_str(e.detail) + ",\"rest\":\"\"}";
             }
             return a;
         }() << "],\"detail\":[" << [&] {
             std::string a;
             size_t from = s.log.size() > 400 ? s.log.size() - 400 : 0;
             for (size_t i = from; i < s.log.size(); ++i) a += (i > from ? "," : "") + json_str(s.log[i]);
             return a;
         }() << "],\"pitems\":[" << [&] {
             std::string a;
             for (size_t i = 0; i < s.pitem_names.size(); ++i) a += (i ? "," : "") + json_str(s.pitem_names[i]);
             return a;
         }() << "]" << ",\"log\":[";
    for (size_t i = 0; i < g.log.size(); ++i) {
        if (i) o << ",";
        o << json_str(g.log[i]);
    }
    o << "]}";
    return o.str();
}

// ---------- 操作 ----------

std::string sign(int v) { return (v >= 0 ? "+" : "") + std::to_string(v); }

void do_use(Game& g, int uid) {
    if (is_end(g.state)) throw std::runtime_error("試験は終わっています");
    if (uid < 0 || uid >= static_cast<int>(g.state.cards.size()) || !can_use(g.state, uid)) {
        throw std::runtime_error("そのカードは使えません");
    }
    int turn = g.state.turn;
    int score = g.state.score;
    std::string name = g.state.cards[uid].display_name();
    step(g.state, PlayerAction::use(uid), g.rng);
    g.log.push_back("ターン" + std::to_string(turn) + " " + name + " スコア" + sign(g.state.score - score));
}

void do_drink(Game& g, int index) {
    if (is_end(g.state)) throw std::runtime_error("試験は終わっています");
    if (!can_drink(g.state, index)) throw std::runtime_error("そのドリンクは使えません");
    int turn = g.state.turn;
    std::string name = g.state.drinks[index]->name;
    step(g.state, PlayerAction::drink(index), g.rng);
    g.log.push_back("ターン" + std::to_string(turn) + " ドリンク " + name);
}

void do_rest(Game& g) {
    if (is_end(g.state)) throw std::runtime_error("試験は終わっています");
    int turn = g.state.turn;
    int hp = g.state.hp;
    step(g.state, PlayerAction::rest(), g.rng);
    g.log.push_back("ターン" + std::to_string(turn) + " 休む 体力" + sign(g.state.hp - hp));
}

// ---------- HTTP ----------

struct Request {
    std::string method;
    std::string path;
    std::map<std::string, std::string> query;
};

Request parse_request(const std::string& raw) {
    Request r;
    std::istringstream in(raw);
    std::string target;
    in >> r.method >> target;
    size_t q = target.find('?');
    r.path = target.substr(0, q);
    if (q != std::string::npos) {
        std::istringstream qs(target.substr(q + 1));
        std::string pair;
        while (std::getline(qs, pair, '&')) {
            size_t eq = pair.find('=');
            if (eq != std::string::npos) r.query[pair.substr(0, eq)] = pair.substr(eq + 1);
        }
    }
    return r;
}

std::string response(int code, const std::string& type, const std::string& body, const std::string& extra = "") {
    const char* text = code == 200 ? "OK" : code == 400 ? "Bad Request" : "Not Found";
    std::ostringstream o;
    o << "HTTP/1.1 " << code << " " << text << "\r\n"
      << "Content-Type: " << type << "\r\n"
      << "Content-Length: " << body.size() << "\r\n"
      << "Cache-Control: no-store\r\n" << extra
      << "Connection: close\r\n\r\n"
      << body;
    return o.str();
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(path + " を開けません");
    std::ostringstream o;
    o << in.rdbuf();
    return o.str();
}

int to_int(const std::map<std::string, std::string>& q, const std::string& key) {
    auto it = q.find(key);
    if (it == q.end()) throw std::runtime_error(key + " がありません");
    try {
        return std::stoi(it->second);
    } catch (...) {
        throw std::runtime_error(key + " が数値ではありません");
    }
}

std::string handle(Game& g, const Request& r) {
    const std::string kJson = "application/json; charset=utf-8";
    try {
        if (r.method == "GET" && (r.path == "/" || r.path == "/index.html")) {
            return response(200, "text/html; charset=utf-8", read_file("web/index.html"));
        }
        if (r.method == "GET" && r.path == "/api/state") return response(200, kJson, state_json(g));
        if (r.method == "GET" && r.path == "/api/replay") {
            // 再現用の csv(Excel でも文字化けしないよう BOM を付ける)
            return response(200, "text/csv; charset=utf-8", "\xEF\xBB\xBF" + history_csv(g.state),
                            "Content-Disposition: attachment; filename=\"replay_seed" + std::to_string(g.seed) + ".csv\"\r\n");
        }
        if (r.method == "POST" && r.path == "/api/new") {
            unsigned seed = r.query.count("seed") ? static_cast<unsigned>(to_int(r.query, "seed"))
                                                  : std::random_device{}();
            g.new_game(seed);
            return response(200, kJson, state_json(g));
        }
        if (r.method == "POST" && r.path == "/api/use") {
            do_use(g, to_int(r.query, "uid"));
            return response(200, kJson, state_json(g));
        }
        if (r.method == "POST" && r.path == "/api/drink") {
            do_drink(g, to_int(r.query, "i"));
            return response(200, kJson, state_json(g));
        }
        if (r.method == "POST" && r.path == "/api/rest") {
            do_rest(g);
            return response(200, kJson, state_json(g));
        }
        return response(404, "text/plain; charset=utf-8", "not found");
    } catch (const std::exception& e) {
        return response(400, kJson, "{\"error\":" + json_str(e.what()) + "}");
    }
}

std::string read_request(socket_t client) {
    std::string raw;
    char buf[4096];
    while (raw.find("\r\n\r\n") == std::string::npos && raw.size() < 65536) {
        int n = recv(client, buf, sizeof(buf), 0);
        if (n <= 0) break;
        raw.append(buf, n);
    }
    return raw;
}

void send_all(socket_t client, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int n = send(client, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0) return;
        sent += n;
    }
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "エラー: ネットワークの初期化に失敗しました\n";
        return 1;
    }
#endif
    int port = argc > 1 ? std::stoi(argv[1]) : 8080;
    std::string deck_path = argc > 2 ? argv[2] : "data/deck_sense_first.csv";
    std::string exam_path = argc > 3 ? argv[3] : "data/exam_sample.csv";
    std::string items_path = argc > 4 ? argv[4] : "";
    std::string run_path = argc > 3 && std::string(argv[2]) == "--run" ? argv[3] : "";

    Game game;
    try {
        if (!run_path.empty()) {
            RunConfig rc = load_run(run_path, parse_set_args(argc, argv));
            game.load(rc.deck_path, "", rc.items_path, &rc);
            std::cout << rc.content_name << " / " << rc.idol_name << "\n";
        } else {
            game.load(deck_path, exam_path, items_path);
        }
        game.new_game(std::random_device{}());
        read_file("web/index.html");  // 起動時に画面のファイルがあるか確かめる
    } catch (const std::exception& e) {
        std::cerr << "エラー: " << e.what() << "\n";
        return 1;
    }

    socket_t server = socket(AF_INET, SOCK_STREAM, 0);
    if (server == INVALID_SOCKET) {
        std::cerr << "エラー: ソケットを作れません\n";
        return 1;
    }
    int yes = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // このパソコンからだけ接続できる
    if (bind(server, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(server, 8) != 0) {
        std::cerr << "エラー: ポート " << port << " を使えません(すでに使われている可能性があります)\n";
        return 1;
    }

    std::cout << "ブラウザで http://localhost:" << port << " を開いてください(終了は Ctrl + C)\n";
    while (true) {
        socket_t client = accept(server, nullptr, nullptr);
        if (client == INVALID_SOCKET) continue;
        std::string raw = read_request(client);
        if (!raw.empty()) send_all(client, handle(game, parse_request(raw)));
        CLOSE_SOCKET(client);
    }
}
