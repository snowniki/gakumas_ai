#include "loader.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <tuple>

#include "csv.hpp"

namespace {

std::runtime_error error(const CsvTable& t, const CsvRow& r, const std::string& msg) {
    return std::runtime_error(t.where(r) + msg);
}

int parse_int(const CsvTable& t, const CsvRow& r, const std::string& col) {
    const std::string& s = t.get(r, col);
    if (s.empty()) throw error(t, r, col + " が空です");
    size_t pos = 0;
    int v = 0;
    try {
        v = std::stoi(s, &pos);
    } catch (...) {
        pos = 0;
    }
    if (pos != s.size()) throw error(t, r, col + " が整数として読めません: " + s);
    return v;
}

bool parse_yes_no(const CsvTable& t, const CsvRow& r, const std::string& col) {
    const std::string& s = t.get(r, col);
    if (s == "yes") return true;
    if (s == "no") return false;
    throw error(t, r, col + " は yes か no にしてください: " + s);
}

CardType parse_card_type(const CsvTable& t, const CsvRow& r) {
    const std::string& s = t.get(r, "type");
    if (s == "active") return CardType::Active;
    if (s == "mental") return CardType::Mental;
    if (s == "trouble") return CardType::Trouble;
    throw error(t, r, "type が知らない値です: " + s);
}

CostType parse_cost_type(const CsvTable& t, const CsvRow& r, const std::string& col) {
    const std::string& s = t.get(r, col);
    if (s == "normal") return CostType::Normal;
    if (s == "hp") return CostType::Hp;
    if (s == "good_condition") return CostType::GoodCondition;
    if (s == "concentration") return CostType::Concentration;
    if (s == "perfect_condition") return CostType::PerfectCondition;
    if (s == "motivation") return CostType::Motivation;
    if (s == "good_impression") return CostType::GoodImpression;
    if (s == "full_power") return CostType::FullPower;
    throw error(t, r, col + " が知らない値です: " + s);
}

CardVersion read_version(const CsvTable& t, const CsvRow& r, const std::string& suffix) {
    CardVersion v;
    v.text = t.get(r, suffix.empty() ? "effect" : "effect" + suffix);
    if (t.get(r, "cost" + suffix).empty()) return v;  // この版は存在しない(LR の+版など)
    v.exists = true;
    v.cost_type = parse_cost_type(t, r, "cost_type" + suffix);
    v.cost = parse_int(t, r, "cost" + suffix);
    return v;
}

}  // namespace

CardDb load_cards(const std::string& path) {
    CsvTable t = read_csv(path);
    CardDb db;
    for (const CsvRow& r : t.rows) {
        CardDef c;
        c.id = t.get(r, "id");
        c.name = t.get(r, "name");
        c.plan = t.get(r, "plan");
        c.source = t.get(r, "source");
        c.rarity = t.get(r, "rarity");
        c.type = parse_card_type(t, r);
        c.once_per_lesson = parse_yes_no(t, r, "once_per_lesson");
        c.no_duplicate = parse_yes_no(t, r, "no_duplicate");
        c.base = read_version(t, r, "");
        c.plus = read_version(t, r, "_plus");
        if (db.count(c.id)) throw error(t, r, "id が重複しています: " + c.id);
        db[c.id] = c;
    }
    return db;
}

