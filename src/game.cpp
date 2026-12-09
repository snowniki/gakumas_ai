#include "game.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

void play_card(State& s, int uid, Rng& rng, bool pay);

namespace {

// 生成・ランダム生成で使うカードの一覧
std::vector<const CardDef*> g_pool;

constexpr int kMaxDepth = 12;  // トリガーの連鎖が止まらなくならないための上限

void note(State& s, const std::string& text) {
    if (s.logging) s.log.push_back(text);
}

// 「レッスン中1回」か(カスタマイズで制限を消したカードは false)
bool card_once(const DeckCard& c) {
    int o = c.version().once_override;
    return o < 0 ? c.def->once_per_lesson : o == 1;
}

const char* event_name(Event e) {
    switch (e) {
        case Event::TurnStart: return "ターン開始時";
        case Event::TurnEnd: return "ターン終了時";
        case Event::UsePre: return "スキルカード使用時";
        case Event::UsePost: return "スキルカード使用後";
        case Event::GiGain: return "好印象が増加後";
        case Event::FpGain: return "全力値が増加後";
        case Event::ConcGain: return "集中が増加後";
        case Event::GenkiGain: return "元気が増加後";
        case Event::GoodGain: return "好調が増加後";
        case Event::MotGain: return "やる気が増加後";
        case Event::Exile: return "除外に移動した時";
        case Event::HpCost: return "コストで体力が減少した時";
        case Event::FullRelease: return "全力を解除後";
        case Event::FullEnter: return "全力になった時";
        case Event::Rest: return "休んだ時";
        case Event::StanceStrong2: return "強気2段階目になった時";
        case Event::StanceChange: return "指針を変更した時";
        case Event::StrongEnter: return "強気になった時";
        case Event::ConserveEnter: return "温存になった時";
        case Event::SelfUsed: return "使用した時";
        case Event::SelfToHand: return "手札に移動した時";
        case Event::SelfToHold: return "保留に移動した時";
        default: return "";
    }
}

long long ceil_div(long long a, long long b) {
    if (a <= 0) return 0;
    return (a + b - 1) / b;
}

int buff_sum(const State& s, int kind) {
    int sum = 0;
    for (const Buff& b : s.buffs) {
        if (b.kind == kind) sum += b.value;
    }
    return sum;
}

int remaining_turns(const State& s) { return last_turn(s) - s.turn + 1; }

bool is_strong(Stance st) { return st == Stance::Strong1 || st == Stance::Strong2; }
bool is_conserve(Stance st) { return st == Stance::Conserve1 || st == Stance::Conserve2; }

int stance_mult_permille(const State& s) {
    switch (s.stance) {
        case Stance::Full: return static_cast<int>(3000LL * (100 + buff_sum(s, kFullStrength)) / 100);
        case Stance::Strong2: return 2500;
        case Stance::Strong1: return 2000;
        case Stance::Conserve1: return 500;
        case Stance::Conserve2: return 250;
        case Stance::Relax: return 0;
        default: return 1000;
    }
}

int trouble_count(const State& s) {
    int n = 0;
    for (const auto* zone : {&s.deck, &s.hand, &s.discard, &s.hold}) {
        for (int uid : *zone) {
            if (s.cards[uid].def->type == CardType::Trouble) ++n;
        }
    }
    return n;
}

int hp_percent(const State& s) {
    if (s.exam.max_hp <= 0) return 0;
    return static_cast<int>(100LL * s.hp / s.exam.max_hp);
}

bool cond_ok(const State& s, const Cond& c) {
    switch (c.kind) {
        case CondKind::GoodGe: return s.good_condition >= c.value;
        case CondKind::GoodLe: return s.good_condition <= c.value;
        case CondKind::PerfectGe: return s.perfect_condition >= c.value;
        case CondKind::ConcGe: return s.concentration >= c.value;
        case CondKind::GiGe: return s.good_impression >= c.value;
        case CondKind::MotGe: return s.motivation >= c.value;
        case CondKind::MotLe: return s.motivation <= c.value;
        case CondKind::ConcLe: return s.concentration <= c.value;
        case CondKind::GiLe: return s.good_impression <= c.value;
        case CondKind::GenkiGe: return s.genki >= c.value;
        case CondKind::GenkiEq: return s.genki == c.value;
        case CondKind::HpPctGe: return hp_percent(s) >= c.value;
        case CondKind::HpPctLe: return hp_percent(s) <= c.value;
        case CondKind::TroubleGe: return trouble_count(s) >= c.value;
        case CondKind::ExileGe: return static_cast<int>(s.exile.size()) >= c.value;
        case CondKind::DeckDiscGe: return static_cast<int>(s.deck.size() + s.discard.size()) >= c.value;
        case CondKind::StanceStrong: return is_strong(s.stance);
        case CondKind::StanceStrong2: return s.stance == Stance::Strong2;
        case CondKind::StanceConserve: return is_conserve(s.stance);
        case CondKind::StanceFull: return s.stance == Stance::Full;
        case CondKind::StanceAny: return s.stance != Stance::None;
        case CondKind::NotFull: return s.stance != Stance::Full;
        case CondKind::NotConserve: return !is_conserve(s.stance);
        case CondKind::NotStrong: return !is_strong(s.stance);
        case CondKind::FpGe: return s.full_power >= c.value;
        case CondKind::FpLe: return s.full_power <= c.value;
        case CondKind::TfpGe: return s.total_full_power >= c.value;
        case CondKind::ChangeGe: return s.stance_changes >= c.value;
        case CondKind::ConserveCntGe: return s.conserve_count >= c.value;
        case CondKind::StrongCntGe: return s.strong_count >= c.value;
        case CondKind::FullCntGe: return s.full_count >= c.value;
        case CondKind::TurnGe: return s.turn >= c.value;
        case CondKind::FinalTurn: return s.turn == last_turn(s);
        case CondKind::RemainingLe: return remaining_turns(s) <= c.value;
        case CondKind::ScoreLe: return s.score <= c.value;
        case CondKind::LastActive: return s.last_used_type == 0;
        case CondKind::LastMental: return s.last_used_type == 1;
        case CondKind::AttrIs: {
            static const char* names[] = {"", "Vo", "Da", "Vi"};
            return c.value >= 1 && c.value <= 3 && turn_attr_name(s, s.turn) == names[c.value];
        }
        case CondKind::HandNamedGe: {
            int n = 0;
            for (int uid : s.hand) {
                if (s.cards[uid].def->name == c.name) ++n;
            }
            return n >= c.value;
        }
    }
    return false;
}

bool conds_ok(const State& s, const std::vector<Cond>& conds) {
    for (const Cond& c : conds) {
        if (!cond_ok(s, c)) return false;
    }
    return true;
}

void remove_from(std::vector<int>& zone, int uid) {
    auto it = std::find(zone.begin(), zone.end(), uid);
    if (it == zone.end()) throw std::logic_error("カードが見つかりません: uid " + std::to_string(uid));
    zone.erase(it);
}

// 好調・絶好調のように「ターン数が値」の効果を1ターン分減らす
void tick(int& turns, bool& fresh) {
    if (turns <= 0) return;
    if (fresh) {
        fresh = false;  // 付いたターンは減らさない(要確認)
    } else {
        --turns;
    }
}

const CardDef* find_def_by_name(const std::string& name) {
    for (const CardDef* d : g_pool) {
        if (d->name == name) return d;
    }
    return nullptr;
}

int new_card(State& s, const CardDef* def, bool plus) {
    DeckCard c;
    c.uid = static_cast<int>(s.cards.size());
    c.card_id = def->id;
    c.def = def;
    c.plus = plus && def->plus.exists && def->plus.has_effects;
    s.cards.push_back(c);
    return c.uid;
}

// 実行中の文脈
struct Ctx {
    int source = -1;          // 効果を出したカード
    bool apply_mods = false;  // カードの補正(パラメータ値増加など)を使うか
    int depth = 0;
    std::string label;        // ログに出す名前
    bool item = false;        // Pアイテムの効果か
};

void fire(State& s, Event ev, Rng& rng, int uid, int amount, int depth);
void do_action(State& s, const Action& a, const Ctx& ctx, Rng& rng);
void run_effect(State& s, const Effect& e, const Ctx& ctx, Rng& rng);
void apply_card_effects(State& s, int uid, Rng& rng, int depth, bool skip_reuse);
bool can_pay(const State& s, int uid);
void pay_cost(State& s, int uid, Rng& rng);

void add_score(State& s, int param) {
    int gain = static_cast<int>(ceil_div(1LL * param * current_bonus_percent(s), 100));
    s.score += gain;
    note(s, "    パラメータ+" + std::to_string(param) + " → スコア+" + std::to_string(gain));
}

const CardDef* find_def_by_id(const std::string& id) {
    for (const CardDef* d : g_pool) {
        if (d->id == id) return d;
    }
    return nullptr;
}

// 各ターンの流行を決める。turn_order があればそれを使い、なければ乱数で並べる
std::vector<int> make_turn_trend(const Exam& exam, Rng& rng) {
    std::vector<int> out;
    if (exam.trend_attr.empty()) return out;
    if (!exam.turn_order.empty()) {
        for (int t : exam.turn_order) out.push_back(t - 1);
        return out;
    }
    // 最初と最後の決まったターンの分を取っておき、残りを乱数で並べる
    std::vector<int> counts = exam.trend_turns;
    counts.resize(3, 0);
    for (int t : exam.first_turns) --counts[t - 1];
    for (int t : exam.last_turns) --counts[t - 1];
    std::vector<int> middle;
    for (int i = 0; i < 3; ++i) middle.insert(middle.end(), std::max(0, counts[i]), i);
    std::shuffle(middle.begin(), middle.end(), rng);
    for (int t : exam.first_turns) out.push_back(t - 1);
    out.insert(out.end(), middle.begin(), middle.end());
    for (int t : exam.last_turns) out.push_back(t - 1);
    return out;
}

// H.I.F 専用アビリティ。カードを使い終わった後に発動する
void apply_hif(State& s, int uid, Rng& rng) {
    DeckCard& c = s.cards[uid];
    if (c.hif == HifAbility::None || c.hif_left <= 0) return;
    --c.hif_left;
    note(s, "[HIFアビリティ] " + c.display_name() + "(残り" + std::to_string(c.hif_left) + "回)");
    switch (c.hif) {
        case HifAbility::SleepyExile: {
            Action a;
            a.kind = ActionKind::ExileSleepy;
            do_action(s, a, Ctx{uid, false, 1, c.display_name(), false}, rng);
            break;
        }
        case HifAbility::UsesDraw:
            s.uses_left += 1;
            draw(s, 1, rng);
            break;
        case HifAbility::Uses: s.uses_left += 1; break;
        case HifAbility::None: break;
    }
}

// ---------- 値の増減(「直接効果で〜が増加」のイベントもここで出す) ----------

void gain_genki(State& s, int amount, Rng& rng, int depth) {
    if (amount <= 0 || s.genki_block_turns > 0) return;
    s.genki += amount;
    fire(s, Event::GenkiGain, rng, -1, amount, depth);
}

void gain_good(State& s, int n, Rng& rng, int depth) {
    int amount = static_cast<int>(ceil_div(1LL * (n + buff_sum(s, kGoodGainAdd)) * (100 + buff_sum(s, kGoodGainUp)), 100));
    if (amount <= 0) return;
    if (s.good_condition == 0) s.good_condition_fresh = true;
    s.good_condition += amount;
    fire(s, Event::GoodGain, rng, -1, amount, depth);
}

void gain_perfect(State& s, int n) {
    if (n <= 0) return;
    if (s.perfect_condition == 0) s.perfect_condition_fresh = true;
    s.perfect_condition += n;
}

void gain_conc(State& s, int n, Rng& rng, int depth) {
    int amount = static_cast<int>(ceil_div(1LL * (n + buff_sum(s, kConcGainAdd)) * (100 + buff_sum(s, kConcGainUp)), 100));
    if (amount <= 0) return;
    s.concentration += amount;
    fire(s, Event::ConcGain, rng, -1, amount, depth);
}

void gain_gi(State& s, int n, Rng& rng, int depth) {
    int amount = static_cast<int>(ceil_div(1LL * n * (100 + buff_sum(s, kGiGainUp)), 100));
    if (amount <= 0) return;
    s.good_impression += amount;
    fire(s, Event::GiGain, rng, -1, amount, depth);
}

void gain_mot(State& s, int n, Rng& rng, int depth) {
    int amount = static_cast<int>(ceil_div(1LL * n * (100 + buff_sum(s, kMotGainUp)), 100)) + buff_sum(s, kMotGainAdd);
    if (amount <= 0) return;
    s.motivation += amount;
    fire(s, Event::MotGain, rng, -1, amount, depth);
}

void gain_fp(State& s, int n, Rng& rng, int depth) {
    int amount = static_cast<int>(ceil_div(1LL * n * (100 + buff_sum(s, kFpGainUp)), 100));
    if (amount <= 0) return;
    s.full_power += amount;
    s.total_full_power += amount;
    fire(s, Event::FpGain, rng, -1, amount, depth);
}

void change_stance(State& s, int code, Rng& rng, int depth) {
    if (s.stance == Stance::Full || s.stance_lock_turns > 0) return;  // 全力中と指針固定中は変わらない(要確認)
    Stance target = Stance::None;
    switch (code) {
        case 1: target = is_strong(s.stance) ? Stance::Strong2 : Stance::Strong1; break;
        case 11: target = Stance::Strong2; break;
        case 3: target = is_conserve(s.stance) ? Stance::Conserve2 : Stance::Conserve1; break;
        case 13: target = Stance::Conserve2; break;
        case 5: target = Stance::Relax; break;
        default: return;
    }
    if (target == s.stance) return;
    bool was_strong = is_strong(s.stance), was_conserve = is_conserve(s.stance);
    s.stance = target;
    ++s.stance_changes;
    fire(s, Event::StanceChange, rng, -1, 0, depth);
    if (is_strong(target) && !was_strong) {
        ++s.strong_count;
        fire(s, Event::StrongEnter, rng, -1, 0, depth);
    }
    if (is_conserve(target) && !was_conserve) {
        ++s.conserve_count;
        fire(s, Event::ConserveEnter, rng, -1, 0, depth);
    }
    if (target == Stance::Strong2) fire(s, Event::StanceStrong2, rng, -1, 0, depth);
}

const char* zone_label(const State& s, const std::vector<int>* zone) {
    if (zone == &s.deck) return "山札";
    if (zone == &s.discard) return "捨て札";
    if (zone == &s.hand) return "手札";
    if (zone == &s.hold) return "保留";
    return "除外";
}

// 山札を並べ替える。並べ替え方の表にあればそれを使い、なければ乱数。logging 中は記録する
void shuffle_cards(State& s, std::vector<int>& v, Rng& rng) {
    int cycle = s.shuffle_count++;
    std::vector<int> input = v;
    const ShuffleTable* table = s.exam.shuffle_table.get();
    auto it = table ? table->find({cycle, static_cast<int>(v.size())}) : decltype(table->end()){};
    std::shuffle(v.begin(), v.end(), rng);
    if (table && it != table->end()) {
        // わかっている並べ替え方: 表に書かれたカード(並べ替える前の番号)は、その順番で引かれるようにする。
        // 書かれていないカードの位置は乱数のまま(表が全部そろっていれば、完全に同じ並びになる)
        const std::vector<int>& order = it->second;
        std::vector<int> known_uids;
        std::vector<bool> is_known(input.size(), false);
        for (int idx : order) {
            if (idx >= 0 && idx < static_cast<int>(input.size()) && !is_known[idx]) {
                is_known[idx] = true;
                known_uids.push_back(input[idx]);
            }
        }
        std::vector<size_t> slots;
        for (size_t p = 0; p < v.size(); ++p) {
            if (std::find(known_uids.begin(), known_uids.end(), v[p]) != known_uids.end()) slots.push_back(p);
        }
        if (known_uids.size() == input.size()) {
            v = known_uids;  // 全部わかっている
        } else {
            for (size_t k = 0; k < slots.size(); ++k) v[slots[k]] = known_uids[k];
        }
    }
    if (s.logging) s.shuffles.push_back({cycle, input, {}, {}});
}

void mark_inserted(State& s, int uid) {
    if (s.logging && !s.shuffles.empty()) s.shuffles.back().inserted.push_back(uid);
}

// ランダムに1つ選ぶ。再現モードで pick が指定されていれば、その名前のものを選ぶ。選んだものは記録する
size_t choose(State& s, const std::vector<std::string>& names, Rng& rng) {
    std::uniform_int_distribution<size_t> dist(0, names.size() - 1);
    size_t idx = dist(rng);
    if (s.forced_pick_pos < s.forced_picks.size()) {
        const std::string& want = s.forced_picks[s.forced_pick_pos++];
        size_t k = 0;
        while (k < names.size() && !same_card_name(names[k], want)) ++k;
        if (k < names.size()) {
            idx = k;
        } else {
            s.replay_errors.push_back("ターン" + std::to_string(s.turn) + ": ランダムに選ぶ指定「" + want +
                                      "」が候補にありません(代わりに " + names[idx] + ")");
        }
    }
    if (s.logging) s.history.push_back("pick," + std::to_string(s.turn) + "," + names[idx] + ",ランダムに選ばれたもの");
    return idx;
}

std::vector<std::string> names_of(const State& s, const std::vector<std::pair<std::vector<int>*, int>>& found) {
    std::vector<std::string> out;
    for (const auto& f : found) out.push_back(s.cards[f.second].display_name());
    return out;
}

void move_to_hand(State& s, std::vector<int>& from, int uid, Rng& rng, int depth) {
    if (&from != &s.deck) note(s, "  " + s.cards[uid].display_name() + " を" + zone_label(s, &from) + "から手札に移動");
    remove_from(from, uid);
    s.hand.push_back(uid);
    fire(s, Event::SelfToHand, rng, uid, 0, depth);
}

void move_to_hold(State& s, std::vector<int>& from, int uid, Rng& rng, int depth) {
    remove_from(from, uid);
    s.hold.push_back(uid);
    fire(s, Event::SelfToHold, rng, uid, 0, depth);
}


// 山札と捨て札から、条件に合うカードを集める(どちらの山にあるかも返す)
template <class Pred>
std::vector<std::pair<std::vector<int>*, int>> collect(State& s, bool deck, bool discard, Pred pred) {
    std::vector<std::pair<std::vector<int>*, int>> out;
    if (deck) {
        for (int uid : s.deck) if (pred(uid)) out.push_back({&s.deck, uid});
    }
    if (discard) {
        for (int uid : s.discard) if (pred(uid)) out.push_back({&s.discard, uid});
    }
    return out;
}

// カードを効果だけ使う(コストなし・使用数を減らさない)。保留のカードを使うときなど
void use_free(State& s, std::vector<int>& from, int uid, Rng& rng, int depth) {
    remove_from(from, uid);
    apply_card_effects(s, uid, rng, depth + 1, false);
    ++s.used_count;
    if (card_once(s.cards[uid])) {
        s.exile.push_back(uid);
        fire(s, Event::Exile, rng, uid, 0, depth + 1);
    } else {
        s.discard.push_back(uid);
    }
}

void apply_mod(State& s, const Action& a, const Ctx& ctx) {
    int target = a.arg(0), field = a.arg(1), value = a.arg(2);
    auto add = [&](int uid) {
        CardMods& m = s.cards[uid].mods;
        switch (field) {
            case 0: m.param += value; break;
            case 1: m.genki += value; break;
            case 2: m.gi += value; break;
            case 3: m.hits += value; break;
            case 4: m.cost += value; break;
            case 5: m.hp_cost += value; break;
            case 6: m.fp_cost += value; break;
        }
    };
    auto matches = [&](int uid) {
        const DeckCard& c = s.cards[uid];
        const CardVersion& v = c.version();
        switch (target) {
            case 0: return true;
            case 1: return c.def->type == CardType::Active;
            case 2: return c.def->type == CardType::Mental;
            case 5: return v.tag_strong;
            case 6: return v.tag_full;
            case 7: return v.tag_full && c.def->type == CardType::Active;
            case 9: return c.def->name == a.text;
            default: return false;
        }
    };
    if (target == 3) {
        for (int uid : s.hand) add(uid);
    } else if (target == 4) {
        for (int uid : s.hold) add(uid);
    } else if (target == 8) {
        if (ctx.source >= 0) add(ctx.source);
    } else {
        for (const DeckCard& c : s.cards) {
            if (matches(c.uid)) add(c.uid);
        }
    }
}

std::string dominant_plan(const State& s) {
    int counts[3] = {0, 0, 0};
    for (const DeckCard& c : s.cards) {
        if (c.def->plan == "sense") ++counts[0];
        if (c.def->plan == "logic") ++counts[1];
        if (c.def->plan == "anomaly") ++counts[2];
    }
    int best = static_cast<int>(std::max_element(counts, counts + 3) - counts);
    return best == 0 ? "sense" : best == 1 ? "logic" : "anomaly";
}

void do_action(State& s, const Action& a, const Ctx& ctx, Rng& rng) {
    const int depth = ctx.depth;
    switch (a.kind) {
        case ActionKind::None:
        case ActionKind::UseCondition:
        case ActionKind::StartInHand:
        case ActionKind::DebuffGuard:
            return;
        case ActionKind::Param: {
            int value = a.arg(0), times = a.arg(1, 1);
            if (ctx.apply_mods && ctx.source >= 0) {
                value += s.cards[ctx.source].mods.param;
                times += s.cards[ctx.source].mods.hits;
            }
            for (int t = 0; t < times; ++t) {
                int extra = static_cast<int>(ceil_div(1LL * s.total_full_power * a.arg(5), 100)) + a.arg(6) * s.used_count;
                add_score(s, calc_param(s, value, a.arg(2, 10), a.arg(3, 10), a.arg(4, 10), extra));
            }
            return;
        }
        case ActionKind::ParamPct: {
            int stat = 0;
            switch (a.arg(0)) {
                case 1: stat = s.good_condition; break;
                case 2: stat = s.good_impression; break;
                case 3: stat = s.genki; break;
                case 4: stat = s.motivation; break;
                case 5: stat = s.hp; break;
                case 6: stat = s.total_full_power; break;
                case 7: stat = s.consumed_genki; break;
            }
            int base = static_cast<int>(ceil_div(1LL * stat * a.arg(1), 100));
            if (a.arg(2) == 2) {  // 元気を半分にしてから(減った分は「消費した元気」に数える。要確認)
                s.consumed_genki += s.genki - s.genki / 2;
                s.genki /= 2;
            }
            int times = 1 + (ctx.apply_mods && ctx.source >= 0 ? s.cards[ctx.source].mods.hits : 0);
            for (int t = 0; t < times; ++t) add_score(s, calc_param(s, base, 0, 10, 0, 0));
            if (a.arg(2) == 1) {
                if (a.arg(0) == 1) s.good_condition = 0;
                if (a.arg(0) == 3) {  // 0にした分も「消費した元気」に数える(要確認)
                    s.consumed_genki += s.genki;
                    s.genki = 0;
                }
            }
            return;
        }
        case ActionKind::Genki: {
            if (s.genki_block_turns > 0) return;
            int amount = a.arg(0) + a.arg(2) * s.used_count;
            if (ctx.apply_mods && ctx.source >= 0) amount += s.cards[ctx.source].mods.genki;
            amount += static_cast<int>(ceil_div(1LL * s.motivation * a.arg(1, 10), 10));
            gain_genki(s, amount, rng, depth);
            return;
        }
        case ActionKind::GenkiFixed: s.genki += a.arg(0); return;
        case ActionKind::Good: gain_good(s, a.arg(0), rng, ctx.depth); return;
        case ActionKind::Perfect: gain_perfect(s, a.arg(0)); return;
        case ActionKind::Conc: gain_conc(s, a.arg(0), rng, depth); return;
        case ActionKind::Gi: {
            int n = a.arg(0) + (ctx.apply_mods && ctx.source >= 0 ? s.cards[ctx.source].mods.gi : 0);
            gain_gi(s, n, rng, depth);
            return;
        }
        case ActionKind::Mot: gain_mot(s, a.arg(0), rng, depth); return;
        case ActionKind::Fp: gain_fp(s, a.arg(0), rng, depth); return;
        case ActionKind::Heal: s.hp = std::min(s.hp + a.arg(0), s.exam.max_hp); return;
        case ActionKind::HealPct:
            s.hp = std::min(s.hp + static_cast<int>(ceil_div(1LL * s.exam.max_hp * a.arg(0), 100)), s.exam.max_hp);
            return;
        case ActionKind::HpLosePct:
            s.hp = std::max(0, s.hp - static_cast<int>(ceil_div(1LL * s.exam.max_hp * a.arg(0), 100)));
            return;
        case ActionKind::GoodDec: s.good_condition = std::max(0, s.good_condition - a.arg(0)); return;
        case ActionKind::ConcDec: s.concentration = std::max(0, s.concentration - a.arg(0)); return;
        case ActionKind::PerfectDec: s.perfect_condition = std::max(0, s.perfect_condition - a.arg(0)); return;
        case ActionKind::ConcFromGood:
            gain_conc(s, static_cast<int>(ceil_div(1LL * s.good_condition * a.arg(0), 100)), rng, depth);
            return;
        case ActionKind::GiFromConsumed:
            gain_gi(s, static_cast<int>(ceil_div(1LL * s.consumed_gi * a.arg(0), 100)), rng, depth);
            return;
        case ActionKind::GenkiFromConsumed:
            gain_genki(s, static_cast<int>(ceil_div(1LL * s.consumed_genki * a.arg(0), 100)), rng, depth);
            return;
        case ActionKind::Uses: s.uses_left += a.arg(0); return;
        case ActionKind::ExtraTurn: s.extra_turns += a.arg(0); return;
        case ActionKind::CostDown: s.cost_down_turns += a.arg(0); return;
        case ActionKind::CostUp: s.cost_up_turns += a.arg(0); return;
        case ActionKind::CostCut: s.cost_cut += a.arg(0); return;
        case ActionKind::GenkiBlock: s.genki_block_turns += a.arg(0); return;
        case ActionKind::StanceLock: s.stance_lock_turns += a.arg(0); return;
        case ActionKind::Enth:
            s.enthusiasm += static_cast<int>(ceil_div(1LL * a.arg(0) * (100 + buff_sum(s, kEnthUp)), 100));
            return;
        case ActionKind::Mult: {
            int* target = a.arg(0) == 8 ? &s.concentration : a.arg(0) == 2 ? &s.good_impression : &s.motivation;
            *target = static_cast<int>(ceil_div(1LL * *target * a.arg(1), 10));
            return;
        }
        case ActionKind::GiPerDeckDisc: {
            int per = std::max(1, a.arg(0));
            int k = static_cast<int>(s.deck.size() + s.discard.size()) / per;
            gain_gi(s, a.arg(1) * k, rng, depth);
            return;
        }
        case ActionKind::Draw: draw(s, a.arg(0, 1), rng); return;
        case ActionKind::EnhanceHand:
            for (int uid : s.hand) {
                DeckCard& c = s.cards[uid];
                if (c.def->plus.exists && c.def->plus.has_effects) c.plus = true;
            }
            return;
        case ActionKind::RerollHand: {
            int n = static_cast<int>(s.hand.size());
            for (int uid : s.hand) s.discard.push_back(uid);
            s.hand.clear();
            draw(s, n, rng);
            return;
        }
        case ActionKind::ZeroCostNext: s.zero_cost_next += a.arg(0); return;
        case ActionKind::DoubleNext:
            s.double_next += a.arg(0);
            s.double_next_active_only = a.arg(1);
            s.double_next_turns = a.arg(2, -1);
            return;
        case ActionKind::Buff: {
            Buff b;
            b.kind = a.arg(0);
            b.value = a.arg(1);
            b.turns = a.arg(2, -1);
            b.fresh = true;
            if (b.kind == kEnthAdd) s.enthusiasm += b.value;
            s.buffs.push_back(b);
            return;
        }
        case ActionKind::Stance: change_stance(s, a.arg(0), rng, depth); return;
        case ActionKind::Generate: {
            const CardDef* def = find_def_by_name(a.text);
            if (!def) return;
            int uid = new_card(s, def, false);
            if (a.arg(0) == 1 || s.deck.empty()) {
                s.deck.insert(s.deck.begin(), uid);
            } else {
                std::uniform_int_distribution<size_t> pos(0, s.deck.size());
                s.deck.insert(s.deck.begin() + static_cast<long>(pos(rng)), uid);
            }
            mark_inserted(s, uid);
            return;
        }
        case ActionKind::ExileSleepy: {
            auto found = collect(s, true, true, [&](int uid) { return s.cards[uid].def->name == "眠気"; });
            if (found.empty()) return;
            auto [zone, uid] = found[choose(s, names_of(s, found), rng)];
            remove_from(*zone, uid);
            s.exile.push_back(uid);
            fire(s, Event::Exile, rng, uid, 0, depth);
            return;
        }
        case ActionKind::GenerateRandomPlus: {
            std::string plan = dominant_plan(s);
            std::vector<const CardDef*> candidates;
            for (const CardDef* d : g_pool) {
                bool rarity_ok = a.arg(0) == 1 ? d->rarity == "SSR" : (d->rarity != "LR" && d->rarity != "-");
                if ((d->plan == plan || d->plan == "free") && d->source == "common" && rarity_ok &&
                    d->plus.exists && d->plus.has_effects) {
                    candidates.push_back(d);
                }
            }
            if (candidates.empty()) return;
            std::vector<std::string> cnames;
            for (const CardDef* d : candidates) cnames.push_back(d->name + "+");
            int uid = new_card(s, candidates[choose(s, cnames, rng)], true);
            if (static_cast<int>(s.hand.size()) < kHandLimit) {
                s.hand.push_back(uid);
            } else {
                s.discard.push_back(uid);
            }
            return;
        }
        case ActionKind::MoveTop: {
            for (int i = 0; i < a.arg(0, 1); ++i) {
                auto found = collect(s, true, true, [&](int uid) {
                    const DeckCard& c = s.cards[uid];
                    if (a.arg(1) == 1) return c.def->rarity == "SSR";
                    if (a.arg(1) == 3) return c.def->type == CardType::Mental;
                    if (a.arg(1) == 4) return c.def->type != CardType::Trouble;
                    return c.def->type == CardType::Active;
                });
                if (found.empty()) return;
                auto [zone, uid] = found[choose(s, names_of(s, found), rng)];
                note(s, "  " + s.cards[uid].display_name() + " を" + zone_label(s, zone) + "から山札の一番上に移動");
                remove_from(*zone, uid);
                s.deck.insert(s.deck.begin(), uid);
                mark_inserted(s, uid);
            }
            return;
        }
        case ActionKind::MoveNamedTop: {
            auto found = collect(s, true, true, [&](int uid) { return s.cards[uid].def->name == a.text; });
            if (found.empty()) return;
            auto [zone, uid] = found.front();
            note(s, "  " + s.cards[uid].display_name() + " を" + zone_label(s, zone) + "から山札の一番上に移動");
            remove_from(*zone, uid);
            s.deck.insert(s.deck.begin(), uid);
            mark_inserted(s, uid);
            return;
        }
        case ActionKind::MoveNamedHand: {
            for (int i = 0; i < a.arg(0, 1); ++i) {
                auto found = collect(s, true, true, [&](int uid) { return s.cards[uid].def->name == a.text; });
                if (found.empty()) return;
                auto [zone, uid] = found.front();
                move_to_hand(s, *zone, uid, rng, depth);
            }
            return;
        }
        case ActionKind::HoldChoose: {
            // どのカードを選ぶかは、今はランダムに決める(AI に選ばせるのは今後の課題)
            for (int i = 0; i < a.arg(1, 1); ++i) {
                std::vector<std::pair<std::vector<int>*, int>> found;
                if (a.arg(0) == 0) {
                    for (int uid : s.hand) found.push_back({&s.hand, uid});
                } else {
                    found = collect(s, true, a.arg(0) == 1, [](int) { return true; });
                }
                if (found.empty()) return;
                auto [zone, uid] = found[choose(s, names_of(s, found), rng)];
                move_to_hold(s, *zone, uid, rng, depth);
            }
            return;
        }
        case ActionKind::SelfHold: return;  // use_card が見て、使い終わったカードを保留へ移す
        case ActionKind::HoldToHand: {
            std::vector<int> ids = s.hold;
            for (int uid : ids) move_to_hand(s, s.hold, uid, rng, depth);
            return;
        }
        case ActionKind::HoldUseFree: {
            std::vector<int> ids = s.hold;
            for (int uid : ids) use_free(s, s.hold, uid, rng, depth);
            return;
        }
        case ActionKind::UseRandomRFree: {
            for (int i = 0; i < a.arg(0, 1); ++i) {
                std::vector<int> found;
                for (int uid : s.hand) {
                    if (s.cards[uid].def->rarity == "R") found.push_back(uid);
                }
                if (found.empty()) return;
                std::vector<std::string> rnames;
                for (int u : found) rnames.push_back(s.cards[u].display_name());
                use_free(s, s.hand, found[choose(s, rnames, rng)], rng, depth);
            }
            return;
        }
        case ActionKind::Mod: apply_mod(s, a, ctx); return;
        case ActionKind::ReuseSelf:
            if (ctx.source >= 0) apply_card_effects(s, ctx.source, rng, depth + 1, true);
            return;
        case ActionKind::HpLose: s.hp = std::max(0, s.hp - a.arg(0)); return;
        case ActionKind::MoveIdolHand:
        case ActionKind::ChooseToHand: {
            bool idol = a.kind == ActionKind::MoveIdolHand;
            auto found = collect(s, true, true, [&](int uid) {
                const DeckCard& c = s.cards[uid];
                return c.def->type != CardType::Trouble && (!idol || c.def->source == "idol");
            });
            if (found.empty() || static_cast<int>(s.hand.size()) >= kHandLimit) return;
            auto [zone, uid] = found[choose(s, names_of(s, found), rng)];
            move_to_hand(s, *zone, uid, rng, depth);
            return;
        }
        case ActionKind::UpgradeHand: {
            // 手札を全てレッスン中強化(+が無いカード・+のカスタマイズ版が無いカードはそのまま)
            for (int uid : s.hand) {
                DeckCard& c = s.cards[uid];
                if (c.plus || !c.def->plus.exists || !c.def->plus.has_effects) continue;
                if (!c.variant.empty() && !c.def->variants.count("yes|" + c.variant)) continue;
                c.plus = true;
                note(s, "  " + c.display_name() + " をレッスン中強化");
            }
            return;
        }
        case ActionKind::PlayFromHand: {
            // 例: ランダムな手札にあるメンタルスキルカード(SR)1枚をコストを消費せず使用
            static const char* kRar[] = {"", "SSR", "SR", "R"};
            std::vector<int> cand;
            for (int uid : s.hand) {
                const DeckCard& c = s.cards[uid];
                if (uid == ctx.source || c.def->type == CardType::Trouble) continue;
                if (a.arg(0) == 1 && c.def->type != CardType::Active) continue;
                if (a.arg(0) == 2 && c.def->type != CardType::Mental) continue;
                if (a.arg(1) > 0 && a.arg(1) < 4 && c.def->rarity != kRar[a.arg(1)]) continue;
                cand.push_back(uid);
            }
            if (cand.empty()) return;
            std::uniform_int_distribution<size_t> d(0, cand.size() - 1);
            int uid = cand[d(rng)];
            note(s, "  " + s.cards[uid].display_name() + " をコストを消費せず使用");
            remove_from(s.hand, uid);
            play_card(s, uid, rng, false);
            return;
        }
        case ActionKind::PlayChosen: {
            // 除外以外(手札・山札・捨札・保留)のスキルカードを1枚選び、コストを消費して使用
            std::vector<std::pair<std::vector<int>*, int>> found;
            for (std::vector<int>* z : {&s.hand, &s.deck, &s.discard, &s.hold}) {
                for (int uid : *z) {
                    if (uid == ctx.source || s.cards[uid].def->type == CardType::Trouble) continue;
                    if (!can_pay(s, uid)) continue;
                    found.push_back({z, uid});
                }
            }
            if (found.empty()) return;
            auto [zone, uid] = found[choose(s, names_of(s, found), rng)];
            note(s, "  " + s.cards[uid].display_name() + " を" + zone_label(s, zone) + "から使用");
            remove_from(*zone, uid);
            play_card(s, uid, rng, true);
            return;
        }
        case ActionKind::CopyHandBottom: {
            // 使ったカード自身は手札から出ているので選べない
            std::vector<int> cand;
            for (int uid : s.hand) {
                if (uid != ctx.source && s.cards[uid].def->type != CardType::Trouble) cand.push_back(uid);
            }
            if (cand.empty()) return;
            std::vector<std::string> cnames;
            for (int uid : cand) cnames.push_back(s.cards[uid].display_name());
            int src = cand[choose(s, cnames, rng)];
            DeckCard copy = s.cards[src];
            copy.uid = static_cast<int>(s.cards.size());
            copy.hif = HifAbility::None;
            copy.hif_left = 0;
            s.cards.push_back(copy);
            s.deck.push_back(copy.uid);
            mark_inserted(s, copy.uid);
            note(s, "  " + copy.display_name() + " を山札の一番下に複製");
            return;
        }
    }
}

void run_effect(State& s, const Effect& e, const Ctx& ctx, Rng& rng) {
    if (!conds_ok(s, e.conds)) return;
    if (e.timing == Timing::Now) {
        do_action(s, e.action, ctx, rng);
        return;
    }
    Scheduled sc;
    sc.timing = e.timing;
    // 「次のターンのターン終了時」は、予約したターンの終了時にも1つ減るので1つ多く持たせる
    sc.turns_left = e.timing == Timing::DelayEnd ? e.timing_n + 1 : e.timing_n;
    sc.effect = e;
    sc.effect.timing = Timing::Now;
    sc.effect.conds.clear();  // 条件は予約した時点で確認済み
    sc.source_uid = ctx.source;
    sc.seq = s.next_seq++;
    sc.priority = ctx.source >= 0 ? s.cards[ctx.source].def->priority : 0;
    sc.from_item = ctx.item;
    sc.label = !ctx.label.empty() ? ctx.label : ctx.source >= 0 ? s.cards[ctx.source].display_name() : "効果";
    s.scheduled.push_back(sc);
}

ActiveTrigger make_trigger(const std::vector<Effect>& effects, size_t first, int source, const std::string& label) {
    ActiveTrigger t;
    t.label = label;
    t.spec = effects[first].trigger;
    t.source_uid = source;
    t.turns_left = t.spec.turns;
    t.fresh = true;
    for (size_t j = first; j < effects.size(); ++j) {
        if (!effects[j].has_trigger || effects[j].group != effects[first].group) continue;
        Effect e = effects[j];
        e.has_trigger = false;
        if (t.spec.scope != Scope::Item) e.conds.clear();  // 「〜の場合、以降…」の条件は登録するときに確認済み
        t.effects.push_back(e);
    }
    return t;
}

// カードの効果を順番に実行する。トリガーは登録だけする
// 効果の行を順番に実行する。トリガーは登録だけする(source はカードの uid。ドリンクは -1)
void run_effects(State& s, const std::vector<Effect>& effects, int source, bool apply_mods, Rng& rng, int depth,
                 bool skip_reuse, const std::string& label) {
    if (depth > kMaxDepth) return;
    Ctx ctx{source, apply_mods, depth, label, false};
    int registered_group = -1;
    for (size_t i = 0; i < effects.size(); ++i) {
        const Effect& e = effects[i];
        if (e.has_trigger) {
            if (e.trigger.scope == Scope::Growth || e.trigger.scope == Scope::Move || e.trigger.scope == Scope::Item) {
                continue;  // 最初から登録済み
            }
            if (e.trigger.scope == Scope::Reuse && skip_reuse) continue;
            if (e.group == registered_group) continue;
            registered_group = e.group;
            if (!conds_ok(s, e.conds)) continue;  // 「〜の場合以降…」の外側の条件
            s.triggers.push_back(make_trigger(effects, i, source, label));
            s.triggers.back().seq = s.next_seq++;
            s.triggers.back().priority = source >= 0 ? s.cards[source].def->priority : 0;
            continue;
        }
        run_effect(s, e, ctx, rng);
    }
}

void apply_card_effects(State& s, int uid, Rng& rng, int depth, bool skip_reuse) {
    // effects は CardDef の中なので、cards が増えても参照は無効にならない
    run_effects(s, s.cards[uid].version().effects, uid, true, rng, depth, skip_reuse, s.cards[uid].display_name());
}

bool filter_ok(const State& s, Filter f, int uid, const std::string& name) {
    if (f == Filter::Any) return true;
    if (uid < 0) return false;
    const DeckCard& c = s.cards[uid];
    const CardVersion& v = c.version();
    switch (f) {
        case Filter::Active: return c.def->type == CardType::Active;
        case Filter::Mental: return c.def->type == CardType::Mental;
        case Filter::TagGenki: return v.tag_genki;
        case Filter::TagGi: return v.tag_gi;
        case Filter::TagStrong: return v.tag_strong;
        case Filter::TagFull: return v.tag_full;
        case Filter::Named: return c.def->name == name;
        default: return true;
    }
}

// トリガー i が、このイベントで発動する条件を満たしているか
bool trigger_ready(const State& s, size_t i, Event ev, int uid, int amount) {
    const ActiveTrigger& t = s.triggers[i];
    if (t.spec.event != ev) return false;
    if (t.spec.count >= 0 && t.fired >= t.spec.count) return false;
    if (t.turns_left == 0) return false;
    if (t.spec.per_turn >= 0 && t.fired_this_turn >= t.spec.per_turn) return false;
    // 自分自身の移動・使用にだけ反応するもの
    if ((ev == Event::SelfToHand || ev == Event::SelfToHold || ev == Event::SelfUsed) && uid != t.source_uid) return false;
    if ((ev == Event::UsePre || ev == Event::UsePost) && !filter_ok(s, t.spec.filter, uid, t.spec.name)) return false;
    if ((ev == Event::ConcGain || ev == Event::GenkiGain || ev == Event::GoodGain) && amount < t.spec.threshold) return false;
    return conds_ok(s, t.spec.conds);
}

// トリガー i を1回発動する(「○回ごと」の数え上げもここ)
void fire_one(State& s, size_t i, Event ev, Rng& rng, int depth) {
    ++s.triggers[i].counter;
    if (s.triggers[i].counter % std::max(1, s.triggers[i].spec.every) != 0) return;
    ++s.triggers[i].fired;
    ++s.triggers[i].fired_this_turn;
    note(s, "[発動] " + s.triggers[i].label + "(" + event_name(ev) + ")");
    // 発動中に triggers が増えると参照が無効になるので、必要なものをコピーしておく
    std::vector<Effect> effects = s.triggers[i].effects;
    int source = s.triggers[i].source_uid;
    bool growth = s.triggers[i].spec.scope == Scope::Growth;
    std::string label = s.triggers[i].label;
    Ctx ctx{source, false, depth + 1, label, s.triggers[i].spec.scope == Scope::Item};
    for (const Effect& e : effects) {
        if (growth && e.action.kind != ActionKind::Mod) continue;
        run_effect(s, e, ctx, rng);
    }
}

// 同じタイミングで発動するものは「Pアイテム → スキルカードなどの効果(カードの優先度 → 付与された順)」の順にする
void fire(State& s, Event ev, Rng& rng, int uid, int amount, int depth) {
    if (depth > kMaxDepth) return;
    // 発動中に増えたトリガーは、このイベントでは発動しない
    std::vector<size_t> order;
    for (size_t i = 0; i < s.triggers.size(); ++i) {
        if (s.triggers[i].spec.event == ev) order.push_back(i);
    }
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const ActiveTrigger& x = s.triggers[a];
        const ActiveTrigger& y = s.triggers[b];
        bool xi = x.spec.scope == Scope::Item, yi = y.spec.scope == Scope::Item;
        if (xi != yi) return xi;
        if (x.priority != y.priority) return x.priority < y.priority;
        return x.seq < y.seq;
    });
    for (size_t i : order) {
        if (trigger_ready(s, i, ev, uid, amount)) fire_one(s, i, ev, rng, depth);
    }
}

