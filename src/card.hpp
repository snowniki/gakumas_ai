// カードの定義(試験中に変わらないデータ)
//   効果の行は tools/compile_effects.py が cards.csv の文章から作る(data/effects.csv)
#pragma once

#include <map>
#include <string>
#include <vector>

enum class CardType { Active, Mental, Trouble };

// コストの払い方
enum class CostType {
    Normal,            // 元気から払い、足りない分を体力から払う
    Hp,                // 元気を無視して体力から払う
    GoodCondition,     // 好調のターン数を消費する
    Concentration,     // 集中を消費する
    PerfectCondition,  // 絶好調のターン数を消費する
    Motivation,        // やる気を消費する
    GoodImpression,    // 好印象を消費する
    FullPower,         // 全力値を消費する
};

// ---------- 条件 ----------
enum class CondKind {
    GoodGe, GoodLe, PerfectGe, ConcGe, GiGe, MotGe, MotLe, ConcLe, GiLe, GenkiGe, GenkiEq,
    HpPctGe, HpPctLe, TroubleGe, ExileGe, DeckDiscGe,
    StanceStrong, StanceStrong2, StanceConserve, StanceFull, StanceAny, NotFull, NotConserve, NotStrong,
    FpGe, FpLe, TfpGe, ChangeGe, ConserveCntGe, StrongCntGe, FullCntGe,
    TurnGe, FinalTurn, RemainingLe, ScoreLe, HandNamedGe,
    AttrIs,  // そのターンの属性(1 Vo、2 Da、3 Vi)
    LastActive, LastMental,  // 直前に使ったスキルカードがアクティブ / メンタル
};

struct Cond {
    CondKind kind = CondKind::GoodGe;
    int value = 0;
    std::string name;  // HandNamedGe のときのカード名
};

// ---------- アクション(実際に起きること) ----------
enum class ActionKind {
    None, UseCondition, StartInHand,
    Param,            // args: 値, 回数, 集中倍率×10, 好調倍率×10, 熱意倍率×10, 累計全力値%, 使用枚数ごとの加算
    ParamPct,         // args: 基準(1好調 2好印象 3元気 4やる気 5体力 6累計全力値 7消費した元気), %, 後処理(0なし 1基準を0 2元気を半分)
    Genki,            // args: 値, やる気倍率×10, 使用枚数ごとの加算
    GenkiFixed, Good, Perfect, Conc, Gi, Mot, Fp, Heal, HealPct, HpLosePct,
    ConcDec, GoodDec, PerfectDec, ConcFromGood, GiFromConsumed, GenkiFromConsumed,
    Uses, ExtraTurn, CostDown, CostUp, CostCut, GenkiBlock, DebuffGuard, StanceLock, Enth,
    Mult,             // args: 対象(8集中 2好印象 4やる気), 倍率×10
    GiPerDeckDisc,    // args: 何枚ごとか, 値
    Draw, EnhanceHand, RerollHand,
    ZeroCostNext,     // args: 回数
    DoubleNext,       // args: 回数, アクティブだけか, ターン数(-1は無期限)
    Buff,             // args: 種類, 値, ターン数(-1は無期限)
    Stance,           // args: 1強気 11強気2段階目 3温存 13温存2段階目 5のんびり
    Generate,         // args: 位置(0山札のランダム 1山札の一番上), text: カード名
    ExileSleepy, GenerateRandomPlus,
    MoveTop,          // args: 枚数, 種類(1 SSR 2 アクティブ 3 メンタル)
    MoveNamedTop, MoveNamedHand,
    HoldChoose,       // args: 選ぶ場所(0手札 1山札か捨札 2山札), 枚数
    SelfHold, HoldToHand, HoldUseFree, UseRandomRFree,
    Mod,              // args: 対象, 項目, 値。text: 対象のカード名
    ReuseSelf,
    HpLose,           // 体力を直接減らす(ドリンクの「体力消費」)
    MoveIdolHand,     // 山札か捨札のアイドル固有カード1枚を手札に移動
    ChooseToHand,     // 山札か捨札のカードを選んで手札に移動(今は乱数で選ぶ)
    CopyHandBottom,   // 手札を1枚まで選び、山札の一番下に複製(今は乱数で選ぶ)
    UpgradeHand,      // 手札を全てレッスン中強化
    PlayFromHand,     // 手札のカードをコストを消費せず使用(args: タイプ 0=どれでも 1=アクティブ 2=メンタル, レア 0=どれでも 1=SSR 2=SR 3=R)
    PlayChosen,       // 除外以外のスキルカードを1枚選び、コストを消費して使用
};

struct Action {
    ActionKind kind = ActionKind::None;
    std::vector<int> args;
    std::string text;
    int arg(size_t i, int def = 0) const { return i < args.size() ? args[i] : def; }
};