namespace {

template <class E>
E lookup(const std::map<std::string, E>& m, const CsvTable& t, const CsvRow& r, const std::string& col) {
    const std::string& s = t.get(r, col);
    auto it = m.find(s);
    if (it == m.end()) throw error(t, r, col + " が知らない値です: " + s);
    return it->second;
}

int int_or(const CsvTable& t, const CsvRow& r, const std::string& col, int def) {
    return t.get(r, col).empty() ? def : parse_int(t, r, col);
}

const std::map<std::string, CondKind> kConds = {
    {"good_ge", CondKind::GoodGe}, {"good_le", CondKind::GoodLe}, {"perfect_ge", CondKind::PerfectGe},
    {"conc_ge", CondKind::ConcGe}, {"gi_ge", CondKind::GiGe}, {"mot_ge", CondKind::MotGe},
    {"mot_le", CondKind::MotLe}, {"conc_le", CondKind::ConcLe}, {"gi_le", CondKind::GiLe}, {"genki_ge", CondKind::GenkiGe}, {"genki_eq", CondKind::GenkiEq},
    {"hp_pct_ge", CondKind::HpPctGe}, {"hp_pct_le", CondKind::HpPctLe}, {"trouble_ge", CondKind::TroubleGe},
    {"exile_ge", CondKind::ExileGe}, {"deckdisc_ge", CondKind::DeckDiscGe},
    {"stance_strong", CondKind::StanceStrong}, {"stance_strong2", CondKind::StanceStrong2},
    {"stance_conserve", CondKind::StanceConserve}, {"stance_full", CondKind::StanceFull},
    {"stance_any", CondKind::StanceAny}, {"not_full", CondKind::NotFull}, {"not_conserve", CondKind::NotConserve},
    {"not_strong", CondKind::NotStrong}, {"fp_ge", CondKind::FpGe}, {"fp_le", CondKind::FpLe},
    {"tfp_ge", CondKind::TfpGe}, {"change_ge", CondKind::ChangeGe}, {"conserve_cnt_ge", CondKind::ConserveCntGe},
    {"strong_cnt_ge", CondKind::StrongCntGe}, {"full_cnt_ge", CondKind::FullCntGe}, {"turn_ge", CondKind::TurnGe},
    {"final_turn", CondKind::FinalTurn}, {"remaining_le", CondKind::RemainingLe}, {"score_le", CondKind::ScoreLe},
    {"hand_named_ge", CondKind::HandNamedGe}, {"attr_is", CondKind::AttrIs},
    {"last_active", CondKind::LastActive}, {"last_mental", CondKind::LastMental},
};

const std::map<std::string, Event> kEvents = {
    {"turn_start", Event::TurnStart}, {"turn_end", Event::TurnEnd}, {"use_pre", Event::UsePre},
    {"use_post", Event::UsePost}, {"gi_gain", Event::GiGain}, {"fp_gain", Event::FpGain},
    {"conc_gain", Event::ConcGain}, {"good_gain", Event::GoodGain}, {"genki_gain", Event::GenkiGain}, {"mot_gain", Event::MotGain},
    {"exile", Event::Exile}, {"hp_cost", Event::HpCost}, {"full_release", Event::FullRelease},
    {"full_enter", Event::FullEnter}, {"rest", Event::Rest}, {"stance_strong2", Event::StanceStrong2},
    {"stance_change", Event::StanceChange}, {"strong_enter", Event::StrongEnter},
    {"conserve_enter", Event::ConserveEnter}, {"self_used", Event::SelfUsed},
    {"self_to_hand", Event::SelfToHand}, {"self_to_hold", Event::SelfToHold},
};

const std::map<std::string, Scope> kScopes = {
    {"card", Scope::Card}, {"growth", Scope::Growth}, {"reuse", Scope::Reuse}, {"move", Scope::Move},
    {"item", Scope::Item}};

const std::map<std::string, Filter> kFilters = {
    {"", Filter::Any}, {"any", Filter::Any}, {"active", Filter::Active}, {"mental", Filter::Mental},
    {"tag_genki", Filter::TagGenki}, {"tag_gi", Filter::TagGi}, {"tag_strong", Filter::TagStrong},
    {"tag_full", Filter::TagFull}, {"named", Filter::Named}};

const std::map<std::string, Timing> kTimings = {
    {"now", Timing::Now}, {"delay", Timing::Delay}, {"delay_end", Timing::DelayEnd}, {"final_end", Timing::FinalEnd}};

const std::map<std::string, ActionKind> kActions = {
    {"none", ActionKind::None}, {"use_condition", ActionKind::UseCondition},
    {"start_in_hand", ActionKind::StartInHand}, {"param", ActionKind::Param}, {"param_pct", ActionKind::ParamPct},
    {"genki", ActionKind::Genki}, {"genki_fixed", ActionKind::GenkiFixed}, {"good", ActionKind::Good},
    {"perfect", ActionKind::Perfect}, {"conc", ActionKind::Conc}, {"gi", ActionKind::Gi}, {"mot", ActionKind::Mot},
    {"fp", ActionKind::Fp}, {"heal", ActionKind::Heal}, {"heal_pct", ActionKind::HealPct},
    {"hp_lose_pct", ActionKind::HpLosePct}, {"good_dec", ActionKind::GoodDec}, {"conc_dec", ActionKind::ConcDec},
    {"perfect_dec", ActionKind::PerfectDec}, {"conc_from_good", ActionKind::ConcFromGood},
    {"gi_from_consumed", ActionKind::GiFromConsumed}, {"genki_from_consumed", ActionKind::GenkiFromConsumed},
    {"uses", ActionKind::Uses}, {"extra_turn", ActionKind::ExtraTurn}, {"cost_down", ActionKind::CostDown},
    {"cost_up", ActionKind::CostUp}, {"cost_cut", ActionKind::CostCut}, {"genki_block", ActionKind::GenkiBlock},
    {"debuff_guard", ActionKind::DebuffGuard}, {"stance_lock", ActionKind::StanceLock}, {"enth", ActionKind::Enth},
    {"mult", ActionKind::Mult}, {"gi_per_deckdisc", ActionKind::GiPerDeckDisc}, {"draw", ActionKind::Draw},
    {"enhance_hand", ActionKind::EnhanceHand}, {"reroll_hand", ActionKind::RerollHand},
    {"zero_cost_next", ActionKind::ZeroCostNext}, {"double_next", ActionKind::DoubleNext},
    {"buff", ActionKind::Buff}, {"stance", ActionKind::Stance}, {"generate", ActionKind::Generate},
    {"exile_sleepy", ActionKind::ExileSleepy}, {"generate_random_plus", ActionKind::GenerateRandomPlus},
    {"move_top", ActionKind::MoveTop}, {"move_named_top", ActionKind::MoveNamedTop},
    {"move_named_hand", ActionKind::MoveNamedHand}, {"hold_choose", ActionKind::HoldChoose},
    {"self_hold", ActionKind::SelfHold}, {"hold_to_hand", ActionKind::HoldToHand},
    {"hold_use_free", ActionKind::HoldUseFree}, {"use_random_r_free", ActionKind::UseRandomRFree},
    {"mod", ActionKind::Mod}, {"reuse_self", ActionKind::ReuseSelf}, {"hp_lose", ActionKind::HpLose},
    {"move_idol_hand", ActionKind::MoveIdolHand}, {"choose_to_hand", ActionKind::ChooseToHand},
    {"copy_hand_bottom", ActionKind::CopyHandBottom}, {"upgrade_hand", ActionKind::UpgradeHand},
    {"play_from_hand", ActionKind::PlayFromHand}, {"play_chosen", ActionKind::PlayChosen},
};

// "good_ge:1;stance_full" → 条件のリスト。hand_named_ge は "hand_named_ge:1" で、カード名は name 列から
std::vector<Cond> parse_conds(const CsvTable& t, const CsvRow& r, const std::string& col, const std::string& name) {
    std::vector<Cond> out;
    std::string s = t.get(r, col);
    size_t start = 0;
    while (start <= s.size()) {
        size_t end = s.find(';', start);
        if (end == std::string::npos) end = s.size();
        std::string item = s.substr(start, end - start);
        start = end + 1;
        if (item.empty()) continue;
        size_t colon = item.find(':');
        std::string key = item.substr(0, colon);
        auto it = kConds.find(key);
        if (it == kConds.end()) throw error(t, r, col + " に知らない条件があります: " + key);
        Cond c;
        c.kind = it->second;
        if (colon != std::string::npos) {
            try {
                c.value = std::stoi(item.substr(colon + 1));
            } catch (...) {
                throw error(t, r, col + " の数字が読めません: " + item);
            }
        }
        c.name = name;
        out.push_back(c);
    }
    return out;
}

std::vector<int> parse_args(const CsvTable& t, const CsvRow& r) {
    std::vector<int> out;
    std::string s = t.get(r, "args");
    size_t pos = 0;
    while (pos < s.size()) {
        while (pos < s.size() && s[pos] == ' ') ++pos;
        if (pos >= s.size()) break;
        size_t used = 0;
        try {
            out.push_back(std::stoi(s.substr(pos), &used));
        } catch (...) {
            throw error(t, r, "args が整数として読めません: " + s);
        }
        pos += used;
    }
    return out;
}

void set_tags(CardVersion& v) {
    for (const Effect& e : v.effects) {
        if (e.has_trigger) continue;  // トリガーの中身は「そのカードの効果」に数えない
        switch (e.action.kind) {
            case ActionKind::Genki: v.tag_genki = true; break;
            case ActionKind::Gi: v.tag_gi = true; break;
            case ActionKind::Fp: v.tag_full = true; break;
            case ActionKind::Stance:
                if (e.action.arg(0) == 1 || e.action.arg(0) == 11) v.tag_strong = true;
                break;
            default: break;
        }
    }
}

}  // namespace