// ターン開始時・終了時の処理。トリガー(以降〜)と予約された効果(Nターン後など)をまとめて、
// 「Pアイテム → それ以外(カードの優先度 → 付与された順)」の順に実行する
void run_turn_timing(State& s, Event ev, const std::vector<Timing>& timings, Rng& rng) {
    struct Entry {
        bool item;
        int priority;
        int seq;
        int trigger;  // -1 なら予約
        Scheduled sc;
    };
    std::vector<Entry> list;
    // 予約: 今回発動するものを取り出す(実行中に増えた予約は次の機会に回る)
    std::vector<Scheduled> keep;
    for (Scheduled& sc : s.scheduled) {
        bool match = std::find(timings.begin(), timings.end(), sc.timing) != timings.end();
        bool due = false;
        if (match) {
            if (sc.timing == Timing::FinalEnd) due = s.turn == last_turn(s);
            else due = --sc.turns_left <= 0;
        }
        if (due) list.push_back({sc.from_item, sc.priority, sc.seq, -1, sc});
        else keep.push_back(sc);
    }
    s.scheduled = keep;
    for (size_t i = 0; i < s.triggers.size(); ++i) {
        if (s.triggers[i].spec.event == ev) {
            list.push_back({s.triggers[i].spec.scope == Scope::Item, s.triggers[i].priority, s.triggers[i].seq,
                            static_cast<int>(i), {}});
        }
    }
    std::stable_sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) {
        if (a.item != b.item) return a.item;
        if (a.priority != b.priority) return a.priority < b.priority;
        return a.seq < b.seq;
    });
    for (const Entry& e : list) {
        if (e.trigger >= 0) {
            if (trigger_ready(s, e.trigger, ev, -1, 0)) fire_one(s, e.trigger, ev, rng, 0);
        } else {
            note(s, "[予約していた効果] " + e.sc.label);
            Ctx ctx{e.sc.source_uid, false, 1, e.sc.label, e.sc.from_item};
            do_action(s, e.sc.effect.action, ctx, rng);
        }
    }
}