// ---------- トリガー(「以降〜時」など) ----------
enum class Event {
    None, TurnStart, TurnEnd, UsePre, UsePost, GiGain, FpGain, ConcGain, GenkiGain, MotGain, GoodGain,
    Exile, HpCost, FullRelease, FullEnter, Rest, StanceStrong2, StanceChange, StrongEnter, ConserveEnter,
    SelfUsed, SelfToHand, SelfToHold,
};

// Card: カードを使ったときに登録される / Growth・Move: 試験の最初から有効 / Reuse: 使ったあとに有効になる再演
// Item: Pアイテム(試験の最初から有効)
enum class Scope { Card, Growth, Reuse, Move, Item };
enum class Filter { Any, Active, Mental, TagGenki, TagGi, TagStrong, TagFull, Named };

struct TriggerSpec {
    Event event = Event::None;
    Scope scope = Scope::Card;
    Filter filter = Filter::Any;
    int count = -1;      // 発動できる回数(-1は無制限)
    int turns = -1;      // 有効なターン数(-1は無制限)
    int every = 1;       // 何回ごとに発動するか
    int threshold = 0;   // ConcGain / GenkiGain のとき、この値以上増えたら
    int per_turn = -1;   // 1ターンに発動できる回数
    std::vector<Cond> conds;
    std::string name;    // Named のときのカード名
};

enum class Timing { Now, Delay, DelayEnd, FinalEnd };

// 効果の1行
struct Effect {
    int group = 0;             // 同じトリガーに属する行は同じ group
    bool has_trigger = false;
    TriggerSpec trigger;
    std::vector<Cond> conds;   // 発動する条件
    Timing timing = Timing::Now;
    int timing_n = 0;
    Action action;
};

// 無印版・+版それぞれの中身
struct CardVersion {
    bool exists = false;       // cards.csv にコストが書かれているか
    CostType cost_type = CostType::Normal;
    int cost = 0;
    std::string text;          // 表示用の効果の文章
    bool has_effects = false;  // effects.csv に効果があるか(読み取れなかったカードは false)
    bool start_in_hand = false;
    int once_override = -1;    // カスタマイズで「レッスン中1回」を変えたとき(0=制限なし、1=1回)。-1 はカードのまま
    std::vector<Cond> use_conditions;
    std::vector<Effect> effects;
    // 「元気効果のスキルカード」などの判定に使う印
    bool tag_genki = false, tag_gi = false, tag_strong = false, tag_full = false;
};

// カード1種類の定義
struct CardDef {
    std::string id;
    std::string name;
    std::string plan;
    std::string source;   // common / support / idol / trouble
    std::string rarity;
    CardType type = CardType::Active;
    bool once_per_lesson = false;
    bool no_duplicate = false;
    int priority = 0;     // 同じタイミングで発動するときの優先度(小さいほど先)。data/priority.csv から読む
    CardVersion base;
    CardVersion plus;
    // カスタマイズした版。キーは "yes|genki_param:2" のように「+か|カスタマイズ」(data/variants.csv から読む)
    std::map<std::string, CardVersion> variants;

    const CardVersion& version(bool is_plus) const { return is_plus ? plus : base; }
    const CardVersion& version(bool is_plus, const std::string& variant) const {
        if (!variant.empty()) {
            auto it = variants.find(std::string(is_plus ? "yes" : "no") + "|" + variant);
            if (it != variants.end()) return it->second;
        }
        return version(is_plus);
    }
};

// H.I.F 専用アビリティ(メモリーのカードに付く)。カードを使った後に発動する
enum class HifAbility {
    None,
    SleepyExile,  // 山札か捨て札の眠気を1枚除外に移動(1回)
    UsesDraw,     // スキルカード使用数追加+1・スキルカードを引く(1回)
    Uses,         // スキルカード使用数追加+1(2回)
};

// カード1枚ごとの補正(「パラメータ値増加」など)
struct CardMods {
    int param = 0, genki = 0, gi = 0, hits = 0, cost = 0, hp_cost = 0, fp_cost = 0;
};

// デッキの中のカード1枚
struct DeckCard {
    int uid = 0;
    std::string card_id;
    const CardDef* def = nullptr;
    bool plus = false;
    std::string variant;  // カスタマイズ(例 "genki_param:2")。なければ空
    HifAbility hif = HifAbility::None;
    int hif_left = 0;     // H.I.F アビリティがあと何回発動するか
    CardMods mods;

    const CardVersion& version() const { return def->version(plus, variant); }
    std::string display_name() const { return def->name + (plus ? "+" : "") + (variant.empty() ? "" : "[C]"); }
};

// Pドリンク・Pアイテム
struct ItemDef {
    std::string id;
    std::string name;
    std::string kind;  // drink / pitem
    std::string plan;
    CardVersion base;
    CardVersion plus;
    const CardVersion& version(bool is_plus) const { return is_plus && plus.has_effects ? plus : base; }
};

// 試験に持ち込むドリンクとPアイテム
struct Loadout {
    std::vector<const ItemDef*> drinks;
    std::vector<std::pair<const ItemDef*, bool>> pitems;  // (アイテム, +か)
};