// "genki_param:2;start_in_hand" → "genki_param:2;start_in_hand:1"(名前順。compile_effects.py と同じ形)
std::string normalize_variant(const std::string& spec) {
    std::vector<std::string> items;
    size_t start = 0;
    while (start <= spec.size()) {
        size_t end = spec.find(';', start);
        if (end == std::string::npos) end = spec.size();
        std::string item = spec.substr(start, end - start);
        start = end + 1;
        while (!item.empty() && item.front() == ' ') item.erase(item.begin());
        while (!item.empty() && item.back() == ' ') item.pop_back();
        if (item.empty()) continue;
        if (item.find(':') == std::string::npos) item += ":1";
        items.push_back(item);
    }
    std::sort(items.begin(), items.end());
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) out += (i ? ";" : "") + items[i];
    return out;
}

namespace {

// data/variants.csv(カスタマイズした版のコストと文章)を読む
void load_variants(const std::string& path, CardDb& db) {
    std::ifstream probe(path);
    if (!probe) return;  // カスタマイズがなければファイルもない
    probe.close();
    CsvTable t = read_csv(path);
    for (const CsvRow& r : t.rows) {
        const std::string& id = t.get(r, "id");
        if (!db.count(id)) throw error(t, r, "id が cards.csv にありません: " + id);
        CardVersion v;
        v.exists = true;
        v.text = t.get(r, "effect");
        v.cost_type = parse_cost_type(t, r, "cost_type");
        v.cost = parse_int(t, r, "cost");
        if (t.has("once_per_lesson")) {
            const std::string& o = t.get(r, "once_per_lesson");
            if (o == "yes") v.once_override = 1;
            if (o == "no") v.once_override = 0;
        }
        db.at(id).variants[t.get(r, "plus") + "|" + t.get(r, "variant")] = v;
    }
}

std::string dir_of(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

// effects.csv / item_effects.csv の1行を読んで、版に足す
void add_effect_row(const CsvTable& t, const CsvRow& r, CardVersion& v) {
    const std::string& name = t.get(r, "t_name");
    Effect e;
    e.group = parse_int(t, r, "group");
    e.conds = parse_conds(t, r, "cond", name);
    e.timing = lookup(kTimings, t, r, "timing");
    e.timing_n = int_or(t, r, "timing_n", 0);
    e.action.kind = lookup(kActions, t, r, "action");
    e.action.args = parse_args(t, r);
    e.action.text = t.get(r, "text");

    if (!t.get(r, "trigger").empty()) {
        e.has_trigger = true;
        TriggerSpec& sp = e.trigger;
        sp.event = lookup(kEvents, t, r, "trigger");
        sp.scope = lookup(kScopes, t, r, "scope");
        sp.filter = lookup(kFilters, t, r, "filter");
        sp.count = int_or(t, r, "t_count", -1);
        sp.turns = int_or(t, r, "t_turns", -1);
        sp.every = std::max(1, int_or(t, r, "t_every", 1));
        sp.threshold = int_or(t, r, "t_threshold", 0);
        sp.per_turn = int_or(t, r, "t_per_turn", -1);
        sp.conds = parse_conds(t, r, "t_cond", name);
        sp.name = name;
    }

    if (e.action.kind == ActionKind::UseCondition) {
        for (const Cond& c : e.conds) v.use_conditions.push_back(c);
        return;
    }
    if (e.action.kind == ActionKind::StartInHand) {
        v.start_in_hand = true;
        return;
    }
    v.effects.push_back(e);
}

}  // namespace

// data/priority.csv(同じタイミングの効果の優先度)を読む。なければ何もしない
void load_priorities(const std::string& path, CardDb& db) {
    std::ifstream probe(path);
    if (!probe) return;
    probe.close();
    CsvTable t = read_csv(path);
    for (const CsvRow& r : t.rows) {
        const std::string& id = t.get(r, "id");
        if (!db.count(id)) throw error(t, r, "id が cards.csv にありません: " + id);
        db.at(id).priority = parse_int(t, r, "priority");
    }
}

void load_effects(const std::string& path, CardDb& db) {
    load_variants(dir_of(path) + "/variants.csv", db);
    load_priorities(dir_of(path) + "/priority.csv", db);
    CsvTable t = read_csv(path);

    struct Item {
        int order;
        const CsvRow* row;
    };
    // (id, plus, variant) ごとに行を集めて、order 順に並べてから入れる
    std::map<std::tuple<std::string, bool, std::string>, std::vector<Item>> groups;
    for (const CsvRow& r : t.rows) {
        const std::string& id = t.get(r, "id");
        if (!db.count(id)) throw error(t, r, "id が cards.csv にありません: " + id);
        bool plus = parse_yes_no(t, r, "plus");
        groups[{id, plus, t.get_or(r, "variant")}].push_back({parse_int(t, r, "order"), &r});
    }

    for (auto& [key, items] : groups) {
        std::stable_sort(items.begin(), items.end(),
                         [](const Item& a, const Item& b) { return a.order < b.order; });
        const auto& [id, is_plus, variant] = key;
        CardDef& card = db.at(id);
        CardVersion* vp = is_plus ? &card.plus : &card.base;
        if (!variant.empty()) {
            auto it = card.variants.find(std::string(is_plus ? "yes" : "no") + "|" + variant);
            if (it == card.variants.end()) {
                throw error(t, *items.front().row, card.name + " のカスタマイズ " + variant + " が variants.csv にありません");
            }
            vp = &it->second;
        }
        CardVersion& v = *vp;
        if (!v.exists) {
            throw error(t, *items.front().row, card.name + (is_plus ? "+" : "") +
                                                   " は cards.csv にコストがありません");
        }
        v.has_effects = true;

        for (const Item& item : items) add_effect_row(t, *item.row, v);
        set_tags(v);
    }
}

std::vector<const CardDef*> card_pool(const CardDb& db) {
    std::vector<const CardDef*> out;
    for (const auto& [id, def] : db) out.push_back(&def);
    return out;
}

std::vector<DeckCard> load_deck(const std::string& path, const CardDb& db) {
    CsvTable t = read_csv(path);
    std::vector<DeckCard> deck;
    std::map<std::string, int> counts;
    for (const CsvRow& r : t.rows) {
        const std::string& id = t.get(r, "id");
        auto it = db.find(id);
        if (it == db.end()) throw error(t, r, "id が cards.csv にありません: " + id);
        const CardDef& def = it->second;
        bool plus = parse_yes_no(t, r, "plus");
        std::string variant = normalize_variant(t.get_or(r, "custom"));
        std::string name = def.name + (plus ? "+" : "");
        if (!variant.empty() && !def.variants.count(std::string(plus ? "yes" : "no") + "|" + variant)) {
            throw error(t, r, name + " のカスタマイズ " + variant +
                                  " がありません(python tools/compile_effects.py を実行してください)");
        }
        const CardVersion& v = def.version(plus, variant);
        if (!v.exists) throw error(t, r, name + " は存在しない版です");
        if (!v.has_effects) throw error(t, r, name + " の効果が effects.csv にありません");
        HifAbility hif = HifAbility::None;
        std::string hif_s = t.get_or(r, "hif");
        if (hif_s == "sleepy") hif = HifAbility::SleepyExile;
        else if (hif_s == "uses_draw") hif = HifAbility::UsesDraw;
        else if (hif_s == "uses") hif = HifAbility::Uses;
        else if (!hif_s.empty()) throw error(t, r, "hif は sleepy / uses_draw / uses のどれかにしてください: " + hif_s);

        int count = parse_int(t, r, "count");
        if (count < 1) throw error(t, r, "count は1以上にしてください");
        counts[id] += count;
        if (def.no_duplicate && counts[id] > 1) throw error(t, r, def.name + " は重複不可です");

        for (int i = 0; i < count; ++i) {
            DeckCard c;
            c.uid = static_cast<int>(deck.size());
            c.card_id = id;
            c.def = &def;
            c.plus = plus;
            c.variant = variant;
            c.hif = hif;
            deck.push_back(c);
        }
    }
    if (deck.empty()) throw std::runtime_error(path + ": デッキが空です");
    return deck;
}

namespace {

std::vector<std::string> split_list(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        if (ch == '/' || ch == ',' || ch == ' ') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += ch;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

}  // namespace

// key → value の表から試験の設定を作る(load_exam と load_run で共通)
Exam exam_from_kv(std::map<std::string, std::string> kv, const std::string& path) {
    auto to_int = [&](const std::string& key, const std::string& v) {
        size_t pos = 0;
        int x = 0;
        try {
            x = std::stoi(v, &pos);
        } catch (...) {
            pos = 0;
        }
        if (v.empty() || pos != v.size()) throw std::runtime_error(path + ": " + key + " が整数として読めません: " + v);
        return x;
    };
    auto need = [&](const std::string& key) {
        if (!kv.count(key)) throw std::runtime_error(path + ": " + key + " がありません");
        return to_int(key, kv[key]);
    };
    auto opt = [&](const std::string& key, int def) { return kv.count(key) ? to_int(key, kv[key]) : def; };
    auto ints = [&](const std::string& key) {
        std::vector<int> out;
        if (kv.count(key)) {
            for (const std::string& x : split_list(kv[key])) out.push_back(to_int(key, x));
        }
        return out;
    };

    Exam e;
    if (kv.count("name")) e.name = kv["name"];
    e.max_turn = need("max_turn");
    e.max_hp = need("max_hp");
    e.start_hp = need("start_hp");
    e.score_bonus_percent = opt("score_bonus_percent", 100);
    if (e.start_hp > e.max_hp) throw std::runtime_error(path + ": start_hp が max_hp より大きいです");

    if (kv.count("trend_attr")) {
        e.trend_attr = split_list(kv["trend_attr"]);
        e.trend_turns = ints("trend_turns");
        if (e.trend_attr.size() != 3 || e.trend_turns.size() != 3) {
            throw std::runtime_error(path + ": trend_attr と trend_turns は3つずつ書いてください(例 Vo/Da/Vi、4/3/2)");
        }
        // スコアボーナスは属性名で書く(bonus_Vo など)
        // bonus_mode: fixed(bonus_Vo など決めた値) / none(ボーナスなし) / random(bonus_range_Vo=1000-2500 の幅から乱数)
        e.bonus_mode = kv.count("bonus_mode") && !kv["bonus_mode"].empty() ? kv["bonus_mode"] : "fixed";
        for (const std::string& attr : e.trend_attr) {
            if (e.bonus_mode == "none") {
                e.trend_bonus.push_back(e.score_bonus_percent);
            } else if (e.bonus_mode == "random") {
                std::string key = "bonus_range_" + attr;
                if (!kv.count(key)) throw std::runtime_error(path + ": bonus_mode=random なので " + key + " (例 1000-2500) が必要です");
                std::string v = kv[key];
                size_t dash = v.find('-');
                if (dash == std::string::npos) throw std::runtime_error(path + ": " + key + " は 下限-上限 で書いてください: " + v);
                int lo = to_int(key, v.substr(0, dash)), hi = to_int(key, v.substr(dash + 1));
                if (lo > hi) std::swap(lo, hi);
                e.bonus_ranges.push_back({lo, hi});
                e.trend_bonus.push_back((lo + hi) / 2);
            } else if (e.bonus_mode == "fixed") {
                e.trend_bonus.push_back(need("bonus_" + attr));
            } else {
                throw std::runtime_error(path + ": bonus_mode は fixed / none / random のどれかです: " + e.bonus_mode);
            }
        }
        int sum = e.trend_turns[0] + e.trend_turns[1] + e.trend_turns[2];
        if (sum != e.max_turn) throw std::runtime_error(path + ": trend_turns の合計が max_turn と違います");
        e.turn_order = ints("turn_order");
        if (!e.turn_order.empty() && static_cast<int>(e.turn_order.size()) != e.max_turn) {
            throw std::runtime_error(path + ": turn_order の数が max_turn と違います");
        }
        e.first_turns = ints("first_turns");
        e.last_turns = ints("last_turns");
        std::vector<int> need_cnt(3, 0);
        for (int x : e.first_turns) {
            if (x < 1 || x > 3) throw std::runtime_error(path + ": first_turns は 1〜3 で書いてください");
            ++need_cnt[x - 1];
        }
        for (int x : e.last_turns) {
            if (x < 1 || x > 3) throw std::runtime_error(path + ": last_turns は 1〜3 で書いてください");
            ++need_cnt[x - 1];
        }
        for (int i = 0; i < 3; ++i) {
            if (need_cnt[i] > e.trend_turns[i]) {
                throw std::runtime_error(path + ": first_turns と last_turns の流行" + std::to_string(i + 1) +
                                         "が trend_turns より多いです");
            }
        }
    }
    e.start_genki = opt("start_genki", 0);
    e.start_motivation = opt("start_motivation", 0);
    e.start_good_impression = opt("start_good_impression", 0);
    e.start_good_condition = opt("start_good_condition", 0);
    e.start_concentration = opt("start_concentration", 0);
    e.start_param_mod = opt("start_param_mod", 0);
    e.start_sleepy = opt("start_sleepy", 0);
    e.fill_deck_to = opt("fill_deck_to", 0);
    if (kv.count("fill_cards")) e.fill_card_ids = split_list(kv["fill_cards"]);
    e.rating_percent = opt("rating_percent", 100);
    if (kv.count("shuffle_table") && !kv["shuffle_table"].empty()) {
        // 山札の並べ替え方の表(cycle,n,perm)
        CsvTable st = read_csv(kv["shuffle_table"]);
        auto table = std::make_shared<ShuffleTable>();
        for (const CsvRow& r : st.rows) {
            std::vector<int> perm;
            for (const std::string& x : split_list(st.get(r, "perm"))) {
                perm.push_back(x == "?" ? -1 : to_int("perm", x));
            }
            (*table)[{parse_int(st, r, "cycle"), parse_int(st, r, "n")}] = perm;
        }
        e.shuffle_table = table;
    }
    return e;
}

Exam load_exam(const std::string& path) {
    CsvTable t = read_csv(path);
    std::map<std::string, std::string> kv;
    for (const CsvRow& r : t.rows) kv[t.get(r, "key")] = t.get(r, "value");
    return exam_from_kv(kv, path);
}

namespace {

// id 列で1行を探して、列名 → 値 の表にする
std::map<std::string, std::string> find_row(const std::string& path, const std::string& id) {
    CsvTable t = read_csv(path);
    for (const CsvRow& r : t.rows) {
        if (t.get(r, "id") != id) continue;
        std::map<std::string, std::string> out;
        for (const std::string& h : t.header) out[h] = t.get(r, h);
        return out;
    }
    throw std::runtime_error(path + ": id「" + id + "」がありません");
}

}  // namespace

std::map<std::string, std::string> parse_set_args(int argc, char** argv) {
    std::map<std::string, std::string> out;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) != "--set") continue;
        std::string kv = argv[++i];
        size_t eq = kv.find('=');
        if (eq == std::string::npos) throw std::runtime_error("--set は key=value で書いてください: " + kv);
        out[kv.substr(0, eq)] = kv.substr(eq + 1);
    }
    return out;
}