int effective_cost(const State& s, int uid) {
    const DeckCard& c = s.cards[uid];
    const CardVersion& v = c.version();
    int cost = v.cost + c.mods.cost;
    if (v.cost_type == CostType::Hp) cost += c.mods.hp_cost;
    if (v.cost_type == CostType::FullPower) cost += c.mods.fp_cost;
    cost = std::max(0, cost);
    if (v.cost_type == CostType::Normal || v.cost_type == CostType::Hp) {
        if (s.zero_cost_next > 0) return 0;
        bool down = s.cost_down_turns > 0, up = s.cost_up_turns > 0;
        if (down && !up) cost = static_cast<int>(ceil_div(cost, 2));
        if (up && !down) cost *= 2;
        cost = std::max(0, cost - s.cost_cut);
    }
    return cost;
}

bool can_pay(const State& s, int uid) {
    int cost = effective_cost(s, uid);
    switch (s.cards[uid].version().cost_type) {
        case CostType::Normal: return s.genki + s.hp >= cost;  // 体力がマイナスになるなら使えない
        case CostType::Hp: return s.hp >= cost;
        case CostType::GoodCondition: return s.good_condition >= cost;
        case CostType::Concentration: return s.concentration >= cost;
        case CostType::PerfectCondition: return s.perfect_condition >= cost;
        case CostType::Motivation: return s.motivation >= cost;
        case CostType::GoodImpression: return s.good_impression >= cost;
        case CostType::FullPower: return s.full_power >= cost;
    }
    return false;
}

