// ゲームの状態と、状態を変える関数
#pragma once

#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "card.hpp"

// 山札の並べ替え方の表(シャッフルの調査で見つけたもの)。(何回目のシャッフルか, 枚数) → 並べ替え方
// 並べ替え方 perm は「k 枚目に引くのは、並べ替え前のリストの perm[k] 番目」。わかっている所まででよい
using ShuffleTable = std::map<std::pair<int, int>, std::vector<int>>;

// 1回のシャッフルの記録(調査用)
struct ShuffleRecord {
    int cycle = 0;              // 0 は試験開始時、1 からは捨て札を戻したとき
    std::vector<int> input;     // 並べ替える前のリスト(uid)。開始時はデッキの順、2回目からは捨て札に入った順
    std::vector<int> drawn;     // このあと引いたカード(uid)の順
    std::vector<int> inserted;  // 効果で山札の上に置かれたカード(並べ替えとは関係ないので調査から外す)
};

// 試験の設定
struct Exam {
    std::string name = "試験";
    int max_turn = 8;
    int max_hp = 30;
    int start_hp = 35;
    int score_bonus_percent = 100;  // スコアボーナス(%)。ターンごとの設定がないときに使う

    // ---- ターンごとのスコアボーナス(H.I.F など) ----
    // 流行1〜3 の属性名(例 Vo, Da, Vi)と、そのスコアボーナス(%)、ターン数
    std::vector<std::string> trend_attr;   // 空ならターンごとの設定なし
    std::vector<int> trend_bonus;
    std::vector<std::pair<int, int>> bonus_ranges;  // bonus_mode=random のとき、流行ごとのスコアボーナス%の幅(試験ごとに乱数で決める)
    std::string bonus_mode = "fixed";              // fixed(決めた値) / none(ボーナスなし=100%) / random(幅の中から乱数)
    std::vector<int> trend_turns;
    std::vector<int> turn_order;           // 流行の番号(1〜3)をターン順に。空なら乱数で並べる
    std::vector<int> first_turns;          // 乱数で並べるとき、最初のターンに固定する流行(例 1)
    std::vector<int> last_turns;           // 乱数で並べるとき、最後のターンに固定する流行(例 3,2,1)

    // ---- 試験開始時の効果 ----
    int start_genki = 0, start_motivation = 0, start_good_impression = 0;
    int start_good_condition = 0, start_concentration = 0, start_param_mod = 0;
    int start_sleepy = 0;                  // 山札に入れておく眠気の枚数
    int fill_deck_to = 0;                  // デッキがこの枚数より少なければ基本カードで埋める(H.I.F応援棒)
    std::vector<std::string> fill_card_ids;

    int rating_percent = 100;  // 獲得点の倍率(ラウンド1は120)。表示用
    std::shared_ptr<const ShuffleTable> shuffle_table;  // あれば、わかっている並べ替え方でシャッフルする
    // アイドルへの道の応援・トラブル: (何ターン目か, 中身)。そのターンの開始時(カードを引いた後)に発動する
    std::vector<std::pair<int, const ItemDef*>> stage_events;
};

// 指針(アノマリー)
enum class Stance { None, Strong1, Strong2, Conserve1, Conserve2, Relax, Full };

// バフの種類(compile_effects.py の BUFFS と同じ番号)
enum BuffKind {
    kParamUp = 1, kGiStrengthen = 2, kGiGainUp = 3, kMotGainUp = 4, kMotGainAdd = 5, kConcGainUp = 6,
    kConcGainAdd = 7, kGoodGainUp = 8, kConcStrength = 9, kEnthUp = 10, kFpGainUp = 11, kFullStrength = 12,
    kActiveBan = 13, kEnthAdd = 14, kGoodGainAdd = 15,
};

struct Buff {
    int kind = 0;
    int value = 0;
    int turns = -1;      // 残りターン数。-1 は試験の最後まで続く
    bool fresh = false;  // プレイヤーの操作中に付いたか(付いたターンの終了時には減らさない)
};

// 登録されたトリガー
struct ActiveTrigger {
    TriggerSpec spec;
    std::string label;            // ログに出す名前(カード名・Pアイテム名・ドリンク名)
    int seq = 0;                  // 付与された順番(同じタイミングで発動するものの順番に使う)
    int priority = 0;             // 優先度(小さいほど先。カードの priority)
    std::vector<Effect> effects;  // 発動したときに実行する行
    int source_uid = -1;          // どのカードが登録したか
    int fired = 0;                // 発動した回数
    int counter = 0;              // every のための数え上げ
    int fired_this_turn = 0;
    int turns_left = -1;
    bool fresh = false;
};

// 予約された効果(「次のターン」「2ターン後」など)
struct Scheduled {
    std::string label;
    int seq = 0;             // 付与された順番
    int priority = 0;        // 優先度(小さいほど先)
    bool from_item = false;  // Pアイテムから予約されたか
    int turns_left = 0;
    Timing timing = Timing::Delay;
    Effect effect;
    int source_uid = -1;
};