RunConfig load_run(const std::string& path, const std::map<std::string, std::string>& overrides) {
    CsvTable t = read_csv(path);
    std::map<std::string, std::string> run;
    for (const CsvRow& r : t.rows) run[t.get(r, "key")] = t.get(r, "value");
    for (const auto& [k, v] : overrides) run[k] = v;
    auto need = [&](const std::string& key) {
        if (!run.count(key) || run[key].empty()) throw std::runtime_error(path + ": " + key + " がありません");
        return run[key];
    };

    RunConfig rc;
    std::map<std::string, std::string> content = find_row("data/contents.csv", need("content"));
    // Pアイドル: キャラクター・体力・固有カード/アイテムの+ を決める
    std::map<std::string, std::string> pidol;
    if (run.count("p_idol") && !run["p_idol"].empty()) {
        pidol = find_row("data/p_idols.csv", run["p_idol"]);
        if (!run.count("idol") || run["idol"].empty()) run["idol"] = pidol["character"];
    }
    std::map<std::string, std::string> idol = find_row("data/idols.csv", need("idol"));
    rc.content_name = content["name"];
    rc.idol_name = idol["name"];
    rc.deck_path = need("deck");
    rc.items_path = run.count("items") ? run["items"] : "";

    // 1. コンテンツの決まり → 2. アイドルの決まり → 3. 挑戦の設定 の順に上書きする
    std::map<std::string, std::string> kv;
    auto set_if = [&](const std::string& key, const std::string& v) {
        if (!v.empty()) kv[key] = v;
    };
    kv["name"] = rc.content_name + " / " + rc.idol_name;
    if (run.count("stage") && !run["stage"].empty()) kv["name"] += " / " + run["stage"];
    set_if("max_turn", content["max_turn"]);
    set_if("first_turns", content["first_turns"]);
    set_if("last_turns", content["last_turns"]);
    set_if("rating_percent", content["rating_percent"]);
    set_if("fill_deck_to", content["fill_deck_to"]);
    set_if("trend_attr", idol["trend"]);
    set_if("trend_turns", idol["criteria"] == "prominent" ? content["turns_prominent"] : content["turns_balance"]);
    set_if("max_hp", idol["max_hp"]);
    if (!pidol.empty()) {
        std::map<std::string, std::string> rules;
        {
            CsvTable rt = read_csv("data/p_idol_rules.csv");
            for (const CsvRow& r : rt.rows) rules[rt.get(r, "key")] = rt.get(r, "value");
        }
        auto num = [&](const std::string& key) {
            const std::string& v = pidol[key];
            return v.empty() ? 0 : std::stoi(v);
        };
        // 育成状況(特訓・才能開花・親愛度・True End)は挑戦の設定(run)に書く。p_idols.csv はデータベースだけ
        auto run_num = [&](const std::string& key) {
            if (run.count(key) && !run[key].empty()) return std::stoi(run[key]);
            return num(key);
        };
        auto run_yes = [&](const std::string& key) { return (run.count(key) ? run[key] : pidol[key]) == "yes"; };
        int training = run_num("training"), bloom = run_num("bloom"), affection = run_num("affection");
        // 体力 = 初期値 + True End・親愛度・特訓・才能開花のボーナス
        int hp = num("hp_base");
        if (run_yes("te_hajime")) hp += num("hp_te_hajime");
        if (run_yes("te_nia")) hp += num("hp_te_nia");
        if (affection >= 22) hp += num("hp_affection22");
        if (affection >= 25) hp += num("hp_affection25");
        if (training >= 1) hp += num("hp_training1");
        if (training >= 5) hp += num("hp_training5");
        if (bloom >= 4) hp += num("hp_bloom4");
        if (hp > 0) kv["max_hp"] = std::to_string(hp);
        rc.p_idol_name = pidol["name"];
        rc.unique_card_id = pidol["unique_card"];
        rc.unique_pitem_id = pidol["unique_pitem"];
        rc.unique_card_plus = training >= std::stoi(rules["unique_card_plus_training"]);
        rc.unique_pitem_plus = bloom >= std::stoi(rules["unique_pitem_plus_bloom"]);
    }
    // アイドルへの道のステージ: ターン数と応援・トラブル
    if (run.count("stage") && !run["stage"].empty()) {
        CsvTable st = read_csv("data/road_stages.csv");
        bool found = false;
        for (const CsvRow& r : st.rows) {
            if (st.get(r, "stage") != run["stage"]) continue;
            found = true;
            set_if("max_turn", st.get(r, "turns"));
            rc.stage_events.push_back({parse_int(st, r, "turn"), st.get(r, "id")});
        }
        // ターンの並び(流行の順位)と配られるPアイテム
        bool has_info = false;
        {
            std::ifstream probe("data/road_stage_info.csv");
            has_info = probe.good();
        }
        if (has_info) {
            CsvTable info = read_csv("data/road_stage_info.csv");
            for (const CsvRow& r : info.rows) {
                if (info.get(r, "stage") != run["stage"]) continue;
                found = true;
                set_if("max_turn", info.get(r, "turns"));
                // ターン配分(流行1〜3のターン数)はアイドルの審査基準で選ぶ。並びは乱数(最後の数ターンだけ固定)
                std::string turns = idol["criteria"] == "prominent" ? info.get(r, "turns_prominent") : info.get(r, "turns_balance");
                if (!turns.empty()) {
                    kv["trend_turns"] = turns;
                    kv.erase("first_turns");
                    kv.erase("turn_order");
                    set_if("last_turns", info.get(r, "last_turns"));
                }
                std::string its = info.get(r, "stage_items"), cur;
                for (char ch : its + ";") {
                    if (ch == ';') {
                        if (!cur.empty()) rc.stage_item_ids.push_back(cur);
                        cur.clear();
                    } else {
                        cur += ch;
                    }
                }
            }
        }
        if (!found) throw std::runtime_error(path + ": ステージ「" + run["stage"] + "」が data/road_stages.csv にありません");
    }
    for (const auto& [k, v] : run) {
        if (k == "content" || k == "idol" || k == "deck" || k == "items" || k == "p_idol" || k == "stage") continue;
        if (k == "trend") kv["trend_attr"] = v;
        else set_if(k, v);
    }
    if (!kv.count("start_hp") && kv.count("max_hp")) kv["start_hp"] = kv["max_hp"];
    // ターン数が決まらない(アイドルへの道など)ときは、流行の設定を使わない
    if (!kv.count("trend_turns")) kv.erase("trend_attr");
    // bonus_1〜3(流行の番号) を bonus_Da など(属性名) に直す
    if (kv.count("trend_attr")) {
        std::vector<std::string> attrs;
        std::string cur;
        for (char ch : kv["trend_attr"] + "/") {
            if (ch == '/') {
                if (!cur.empty()) attrs.push_back(cur);
                cur.clear();
            } else {
                cur += ch;
            }
        }
        for (size_t i = 0; i < attrs.size(); ++i) {
            std::string key = "bonus_" + std::to_string(i + 1);
            if (kv.count(key)) kv["bonus_" + attrs[i]] = kv[key];
            std::string rkey = "bonus_range_" + std::to_string(i + 1);
            if (kv.count(rkey)) kv["bonus_range_" + attrs[i]] = kv[rkey];
        }
    }
    rc.exam = exam_from_kv(kv, path);
    return rc;
}