void pay_cost(State& s, int uid, Rng& rng) {
    int cost = effective_cost(s, uid);
    CostType type = s.cards[uid].version().cost_type;
    if ((type == CostType::Normal || type == CostType::Hp) && s.zero_cost_next > 0) --s.zero_cost_next;
    int hp_lost = 0;
    switch (type) {
        case CostType::Normal: {
            int from_genki = std::min(s.genki, cost);
            s.genki -= from_genki;
            s.consumed_genki += from_genki;
            hp_lost = cost - from_genki;
            s.hp -= hp_lost;
            break;
        }
        case CostType::Hp: hp_lost = cost; s.hp -= cost; break;
        case CostType::GoodCondition: s.good_condition -= cost; break;
        case CostType::Concentration: s.concentration -= cost; break;
        case CostType::PerfectCondition: s.perfect_condition -= cost; break;
        case CostType::Motivation: s.motivation -= cost; break;
        case CostType::GoodImpression: s.good_impression -= cost; s.consumed_gi += cost; break;
        case CostType::FullPower: s.full_power -= cost; break;
    }
    if (hp_lost > 0) fire(s, Event::HpCost, rng, uid, hp_lost, 0);
}

}  // namespace

void set_card_pool(const std::vector<const CardDef*>& pool) { g_pool = pool; }