// ゲームの状態(変わるもの)
struct State {
    Exam exam;
    int turn = 1;
    int extra_turns = 0;   // 「ターン追加」で増えたターン数
    std::vector<int> turn_trend;  // 各ターンの流行の番号(0〜2)。空ならターンごとの設定なし
    int hp = 0;
    int genki = 0;
    int good_condition = 0;
    bool good_condition_fresh = false;
    int perfect_condition = 0;
    bool perfect_condition_fresh = false;
    int concentration = 0;
    int good_impression = 0;  // 好印象
    int motivation = 0;       // やる気
    int full_power = 0;       // 全力値
    int total_full_power = 0; // このレッスン中に増えた全力値の合計
    int enthusiasm = 0;       // 熱意(このターンだけ)
    Stance stance = Stance::None;
    int stance_changes = 0, strong_count = 0, conserve_count = 0, full_count = 0;
    int score = 0;
    int uses_left = 0;
    int cost_down_turns = 0, cost_up_turns = 0, cost_cut = 0;
    int genki_block_turns = 0, stance_lock_turns = 0;
    int zero_cost_next = 0;
    int double_next = 0, double_next_active_only = 0, double_next_turns = -1;
    int used_count = 0;        // このレッスン中に使ったスキルカードの枚数
    int consumed_genki = 0;    // このレッスン中に消費した元気
    int consumed_gi = 0;       // このレッスン中に消費した好印象
    std::vector<Buff> buffs;
    std::vector<ActiveTrigger> triggers;
    std::vector<Scheduled> scheduled;
    std::vector<DeckCard> cards;   // 全カード。cards[uid] がその uid のカード(生成されたカードも末尾に足す)
    std::vector<int> deck;         // 山札(先頭が次に引くカード)
    std::vector<int> hand;
    std::vector<int> discard;
    std::vector<int> exile;
    std::vector<int> hold;         // 保留
    std::vector<const ItemDef*> drinks;     // まだ使っていないPドリンク
    std::vector<std::string> pitem_names;   // 持ち込んだPアイテム(表示用)
    int next_seq = 0;                       // 効果に付ける通し番号
    int last_used_type = -1;                // 直前に使ったスキルカード(-1 なし、0 アクティブ、1 メンタル、2 トラブル)
    bool logging = false;                   // true にすると、起きたことを log に書く(ターミナル用)
    std::vector<std::string> log;
    // 再現モード用
    std::vector<std::string> forced_draws;  // 引くカードの名前(順番どおり)。空なら山札の一番上から引く
    size_t forced_pos = 0;
    std::vector<std::string> forced_picks;  // ランダムに選ぶ効果で選ぶものの名前(順番どおり)
    size_t forced_pick_pos = 0;
    std::vector<std::string> replay_errors; // 指定どおりにできなかったときのメッセージ
    std::vector<std::string> history;       // logging 中に記録した「引いた・使った・数値」(再現用の csv の行)
    int shuffle_count = 0;                  // シャッフルした回数
    std::vector<ShuffleRecord> shuffles;    // logging 中のシャッフルの記録
};

// プレイヤーの行動(カードを使う / 休む)
struct PlayerAction {
    enum class Type { UseCard, Rest, UseDrink };
    Type type = Type::Rest;
    int uid = -1;  // UseDrink のときは s.drinks の番号
    static PlayerAction use(int uid) { return {Type::UseCard, uid}; }
    static PlayerAction drink(int index) { return {Type::UseDrink, index}; }
    static PlayerAction rest() { return {Type::Rest, -1}; }
};

constexpr int kDrawPerTurn = 3;
constexpr int kHandLimit = 5;   // 手札の上限(要確認)
constexpr int kRestHeal = 2;
constexpr int kFullPowerNeed = 10;

using Rng = std::mt19937;

// 生成・ランダム生成で使うカードの一覧を登録する(init_state の前に1回呼ぶ)
void set_card_pool(const std::vector<const CardDef*>& pool);

State init_state(const std::vector<DeckCard>& cards, const Exam& exam, Rng& rng, const Loadout* loadout = nullptr);
// Pドリンク(s.drinks[index])を使えるか / 使う。ドリンクはスキルカードの使用数を消費しない
bool can_drink(const State& s, int index);
void use_drink(State& s, int index, Rng& rng);
void start_turn(State& s, Rng& rng);
void draw(State& s, int n, Rng& rng);
bool can_use(const State& s, int uid);
// カードの「〜の場合使用可」を満たしているか(コストは見ない)
bool use_conditions_ok(const State& s, int uid);
// 続いている効果の一覧(画面・ターミナル表示用)。name: 何の効果か、detail: 残りターン・残り回数など
struct EffectStatus {
    std::string name;
    std::string detail;
};
std::vector<EffectStatus> active_effects(const State& s);

// 再現モード: カード名の比較(「+」「[C]」「!」の全角半角などの違いは無視する)
bool same_card_name(const std::string& a, const std::string& b);
// 今の数値を「スコア=…;体力=…」の形にする(再現用の csv の check 行)
std::string snapshot_text(const State& s);
// logging 中に記録した内容を、再現用の csv にする
std::string history_csv(const State& s);

// トリガーのきっかけの名前(「ターン終了時」など)
const char* event_label(Event e);
// 今のターンのスコアボーナス(%)と属性名
int current_bonus_percent(const State& s);
std::string turn_attr_name(const State& s, int turn);
// 獲得点(ラウンド1のスコア × 1.2 など、切り捨て)
long long rating_points(const State& s);
std::vector<PlayerAction> legal_actions(const State& s);
int calc_param(const State& s, int value, int conc_rate10 = 10, int good_rate10 = 10, int enth_rate10 = 10, int extra = 0);
void use_card(State& s, int uid, Rng& rng);
void rest(State& s, Rng& rng);
void end_turn(State& s, Rng& rng);
int last_turn(const State& s);
bool is_end(const State& s);

// 行動を1つ実行する。ターンが終わったら次のターンを始める
void step(State& s, const PlayerAction& a, Rng& rng);

// 状態の整合性を確かめる(全カードがどこか1か所にだけあるか)。おかしければ理由を返す
std::string check_invariants(const State& s);