ItemDb load_items(const std::string& drinks_path, const std::string& pitems_path, const std::string& effects_path) {
    ItemDb db;
    {
        CsvTable t = read_csv(drinks_path);
        for (const CsvRow& r : t.rows) {
            ItemDef d;
            d.id = t.get(r, "id");
            d.name = t.get(r, "name");
            d.kind = "drink";
            d.plan = t.get(r, "plan");
            d.base.exists = true;
            d.base.text = t.get(r, "original");
            db[d.id] = d;
        }
    }
    {
        CsvTable t = read_csv(pitems_path);
        for (const CsvRow& r : t.rows) {
            const std::string& id = t.get(r, "id");
            ItemDef& d = db[id];
            d.id = id;
            d.name = t.get(r, "name");
            d.kind = "pitem";
            d.plan = t.get(r, "plan");
            CardVersion& v = parse_yes_no(t, r, "plus") ? d.plus : d.base;
            v.exists = true;
            v.text = t.get(r, "original");
        }
    }
    {
        // アイドルへの道の応援・トラブル(なければ飛ばす)
        std::ifstream probe("data/road_stages.csv");
        if (probe) {
            probe.close();
            CsvTable t = read_csv("data/road_stages.csv");
            for (const CsvRow& r : t.rows) {
                ItemDef d;
                d.id = t.get(r, "id");
                d.name = t.get(r, "stage") + " " + t.get(r, "turn") + "ターン目";
                d.kind = "stage";
                d.base.exists = true;
                d.base.text = t.get(r, "original");
                db[d.id] = d;
            }
        }
    }
    CsvTable t = read_csv(effects_path);
    std::map<std::pair<std::string, bool>, std::vector<std::pair<int, const CsvRow*>>> groups;
    for (const CsvRow& r : t.rows) {
        const std::string& id = t.get(r, "id");
        if (!db.count(id)) throw error(t, r, "id がドリンクにも Pアイテムにもありません: " + id);
        groups[{id, parse_yes_no(t, r, "plus")}].push_back({parse_int(t, r, "order"), &r});
    }
    for (auto& [key, rows] : groups) {
        std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        ItemDef& d = db.at(key.first);
        CardVersion& v = key.second ? d.plus : d.base;
        v.has_effects = true;
        for (const auto& [order, row] : rows) add_effect_row(t, *row, v);
    }
    return db;
}