int calc_param(const State& s, int value, int conc_rate10, int good_rate10, int enth_rate10, int extra) {
    // 1. 集中の部分は先に切り上げる(レッスンで確認済み)。集中強化があれば集中の効果を強める
    long long conc_part = ceil_div(1LL * s.concentration * conc_rate10 * (100 + buff_sum(s, kConcStrength)), 1000);
    long long enth_part = ceil_div(1LL * s.enthusiasm * enth_rate10, 10);
    // 2. カードのパラメータ値(最終)
    long long base = std::max(0LL, value + conc_part + enth_part + extra);
    // 3. 好調・絶好調の倍率(1000分率)。「好調効果をN倍適用」は好調の上乗せ分をN倍する
    long long good = 1000;
    if (s.good_condition > 0) {
        long long bonus = 500 + (s.perfect_condition > 0 ? 100LL * s.good_condition : 0);
        good = 1000 + bonus * good_rate10 / 10;
    }
    // 4. 指針とパラメータ上昇量増加をかけて切り上げる
    long long num = base * good * stance_mult_permille(s) * (100 + buff_sum(s, kParamUp));
    return static_cast<int>(ceil_div(num, 1000LL * 1000 * 100));
}

State init_state(const std::vector<DeckCard>& cards, const Exam& exam, Rng& rng, const Loadout* loadout) {
    State s;
    s.exam = exam;
    // スコアボーナスを乱数で決める(bonus_mode=random)
    for (size_t i = 0; i < exam.bonus_ranges.size() && i < s.exam.trend_bonus.size(); ++i) {
        std::uniform_int_distribution<int> d(exam.bonus_ranges[i].first, exam.bonus_ranges[i].second);
        s.exam.trend_bonus[i] = d(rng);
    }
    s.turn = 1;
    s.hp = exam.start_hp;
    s.cards = cards;
    for (DeckCard& c : s.cards) {
        c.hif_left = c.hif == HifAbility::Uses ? 2 : c.hif == HifAbility::None ? 0 : 1;
    }
    // H.I.F応援棒: デッキが足りなければ基本カードをランダムに足す
    if (!exam.fill_card_ids.empty()) {
        std::uniform_int_distribution<size_t> pick(0, exam.fill_card_ids.size() - 1);
        while (static_cast<int>(s.cards.size()) < exam.fill_deck_to) {
            const CardDef* def = find_def_by_id(exam.fill_card_ids[pick(rng)]);
            if (!def) throw std::runtime_error("試験の設定の fill_cards に知らない id があります");
            new_card(s, def, false);
        }
    }
    // 眠気を入れておく
    if (exam.start_sleepy > 0) {
        const CardDef* sleepy = find_def_by_name("眠気");
        if (!sleepy) throw std::runtime_error("眠気が cards.csv にありません");
        for (int i = 0; i < exam.start_sleepy; ++i) new_card(s, sleepy, false);
    }
    s.turn_trend = make_turn_trend(exam, rng);
    // 試験開始時の効果
    s.genki = exam.start_genki;
    s.motivation = exam.start_motivation;
    s.good_impression = exam.start_good_impression;
    s.good_condition = exam.start_good_condition;
    s.concentration = exam.start_concentration;
    if (exam.start_param_mod != 0) {
        for (DeckCard& c : s.cards) c.mods.param += exam.start_param_mod;
    }
    std::vector<int> start_hand;
    for (const DeckCard& c : s.cards) {
        if (c.version().start_in_hand) start_hand.push_back(c.uid); else s.deck.push_back(c.uid);
    }
    shuffle_cards(s, s.deck, rng);
    // 「レッスン開始時手札に入る」カードは山札の一番上に置き、最初に引く
    s.deck.insert(s.deck.begin(), start_hand.begin(), start_hand.end());
    // [成長] と [移動時効果] は試験の最初から有効
    for (const DeckCard& c : s.cards) {
        const std::vector<Effect>& effects = c.version().effects;
        int done_group = -1;
        for (size_t i = 0; i < effects.size(); ++i) {
            const Effect& e = effects[i];
            if (!e.has_trigger || (e.trigger.scope != Scope::Growth && e.trigger.scope != Scope::Move)) continue;
            if (e.group == done_group) continue;
            done_group = e.group;
            ActiveTrigger t = make_trigger(effects, i, c.uid, c.display_name());
            t.fresh = false;
            t.seq = s.next_seq++;
            t.priority = c.def->priority;
            s.triggers.push_back(t);
        }
    }
    // Pドリンクと Pアイテム
    if (loadout) {
        s.drinks = loadout->drinks;
        for (const auto& [item, plus] : loadout->pitems) {
            s.pitem_names.push_back(item->name + (plus ? "+" : ""));
            const std::vector<Effect>& effects = item->version(plus).effects;
            if (!effects.empty() && effects.front().has_trigger) {
                ActiveTrigger t = make_trigger(effects, 0, -1, "[Pアイテム] " + item->name);
                t.fresh = false;
                t.seq = s.next_seq++;
                s.triggers.push_back(t);
            }
        }
    }
    return s;
}

bool can_drink(const State& s, int index) {
    if (index < 0 || index >= static_cast<int>(s.drinks.size())) return false;
    // 体力消費があるドリンクは、体力が足りないと使えない(要確認)
    int need = 0;
    for (const Effect& e : s.drinks[index]->base.effects) {
        if (e.action.kind == ActionKind::HpLose && !e.has_trigger) need += e.action.arg(0);
    }
    return s.hp >= need;
}

void use_drink(State& s, int index, Rng& rng) {
    if (!can_drink(s, index)) throw std::logic_error("使えないドリンクです");
    const ItemDef* d = s.drinks[index];
    s.drinks.erase(s.drinks.begin() + index);
    note(s, "[ドリンク] " + d->name);
    run_effects(s, d->base.effects, -1, false, rng, 0, false, "[ドリンク] " + d->name);
}

void start_turn(State& s, Rng& rng) {
    note(s, "── ターン" + std::to_string(s.turn) + " 開始(" + turn_attr_name(s, s.turn) + " スコアボーナス" +
                std::to_string(current_bonus_percent(s)) + "%)");
    for (ActiveTrigger& t : s.triggers) t.fired_this_turn = 0;
    // 全力値が貯まっていたら全力になる(要確認)
    if (s.stance != Stance::Full && s.full_power >= kFullPowerNeed) {
        s.full_power -= kFullPowerNeed;
        s.stance = Stance::Full;
        ++s.full_count;
        fire(s, Event::FullEnter, rng, -1, 0, 0);
        std::vector<int> ids = s.hold;
        for (int uid : ids) move_to_hand(s, s.hold, uid, rng, 0);  // 保留のカードが手札に戻る
    }
    s.uses_left = 1;
    for (const Buff& b : s.buffs) {
        if (b.kind == kEnthAdd) s.enthusiasm += b.value;
    }
    draw(s, kDrawPerTurn, rng);
    // アイドルへの道の応援・トラブル
    for (const auto& [turn, ev] : s.exam.stage_events) {
        if (turn != s.turn) continue;
        bool ok = !ev->base.effects.empty() && conds_ok(s, ev->base.effects.front().conds);
        note(s, std::string(ok ? "[応援・トラブル 発動] " : "[応援・トラブル 条件を満たさず] ") + ev->name + ": " + ev->base.text);
        run_effects(s, ev->base.effects, -1, false, rng, 0, false, "[ステージ] " + ev->name);
    }
    run_turn_timing(s, Event::TurnStart, {Timing::Delay}, rng);
}

void draw(State& s, int n, Rng& rng) {
    for (int i = 0; i < n; ++i) {
        if (s.deck.empty()) {
            if (s.discard.empty()) return;  // 山札も捨て札も空なら引けない
            note(s, "  山札が空なので、捨て札" + std::to_string(s.discard.size()) + "枚をシャッフルして山札に戻した");
            s.deck = s.discard;
            s.discard.clear();
            shuffle_cards(s, s.deck, rng);
        }
        if (static_cast<int>(s.hand.size()) >= kHandLimit) return;
        int uid = s.deck.front();
        if (s.forced_pos < s.forced_draws.size()) {
            // 再現モード: 指定されたカードを山札から探して引く
            const std::string& want = s.forced_draws[s.forced_pos++];
            auto it = std::find_if(s.deck.begin(), s.deck.end(),
                                   [&](int u) { return same_card_name(s.cards[u].display_name(), want); });
            if (it != s.deck.end()) {
                uid = *it;
            } else {
                s.replay_errors.push_back("ターン" + std::to_string(s.turn) + ": 「" + want +
                                          "」を引く指定ですが、山札にありません(代わりに " +
                                          s.cards[uid].display_name() + " を引きました)");
            }
        }
        note(s, "  引いた: " + s.cards[uid].display_name());
        if (s.logging && !s.shuffles.empty()) s.shuffles.back().drawn.push_back(uid);
        if (s.logging) s.history.push_back("draw," + std::to_string(s.turn) + "," + s.cards[uid].display_name() + ",");
        move_to_hand(s, s.deck, uid, rng, 0);
    }
}