Loadout load_loadout(const std::string& path, const ItemDb& items) {
    CsvTable t = read_csv(path);
    Loadout out;
    for (const CsvRow& r : t.rows) {
        const std::string& id = t.get(r, "id");
        auto it = items.find(id);
        if (it == items.end()) throw error(t, r, "id がドリンクにも Pアイテムにもありません: " + id);
        const ItemDef& d = it->second;
        bool plus = t.get_or(r, "plus") == "yes";
        if (!d.version(plus).has_effects) throw error(t, r, d.name + " の効果はまだ読み取れていません");
        int count = t.get_or(r, "count").empty() ? 1 : parse_int(t, r, "count");
        for (int i = 0; i < count; ++i) {
            if (d.kind == "drink") out.drinks.push_back(&d);
            else out.pitems.push_back({&d, plus});
        }
    }
    return out;
}

void apply_run(RunConfig& rc, std::vector<DeckCard>& deck, Loadout& loadout, const ItemDb& items) {
    // 固有スキルカード: 特訓の段階で+かどうかを決める(カスタマイズはそのまま)
    if (!rc.unique_card_id.empty()) {
        for (DeckCard& c : deck) {
            // 固有カードが2枚あるときは ; でつないでいる
            if ((";" + rc.unique_card_id + ";").find(";" + c.card_id + ";") == std::string::npos) continue;
            if (rc.unique_card_plus && !(c.def->plus.exists && c.def->plus.has_effects)) continue;
            c.plus = rc.unique_card_plus;
        }
    }
    // 固有Pアイテム: 才能開花の段階で+かどうかを決める
    if (!rc.unique_pitem_id.empty()) {
        for (auto& [item, plus] : loadout.pitems) {
            if (item->id == rc.unique_pitem_id) plus = rc.unique_pitem_plus && item->plus.has_effects;
        }
    }
    // アイドルへの道のステージで配られるPアイテム(まだ持っていなければ足す)
    for (const std::string& id : rc.stage_item_ids) {
        auto it = items.find(id);
        if (it == items.end() || !it->second.base.has_effects) continue;
        bool have = false;
        for (auto& [item, plus] : loadout.pitems) have = have || item->id == id;
        if (!have) loadout.pitems.push_back({&it->second, false});
    }
    // アイドルへの道の応援・トラブル(読み取れなかったものは飛ばす)
    rc.exam.stage_events.clear();
    for (const auto& [turn, id] : rc.stage_events) {
        auto it = items.find(id);
        if (it == items.end() || !it->second.base.has_effects) continue;
        rc.exam.stage_events.push_back({turn, &it->second});
    }
}