bool can_use(const State& s, int uid) {
    if (s.uses_left <= 0) return false;
    if (uid < 0 || uid >= static_cast<int>(s.cards.size())) return false;
    if (std::find(s.hand.begin(), s.hand.end(), uid) == s.hand.end()) return false;
    const DeckCard& c = s.cards[uid];
    // トラブルカード(眠気など)も使える。何も起こらず除外に移動する(cards.csv で「レッスン中1回」にしてある)
    if (c.def->type == CardType::Active && buff_sum(s, kActiveBan) > 0) return false;
    const CardVersion& v = c.version();
    if (!v.exists || !v.has_effects) return false;
    if (!conds_ok(s, v.use_conditions)) return false;
    return can_pay(s, uid);
}

bool use_conditions_ok(const State& s, int uid) {
    return conds_ok(s, s.cards[uid].version().use_conditions);
}

std::vector<PlayerAction> legal_actions(const State& s) {
    std::vector<PlayerAction> actions;
    for (int uid : s.hand) {
        if (can_use(s, uid)) actions.push_back(PlayerAction::use(uid));
    }
    for (int i = 0; i < static_cast<int>(s.drinks.size()); ++i) {
        // 同じドリンクを複数持っているときは1つだけ候補にする
        bool dup = false;
        for (int j = 0; j < i; ++j) dup = dup || s.drinks[j] == s.drinks[i];
        if (!dup && can_drink(s, i)) actions.push_back(PlayerAction::drink(i));
    }
    actions.push_back(PlayerAction::rest());
    return actions;
}

// カードを使う本体(手札から出した後)。pay=false ならコストを払わない(「コストを消費せず使用」)
void play_card(State& s, int uid, Rng& rng, bool pay) {
    if (pay) pay_cost(s, uid, rng);
    fire(s, Event::UsePre, rng, uid, 0, 0);

    bool is_active = s.cards[uid].def->type == CardType::Active;
    int reps = 1;
    if (s.double_next > 0 && (!s.double_next_active_only || is_active)) {
        --s.double_next;
        reps = 2;
    }
    bool to_hold = false;
    for (int r = 0; r < reps; ++r) {
        apply_card_effects(s, uid, rng, 0, r > 0);
    }
    // 「自身を保留に移動」は、条件つきのこともあるので効果の中で判定済みのものだけを見る
    for (const Effect& e : s.cards[uid].version().effects) {
        if (e.action.kind == ActionKind::SelfHold && !e.has_trigger && conds_ok(s, e.conds)) to_hold = true;
    }
    ++s.used_count;

    if (to_hold) {
        s.hold.push_back(uid);
        fire(s, Event::SelfToHold, rng, uid, 0, 0);
    } else if (card_once(s.cards[uid])) {
        s.exile.push_back(uid);
        fire(s, Event::Exile, rng, uid, 0, 0);
    } else {
        s.discard.push_back(uid);
    }
    fire(s, Event::SelfUsed, rng, uid, 0, 0);
    fire(s, Event::UsePost, rng, uid, 0, 0);
    apply_hif(s, uid, rng);
    CardType type = s.cards[uid].def->type;
    s.last_used_type = type == CardType::Active ? 0 : type == CardType::Mental ? 1 : 2;
}

void use_card(State& s, int uid, Rng& rng) {
    if (!can_use(s, uid)) throw std::logic_error("使えないカードです: uid " + std::to_string(uid));
    note(s, "[使用] " + s.cards[uid].display_name() + "(コスト " + std::to_string(effective_cost(s, uid)) + ")");
    remove_from(s.hand, uid);
    play_card(s, uid, rng, true);
    --s.uses_left;
}

void rest(State& s, Rng& rng) {
    note(s, "[休む] 体力+" + std::to_string(kRestHeal));
    s.hp = std::min(s.hp + kRestHeal, s.exam.max_hp);
    fire(s, Event::Rest, rng, -1, 0, 0);
}

void end_turn(State& s, Rng& rng) {
    note(s, "── ターン" + std::to_string(s.turn) + " 終了");
    // 使わなかった手札は捨て札へ(要確認)
    for (int uid : s.hand) s.discard.push_back(uid);
    s.hand.clear();

    run_turn_timing(s, Event::TurnEnd, {Timing::DelayEnd, Timing::FinalEnd}, rng);

    // 好印象: ターン終了時に好印象の分だけパラメータが上がり、1減る(要確認)
    if (s.good_impression > 0) {
        note(s, "[好印象] ターン終了時 好印象" + std::to_string(s.good_impression));
        int base = static_cast<int>(ceil_div(1LL * s.good_impression * (100 + buff_sum(s, kGiStrengthen)), 100));
        add_score(s, calc_param(s, base, 0, 0, 0, 0));
        --s.good_impression;
    }

    // 全力はそのターンだけ(要確認)
    if (s.stance == Stance::Full) {
        s.stance = Stance::None;
        fire(s, Event::FullRelease, rng, -1, 0, 0);
    }

    tick(s.good_condition, s.good_condition_fresh);
    tick(s.perfect_condition, s.perfect_condition_fresh);
    for (Buff& b : s.buffs) {
        if (b.turns < 0) continue;
        if (b.fresh) b.fresh = false; else --b.turns;
    }
    s.buffs.erase(std::remove_if(s.buffs.begin(), s.buffs.end(), [](const Buff& b) { return b.turns == 0; }),
                  s.buffs.end());
    for (ActiveTrigger& t : s.triggers) {
        if (t.turns_left < 0) continue;
        if (t.fresh) t.fresh = false; else --t.turns_left;
    }
    s.triggers.erase(std::remove_if(s.triggers.begin(), s.triggers.end(),
                                    [](const ActiveTrigger& t) {
                                        return t.turns_left == 0 || (t.spec.count >= 0 && t.fired >= t.spec.count);
                                    }),
                     s.triggers.end());
    auto dec = [](int& v) { if (v > 0) --v; };
    dec(s.cost_down_turns);
    dec(s.cost_up_turns);
    dec(s.genki_block_turns);
    dec(s.stance_lock_turns);
    if (s.double_next_turns > 0 && --s.double_next_turns == 0) s.double_next = 0;
    s.enthusiasm = 0;
    s.uses_left = 0;
    ++s.turn;
}

const char* event_label(Event e) { return event_name(e); }

namespace {

const char* buff_name(int kind) {
    switch (kind) {
        case kParamUp: return "パラメータ上昇量増加";
        case kGiStrengthen: return "好印象強化";
        case kGiGainUp: return "好印象増加量増加";
        case kMotGainUp: return "やる気増加量増加";
        case kMotGainAdd: return "やる気増加量追加";
        case kConcGainUp: return "集中増加量増加";
        case kConcGainAdd: return "集中増加量追加";
        case kGoodGainUp: return "好調増加量増加";
        case kConcStrength: return "集中強化";
        case kEnthUp: return "熱意増加";
        case kFpGainUp: return "全力値増加量増加";
        case kFullStrength: return "全力強化";
        case kActiveBan: return "アクティブスキルカード使用不可";
        case kEnthAdd: return "熱意追加";
        case kGoodGainAdd: return "好調増加量追加";
        default: return "バフ";
    }
}

bool buff_is_percent(int kind) {
    return kind != kMotGainAdd && kind != kConcGainAdd && kind != kEnthAdd && kind != kActiveBan && kind != kGoodGainAdd;
}

// 何ターン目まで続くか。fresh(このターンに付いた)ものは、このターンの終了時には減らない
std::string turns_text(const State& s, int turns, bool fresh) {
    if (turns < 0) return "試験の最後まで";
    int last = s.turn + turns - (fresh ? 0 : 1);
    return "ターン" + std::to_string(last) + "まで(このターンを含めてあと" + std::to_string(last - s.turn + 1) + "ターン)";
}

std::string cond_text(const Cond& c) {
    std::string v = std::to_string(c.value);
    switch (c.kind) {
        case CondKind::AttrIs: return c.value == 1 ? "ボーカルターンのみ" : c.value == 2 ? "ダンスターンのみ" : "ビジュアルターンのみ";
        case CondKind::GoodGe: return "好調" + v + "ターン以上";
        case CondKind::GiGe: return "好印象" + v + "以上";
        case CondKind::GiLe: return "好印象" + v + "以下";
        case CondKind::ConcLe: return "集中" + v + "以下";
        case CondKind::MotGe: return "やる気" + v + "以上";
        case CondKind::GenkiGe: return "元気" + v + "以上";
        case CondKind::GenkiEq: return "元気が" + v;
        case CondKind::ConcGe: return "集中" + v + "以上";
        case CondKind::StanceStrong: return "強気のとき";
        case CondKind::StanceConserve: return "温存のとき";
        case CondKind::StanceFull: return "全力のとき";
        case CondKind::RemainingLe: return "残り" + v + "ターン以内";
        case CondKind::HandNamedGe: return "手札に" + c.name;
        default: return "条件あり";
    }
}

std::string action_summary(const Action& a) {
    switch (a.kind) {
        case ActionKind::Param: return "パラメータ+" + std::to_string(a.arg(0));
        case ActionKind::ParamPct: {
            static const char* stat[] = {"", "好調", "好印象", "元気", "やる気", "体力", "累計全力値", "消費した元気"};
            int k = a.arg(0);
            return std::string(k >= 1 && k <= 7 ? stat[k] : "?") + "の" + std::to_string(a.arg(1)) + "%分パラメータ上昇";
        }
        case ActionKind::Genki: return "元気+" + std::to_string(a.arg(0));
        case ActionKind::Gi: return "好印象+" + std::to_string(a.arg(0));
        case ActionKind::Mot: return "やる気+" + std::to_string(a.arg(0));
        case ActionKind::Draw: return "スキルカードを" + std::to_string(a.arg(0, 1)) + "枚引く";
        case ActionKind::GenkiFromConsumed: return "消費した元気の" + std::to_string(a.arg(0)) + "%分元気増加";
        case ActionKind::MoveTop: return "カードを山札の一番上に移動";
        case ActionKind::Buff: return std::string(buff_name(a.arg(0))) + "+" + std::to_string(a.arg(1)) + (buff_is_percent(a.arg(0)) ? "%" : "");
        case ActionKind::Mod: return "カードの値を増加";
        case ActionKind::ReuseSelf: return "自身を再使用";
        default: return "";
    }
}

}  // namespace

std::vector<EffectStatus> active_effects(const State& s) {
    std::vector<EffectStatus> out;
    // 1. 以降〜(トリガー)・Pアイテム・ドリンクの持続効果
    for (const ActiveTrigger& t : s.triggers) {
        if (t.spec.scope == Scope::Growth || t.spec.scope == Scope::Move) continue;
        if (t.spec.count >= 0 && t.fired >= t.spec.count) continue;
        std::string what;
        for (const Effect& e : t.effects) {
            std::string a = action_summary(e.action);
            if (!a.empty()) what += (what.empty() ? "" : "・") + a;
        }
        std::string d = event_name(t.spec.event);
        if (t.spec.every > 1) {
            int left = t.spec.every - t.counter % t.spec.every;
            if (t.spec.event == Event::TurnEnd) {
                d = std::to_string(t.spec.every) + "ターンごとのターン終了時・あと" + std::to_string(left) + "回のターン終了で発動";
            } else if (t.spec.event == Event::TurnStart) {
                d = std::to_string(t.spec.every) + "ターンごとのターン開始時・あと" + std::to_string(left) + "回のターン開始で発動";
            } else {
                d = std::string(event_name(t.spec.event)) + "の" + std::to_string(t.spec.every) + "回ごと・あと" +
                    std::to_string(left) + "回で発動";
            }
        }
        for (const Cond& c : t.spec.conds) d += "・" + cond_text(c);
        if (t.spec.count >= 0) d += "・残り" + std::to_string(t.spec.count - t.fired) + "回";
        if (t.spec.per_turn >= 0) d += "・このターンあと" + std::to_string(std::max(0, t.spec.per_turn - t.fired_this_turn)) + "回";
        if (t.turns_left >= 0) d += "・" + turns_text(s, t.turns_left, t.fresh);
        out.push_back({t.label + (what.empty() ? "" : ": " + what), d});
    }
    // 2. 予約された効果(次のターン、Nターン後)
    for (const Scheduled& sc : s.scheduled) {
        std::string when = sc.timing == Timing::FinalEnd ? "最終ターンの終了時"
                           : sc.timing == Timing::DelayEnd ? std::to_string(sc.turns_left - 1) + "ターン後の終了時"
                                                           : std::to_string(sc.turns_left) + "ターン後の開始時";
        if (sc.timing == Timing::Delay && sc.turns_left == 1) when = "次のターンの開始時";
        if (sc.timing == Timing::DelayEnd && sc.turns_left == 1) when = "このターンの終了時";
        std::string a = action_summary(sc.effect.action);
        out.push_back({sc.label + (a.empty() ? "" : ": " + a), "予約・" + when});
    }
    // 3. バフ
    for (const Buff& b : s.buffs) {
        out.push_back({std::string(buff_name(b.kind)) + (b.kind == kActiveBan ? "" : "+" + std::to_string(b.value) + (buff_is_percent(b.kind) ? "%" : "")),
                       turns_text(s, b.turns, b.fresh)});
    }
    // 4. そのほかの状態
    auto plain = [&](const char* name, int turns) {
        if (turns > 0) out.push_back({name, turns_text(s, turns, false)});
    };
    plain("消費体力減少", s.cost_down_turns);
    plain("消費体力増加", s.cost_up_turns);
    plain("元気増加無効", s.genki_block_turns);
    plain("指針固定", s.stance_lock_turns);
    if (s.cost_cut > 0) out.push_back({"消費体力削減" + std::to_string(s.cost_cut), "試験の最後まで"});
    if (s.zero_cost_next > 0) out.push_back({"次に使うスキルカードの消費体力0", "残り" + std::to_string(s.zero_cost_next) + "回"});
    if (s.double_next > 0) {
        out.push_back({std::string("次に使う") + (s.double_next_active_only ? "アクティブ" : "") + "スキルカードをもう1回発動",
                       "残り" + std::to_string(s.double_next) + "回" +
                           (s.double_next_turns > 0 ? "・" + turns_text(s, s.double_next_turns, false) : "")});
    }
    if (s.extra_turns > 0) out.push_back({"ターン追加", "+" + std::to_string(s.extra_turns) + "ターン"});
    if (s.enthusiasm > 0) out.push_back({"熱意" + std::to_string(s.enthusiasm), "このターンのみ"});
    return out;
}

int current_bonus_percent(const State& s) {
    if (s.turn_trend.empty() || s.exam.trend_bonus.empty()) return s.exam.score_bonus_percent;
    int idx = s.turn - 1;
    // 「ターン追加」で増えたターンは流行1として扱う(要確認)
    int trend = idx >= 0 && idx < static_cast<int>(s.turn_trend.size()) ? s.turn_trend[idx] : 0;
    return trend < static_cast<int>(s.exam.trend_bonus.size()) ? s.exam.trend_bonus[trend] : s.exam.score_bonus_percent;
}

std::string turn_attr_name(const State& s, int turn) {
    if (s.turn_trend.empty()) return "";
    int idx = turn - 1;
    int trend = idx >= 0 && idx < static_cast<int>(s.turn_trend.size()) ? s.turn_trend[idx] : 0;
    return trend < static_cast<int>(s.exam.trend_attr.size()) ? s.exam.trend_attr[trend] : "";
}

long long rating_points(const State& s) { return 1LL * s.score * s.exam.rating_percent / 100; }

int last_turn(const State& s) { return s.exam.max_turn + s.extra_turns; }

bool is_end(const State& s) { return s.turn > last_turn(s); }

void step_inner(State& s, const PlayerAction& a, Rng& rng);

void step(State& s, const PlayerAction& a, Rng& rng) {
    if (s.logging) {
        std::string t = std::to_string(s.turn);
        if (a.type == PlayerAction::Type::UseDrink) s.history.push_back("drink," + t + "," + s.drinks[a.uid]->name + ",");
        else if (a.type == PlayerAction::Type::Rest) s.history.push_back("rest," + t + ",,");
        else s.history.push_back("use," + t + "," + s.cards[a.uid].display_name() + ",");
    }
    step_inner(s, a, rng);
    if (s.logging) s.history.push_back("check," + std::to_string(s.turn) + "," + snapshot_text(s) + ",");
}

void step_inner(State& s, const PlayerAction& a, Rng& rng) {
    if (a.type == PlayerAction::Type::UseDrink) {
        use_drink(s, a.uid, rng);  // ドリンクはターンを終わらせない
        return;
    }
    if (a.type == PlayerAction::Type::Rest) {
        rest(s, rng);
        s.uses_left = 0;
    } else {
        use_card(s, a.uid, rng);
    }
    if (s.uses_left > 0 && !s.hand.empty()) return;  // まだ使える(スキルカード使用数追加があったとき)

    end_turn(s, rng);
    if (!is_end(s)) start_turn(s, rng);
}

std::string check_invariants(const State& s) {
    std::vector<int> seen(s.cards.size(), 0);
    for (const auto* zone : {&s.deck, &s.hand, &s.discard, &s.exile, &s.hold}) {
        for (int uid : *zone) {
            if (uid < 0 || uid >= static_cast<int>(s.cards.size())) return "範囲外の uid " + std::to_string(uid);
            ++seen[uid];
        }
    }
    for (size_t i = 0; i < seen.size(); ++i) {
        if (seen[i] != 1) {
            return s.cards[i].display_name() + " が " + std::to_string(seen[i]) + " か所にあります";
        }
    }
    if (s.hp < 0) return "体力がマイナスです";
    if (s.genki < 0) return "元気がマイナスです";
    if (static_cast<int>(s.hand.size()) > kHandLimit + 5) return "手札が多すぎます";
    return "";
}

namespace {

std::string normalize_name(const std::string& in) {
    std::string s = in;
    auto erase_all = [&](const std::string& x) {
        for (size_t p; (p = s.find(x)) != std::string::npos;) s.erase(p, x.size());
    };
    auto replace_all = [&](const std::string& x, const std::string& y) {
        for (size_t p = 0; (p = s.find(x, p)) != std::string::npos; p += y.size()) s.replace(p, x.size(), y);
    };
    erase_all("[C]");
    erase_all("+");
    erase_all("＋");
    erase_all(" ");
    erase_all("　");
    replace_all("！", "!");
    replace_all("？", "?");
    return s;
}

}  // namespace

bool same_card_name(const std::string& a, const std::string& b) { return normalize_name(a) == normalize_name(b); }

std::string snapshot_text(const State& s) {
    return "スコア=" + std::to_string(s.score) + ";体力=" + std::to_string(s.hp) + ";元気=" + std::to_string(s.genki) +
           ";やる気=" + std::to_string(s.motivation) + ";好印象=" + std::to_string(s.good_impression) +
           ";好調=" + std::to_string(s.good_condition) + ";集中=" + std::to_string(s.concentration) +
           ";全力値=" + std::to_string(s.full_power) + ";手札=" + std::to_string(s.hand.size()) +
           ";山札=" + std::to_string(s.deck.size()) + ";捨て札=" + std::to_string(s.discard.size());
}

std::string history_csv(const State& s) {
    std::string out = "type,turn,value,note\n";
    // ターンの属性(流行)の並び
    if (!s.turn_trend.empty()) {
        out += "attrs,,";
        for (int t = 1; t <= static_cast<int>(s.turn_trend.size()); ++t) out += (t > 1 ? "/" : "") + turn_attr_name(s, t);
        out += ",各ターンの属性\n";
    }
    for (const std::string& h : s.history) out += h + "\n";
    return out;
}
