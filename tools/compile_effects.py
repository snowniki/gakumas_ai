"""cards.csv の効果の文章を読み取り、シミュレーターが使う data/effects.csv を作る。

使い方(gakumas_ai フォルダで実行):
    python tools/compile_effects.py

出力:
    data/effects.csv   … 効果を部品に分けたもの(C++ が読み込む)
    data/variants.csv  … カスタマイズしたカードのコストと効果の文章
    docs/coverage.md   … 読み取れなかった文と、未対応のカードの一覧

カスタマイズ:
    data/customs.csv にカードごとのカスタマイズの内容を書く。
    デッキの csv の custom 列(例: "genki_param:2;start_in_hand")に書かれた組み合わせだけを、
    効果の文章を書き換えてから読み取り、effects.csv に variant 付きで出力する。
    「〜追加」は効果の最後に付け足す(customs.csv の順番で並ぶ)。

効果の文章は「・」で区切られた部品の並び。各部品を次の順に読み取る。
    1. 使用条件(「〜の場合使用可」)
    2. 外側の条件(「好調状態の場合」など。今その条件を満たすときだけ発動)
    3. トリガー(「以降アクティブスキルカード使用時」など。条件を満たすたびに発動し続ける)
    4. タイミング(「次のターン」「2ターン後」など。予約して後で発動)
    5. アクション(「パラメータ+9」など。実際に起きること)
トリガーやタイミングの直後に、前置きのない部品が続く場合は、同じトリガーの続きとして扱う。
"""
import csv
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
CARDS = os.path.join(ROOT, "data", "cards.csv")
OUT = os.path.join(ROOT, "data", "effects.csv")
REPORT = os.path.join(ROOT, "docs", "coverage.md")
CUSTOMS = os.path.join(ROOT, "data", "customs.csv")
VARIANTS = os.path.join(ROOT, "data", "variants.csv")
DRINKS = os.path.join(ROOT, "data", "drinks.csv")
PITEMS = os.path.join(ROOT, "data", "pitems.csv")
STAGES = os.path.join(ROOT, "data", "road_stages.csv")
ITEM_OUT = os.path.join(ROOT, "data", "item_effects.csv")
DATA = os.path.join(ROOT, "data")

N = r"(\d+)"
F = r"(\d+(?:\.\d+)?)"


class Unsupported(Exception):
    pass


def tenths(s):
    """'1.5' → 15"""
    return int(round(float(s) * 10))


def split_parts(text):
    """括弧の外の「・」で区切る"""
    parts, cur, depth = [], "", 0
    for ch in text:
        if ch in "(（":
            depth += 1
        elif ch in ")）":
            depth -= 1
        if ch == "・" and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    parts.append(cur)
    return [p for p in parts if p]


# ---------------------------------------------------------------- 条件
# (正規表現, 条件の名前を作る関数)
COND_PATTERNS = [
    (r"好調状態", lambda m: "good_ge:1"),
    (r"絶好調状態", lambda m: "perfect_ge:1"),
    (r"好調が" + N + r"ターン以上", lambda m: f"good_ge:{m[1]}"),
    (r"好調が" + N + r"ターン以下", lambda m: f"good_le:{m[1]}"),
    (r"絶好調が" + N + r"ターン以上", lambda m: f"perfect_ge:{m[1]}"),
    (r"集中が" + N + r"以上", lambda m: f"conc_ge:{m[1]}"),
    (r"集中が" + N + r"以下", lambda m: f"conc_le:{m[1]}"),
    (r"好印象が" + N + r"以上", lambda m: f"gi_ge:{m[1]}"),
    (r"好印象が" + N + r"以下", lambda m: f"gi_le:{m[1]}"),
    (r"やる気が" + N + r"以上", lambda m: f"mot_ge:{m[1]}"),
    (r"やる気が" + N + r"以下", lambda m: f"mot_le:{m[1]}"),
    (r"元気が" + N + r"以上", lambda m: f"genki_ge:{m[1]}"),
    (r"元気が" + N, lambda m: f"genki_eq:{m[1]}"),
    (r"体力が" + N + r"%以上", lambda m: f"hp_pct_ge:{m[1]}"),
    (r"体力が" + N + r"%以下", lambda m: f"hp_pct_le:{m[1]}"),
    (r"体力が" + N + r"%", lambda m: f"hp_pct_ge:{m[1]}"),
    (r"除外以外のトラブルカードが" + N + r"枚以上", lambda m: f"trouble_ge:{m[1]}"),
    (r"除外にあるスキルカードが" + N + r"枚以上", lambda m: f"exile_ge:{m[1]}"),
    (r"山札か捨札にあるスキルカードが" + N + r"枚以上", lambda m: f"deckdisc_ge:{m[1]}"),
    (r"強気" + N + r"段階目", lambda m: f"stance_strong2:{m[1]}"),
    (r"強気", lambda m: "stance_strong:0"),
    (r"温存", lambda m: "stance_conserve:0"),
    (r"全力", lambda m: "stance_full:0"),
    (r"非全力状態", lambda m: "not_full:0"),
    (r"非温存状態", lambda m: "not_conserve:0"),
    (r"非強気状態", lambda m: "not_strong:0"),
    (r"いずれかの指針", lambda m: "stance_any:0"),
    (r"全力値が" + N + r"以上", lambda m: f"fp_ge:{m[1]}"),
    (r"全力値が" + N + r"以下", lambda m: f"fp_le:{m[1]}"),
    (r"(?:このレッスン中|この試験・ステージ中)の累計全力値が" + N + r"以上", lambda m: f"tfp_ge:{m[1]}"),
    (r"指針を変更した回数が" + N + r"回以上", lambda m: f"change_ge:{m[1]}"),
    (r"温存になった回数が" + N + r"回以上", lambda m: f"conserve_cnt_ge:{m[1]}"),
    (r"強気になった回数が" + N + r"回以上", lambda m: f"strong_cnt_ge:{m[1]}"),
    (r"全力になった回数が" + N + r"回以上", lambda m: f"full_cnt_ge:{m[1]}"),
    (N + r"ターン目以降", lambda m: f"turn_ge:{m[1]}"),
    (r"最終ターン", lambda m: "final_turn:0"),
    (r"直前にアクティブスキルカードを使用していた", lambda m: "last_active:0"),
    (r"直前にメンタルスキルカードを使用していた", lambda m: "last_mental:0"),
    (r"ボーカルターン", lambda m: "attr_is:1"),
    (r"ダンスターン", lambda m: "attr_is:2"),
    (r"ビジュアルターン", lambda m: "attr_is:3"),
    (r"残り" + N + r"ターン以内", lambda m: f"remaining_le:{m[1]}"),
    (r"レッスンCLEAR率\d+%以下\(試験ではスコア" + N + r"以下の場合使用可\)", lambda m: f"score_le:{m[1]}"),
    (r"レッスンCLEAR率\d+%以下", lambda m: "score_le:1000"),
]


def match_cond(s):
    """s 全体が1つの条件なら、その条件の文字列を返す"""
    for pat, fn in COND_PATTERNS:
        m = re.fullmatch(pat, s)
        if m:
            return fn(m)
    return None


def peel_conds(s):
    """先頭の「〜の場合」をはがせるだけはがす。(条件のリスト, 残り) を返す"""
    conds = []
    while True:
        best = None
        for m in re.finditer(r"の場合|(?<=いた)場合", s):
            head = s[: m.start()]
            c = match_cond(head)
            if c:
                best = (c, s[m.end():])
                break
        if not best:
            return conds, s
        conds.append(best[0])
        s = best[1]


# ---------------------------------------------------------------- トリガー
# 「以降」のあとに続くイベント。(正規表現, イベント名, 絞り込み)
EVENTS = [
    (r"ターン開始時に?", "turn_start", "any"),
    (r"ターン開始後に?", "turn_start", "any"),
    (r"ターン終了時に?", "turn_end", "any"),
    (r"アクティブスキルカード使用時に?", "use_pre", "active"),
    (r"メンタルスキルカード使用時に?", "use_pre", "mental"),
    (r"スキルカード使用時に?", "use_pre", "any"),
    (r"アクティブスキルカード使用後に?", "use_post", "active"),
    (r"メンタルスキルカード使用後に?", "use_post", "mental"),
    (r"スキルカード使用後に?", "use_post", "any"),
    (r"元気効果のスキルカード使用後に?", "use_post", "tag_genki"),
    (r"好印象効果のスキルカード使用後に?", "use_post", "tag_gi"),
    (r"強気効果のスキルカード使用時に?", "use_pre", "tag_strong"),
    (r"強気効果のスキルカード使用後に?", "use_post", "tag_strong"),
    (r"全力効果のスキルカード使用時に?", "use_pre", "tag_full"),
    (r"直接効果で好印象が増加後に?", "gi_gain", "any"),
    (r"直接効果でやる気が増加後に?", "mot_gain", "any"),
    (r"直接効果で全力値が増加後に?", "fp_gain", "any"),
    (r"スキルカードが除外に移動した時", "exile", "any"),
    (r"スキルカードのコストで体力が減少した時", "hp_cost", "any"),
    (r"スキルカードコストで体力減少時", "hp_cost", "any"),
    (r"全力を解除後に?", "full_release", "any"),
    (r"全力になった時", "full_enter", "any"),
    (r"ターンスキップ時に?", "rest", "any"),
    (r"レッスン開始時に?", "turn_start", "any"),  # P アイテム。1ターン目の開始時として扱う(回数1回)
]
EVERY_EVENTS = [
    (N + r"ターンごとのターン終了時に?", "turn_end", "any"),
    (r"スキルカード使用後" + N + r"回ごとに", "use_post", "any"),
    (r"アクティブスキルカード使用後" + N + r"回ごとに", "use_post", "active"),
    (r"スキルカードを" + N + r"回使用するごとに", "use_post", "any"),
    (r"アクティブスキルカードを" + N + r"回使用するごとに", "use_post", "active"),
    (r"元気効果のスキルカードを" + N + r"回使用するごとに", "use_post", "tag_genki"),
    (r"メンタルスキルカードを" + N + r"回使用するごとに", "use_post", "mental"),
    (r"アクティブスキルカードを" + N + r"回使用するごとに", "use_post", "active"),
]
THRESHOLD_EVENTS = [
    (r"直接効果で集中が" + N + r"以上増加後に?", "conc_gain"),
    (r"直接効果で元気が" + N + r"以上増加後に?", "genki_gain"),
    (r"直接効果で好調が" + N + r"以上増加後に?", "good_gain"),
]


def parse_trigger(s):
    """s は「以降」で始まる。(トリガーの辞書, 残り) を返す"""
    s = s[len("以降"):]
    trig = new_trigger("")
    m = re.match(N + r"回まで", s)
    if m:
        trig["count"] = int(m[1])
        s = s[m.end():]
    m = re.match(N + r"ターンの間", s)
    if m:
        trig["turns"] = int(m[1])
        s = s[m.end():]
    # 残りNターン以内のターン終了時
    m = re.match(r"残り" + N + r"ターン以内の(?=ターン(?:終了|開始)[時後])", s)
    if m:
        trig["conds"].append(f"remaining_le:{m[1]}")
        s = s[m.end():]
    # イベントの前に条件があることもある(以降好調が20ターン以下の場合スキルカード使用後…)
    pre, s = peel_conds(s)
    trig["conds"] += pre
    for pat, ev, flt in EVERY_EVENTS:
        m = re.match(pat, s)
        if m:
            trig.update(event=ev, filter=flt, every=int(m[1]))
            s = s[m.end():]
            break
    else:
        for pat, ev in THRESHOLD_EVENTS:
            m = re.match(pat, s)
            if m:
                trig.update(event=ev, threshold=int(m[1]))
                s = s[m.end():]
                break
        else:
            m = re.match(r"直接効果で強気" + N + r"段階目になった時", s)
            if m:
                trig.update(event="stance_strong2")
                s = s[m.end():]
            else:
                for pat, ev, flt in EVENTS:
                    m = re.match(pat, s)
                    if m:
                        trig.update(event=ev, filter=flt)
                        s = s[m.end():]
                        break
                else:
                    # 「〇〇使用後」「〇〇使用時」(カード名の指定。P アイテムに多い)
                    m = re.match(r"(.+?)(?:の)?使用(後|時)に?", s)
                    if m and len(m[1]) <= 20 and not re.search(r"スキルカード$", m[1]):
                        trig.update(event="use_post" if m[2] == "後" else "use_pre", filter="named", name=m[1])
                        s = s[m.end():]
                    else:
                        raise Unsupported("トリガー: 以降" + s)
    post, s = peel_conds(s)
    trig["conds"] += post
    return trig, s


# ---------------------------------------------------------------- タイミング
def parse_timing(s):
    m = re.match(r"次のターンのターン終了時", s)
    if m:
        return ("delay_end", 1), s[m.end():]
    m = re.match(N + r"ターン後のターン終了時", s)
    if m:
        return ("delay_end", int(m[1])), s[m.end():]
    m = re.match(r"最終ターンのターン終了時", s)
    if m:
        return ("final_end", 0), s[m.end():]
    m = re.match(r"次のターン", s)
    if m:
        return ("delay", 1), s[m.end():]
    m = re.match(N + r"ターン後", s)
    if m:
        return ("delay", int(m[1])), s[m.end():]
    return ("now", 0), s


# ---------------------------------------------------------------- アクション
STAT_CODES = {
    "好調": 1, "好印象": 2, "元気": 3, "やる気": 4, "体力": 5, "累積全力値": 6, "累計全力値": 6,
    "レッスン中に消費した元気": 7, "集中": 8, "絶好調": 9,
}
MOD_TARGETS = {
    "すべてのスキルカード": "all", "アクティブスキルカード": "active", "メンタルスキルカード": "mental",
    "手札": "hand", "保留にあるスキルカード": "hold", "強気効果のスキルカード": "strong_cards",
    "全力効果のスキルカード": "full_cards", "全力効果のアクティブスキルカード": "full_active",
}
MOD_FIELDS = {
    "パラメータ値": "param", "元気値": "genki", "好印象値": "gi", "パラメータ上昇回数": "hits",
    "コスト値": "cost", "体力消費コスト値": "hp_cost", "全力値コスト値": "fp_cost",
}


def parse_param_mods(inner):
    """パラメータ+N(…) の括弧の中。[回数, 集中倍率, 好調倍率, 熱意倍率, 全力値%, 使用枚数ごと]"""
    times, conc, good, enth, tfp, per_used = 1, 10, 10, 10, 0, 0
    if inner:
        for mod in inner.split("・"):
            m = re.fullmatch(N + r"回", mod)
            if m:
                times = int(m[1]); continue
            m = re.fullmatch(r"集中効果を" + F + r"倍適用", mod)
            if m:
                conc = tenths(m[1]); continue
            m = re.fullmatch(r"好調効果を" + F + r"倍適用", mod)
            if m:
                good = tenths(m[1]); continue
            m = re.fullmatch(r"熱意効果を" + F + r"倍適用", mod)
            if m:
                enth = tenths(m[1]); continue
            m = re.fullmatch(r"(?:累計|累積|このレッスン中に増加した)全力値の" + N + r"%分パラメータ上昇量増加", mod)
            if m:
                tfp = int(m[1]); continue
            m = re.fullmatch(r"レッスン中に使用したスキルカード1枚につきパラメータ上昇量\+" + N, mod)
            if m:
                per_used = int(m[1]); continue
            raise Unsupported("パラメータの補正: " + mod)
    return [times, conc, good, enth, tfp, per_used]


def parse_action(s, ctx):
    """1つのアクションを (名前, [整数の引数], 文字列) にする"""
    def A(name, *args, text=""):
        return (name, list(args), text)

    if s == "(効果なし)":
        return A("none")
    m = re.fullmatch(r"パラメータ\+" + N + r"(?:\((.*)\))?", s)
    if m:
        return A("param", int(m[1]), *parse_param_mods(m[2]))
    m = re.fullmatch(r"(好調|好印象|元気|やる気|体力|累積全力値|累計全力値|レッスン中に消費した元気)の" + N + r"%分パラメータ上昇", s)
    if m:
        return A("param_pct", STAT_CODES[m[1]], int(m[2]), 0)
    m = re.fullmatch(r"元気の" + N + r"%分パラメータ上昇させ元気を0にする", s)
    if m:
        return A("param_pct", 3, int(m[1]), 1)
    m = re.fullmatch(r"好調の" + N + r"%分パラメータを上昇させ好調を0にする", s)
    if m:
        return A("param_pct", 1, int(m[1]), 1)
    m = re.fullmatch(r"元気を半分にして減少前の元気の" + N + r"%分パラメータ上昇", s)
    if m:
        return A("param_pct", 3, int(m[1]), 2)
    m = re.fullmatch(r"元気\+" + N + r"(?:\((.*)\))?", s)
    if m:
        mot, per_used = 10, 0
        if m[2]:
            mm = re.fullmatch(r"やる気効果を" + F + r"倍適用", m[2])
            mu = re.fullmatch(r"レッスン中に使用したスキルカード1枚ごとに元気増加量\+" + N, m[2])
            if mm:
                mot = tenths(mm[1])
            elif mu:
                per_used = int(mu[1])
            else:
                raise Unsupported("元気の補正: " + m[2])
        return A("genki", int(m[1]), mot, per_used)
    m = re.fullmatch(r"固定元気\+" + N, s)
    if m:
        return A("genki_fixed", int(m[1]))
    simple = [
        (r"好調" + N + r"ターン", "good"), (r"絶好調" + N + r"ターン", "perfect"), (r"集中\+" + N, "conc"),
        (r"好印象\+" + N, "gi"), (r"やる気\+" + N, "mot"), (r"全力値\+" + N, "fp"), (r"体力回復" + N, "heal"),
        (r"最大体力の" + N + r"%分体力回復", "heal_pct"), (r"最大体力の" + N + r"%分体力消費", "hp_lose_pct"),
        (r"好調減少" + N, "good_dec"), (r"絶好調減少" + N, "perfect_dec"), (r"(?:集中消費|集中減少)" + N, "conc_dec"), (r"好調の" + N + r"%分集中増加", "conc_from_good"),
        (r"レッスン中に消費した好印象の" + N + r"%分好印象増加", "gi_from_consumed"),
        (r"レッスン中に消費した元気の" + N + r"%分元気増加", "genki_from_consumed"),
        (r"スキルカード使用数追加\+" + N, "uses"), (r"ターン追加\+" + N, "extra_turn"),
        (r"消費体力減少" + N + r"ターン", "cost_down"), (r"消費体力増加" + N + r"ターン", "cost_up"),
        (r"消費体力削減" + N, "cost_cut"), (r"元気増加無効" + N + r"ターン", "genki_block"),
        (r"低下状態無効" + N + r"回", "debuff_guard"), (r"低下状態回復" + N, "none"),
        (r"指針固定" + N + r"ターン", "stance_lock"), (r"熱意追加\+" + N, "enth"),
    ]
    for pat, name in simple:
        m = re.fullmatch(pat, s)
        if m:
            return A(name, int(m[1]))
    m = re.fullmatch(r"(集中|好印象|やる気)" + F + r"倍", s)
    if m:
        return A("mult", STAT_CODES[m[1]], tenths(m[2]))
    m = re.fullmatch(r"山札か捨札にあるスキルカード" + N + r"枚ごとに好印象\+" + N, s)
    if m:
        return A("gi_per_deckdisc", int(m[1]), int(m[2]))
    if s == "スキルカードを引く":
        return A("draw", 1)
    m = re.fullmatch(r"スキルカードを" + N + r"枚引く", s)
    if m:
        return A("draw", int(m[1]))
    if s == "手札をすべてレッスン中強化":
        return A("enhance_hand")
    if s == "手札をすべて入れ替える":
        return A("reroll_hand")
    m = re.fullmatch(r"次に使用したスキルカードの消費体力を0にする\(" + N + r"回\)", s)
    if m:
        return A("zero_cost_next", int(m[1]))
    m = re.fullmatch(r"次に使用する(アクティブ)?スキルカードの効果をもう1回発動\(" + N + r"回(?:・" + N + r"ターン)?\)", s)
    if m:
        return A("double_next", int(m[2]), 1 if m[1] else 0, int(m[3]) if m[3] else -1)
    # バフ(値とターン数)
    m = re.fullmatch(r"熱意追加\+" + N + r"\(" + N + r"ターン\)", s)
    if m:
        return A("buff", BUFFS["enth_add"], int(m[1]), int(m[2]))
    m = re.fullmatch(r"(パラメータ上昇量増加|好印象強化|好印象増加量増加|やる気増加量増加|集中増加量増加|好調増加量増加|"
                     r"集中強化|熱意増加|全力値増加量増加|全力強化)\+?" + N + r"%(?:\(" + N + r"ターン\))?", s)
    if m:
        return A("buff", BUFFS[m[1]], int(m[2]), int(m[3]) if m[3] else -1)
    m = re.fullmatch(r"(やる気増加量追加|集中増加量追加|集中増加量増加|好調増加量追加)\+" + N + r"\(" + N + r"ターン\)", s)
    if m:
        key = "集中増加量追加" if m[1] == "集中増加量増加" else m[1]
        return A("buff", BUFFS[key], int(m[2]), int(m[3]))
    m = re.fullmatch(r"アクティブスキルカード使用不可\(" + N + r"ターン\)", s)
    if m:
        return A("buff", BUFFS["active_ban"], 1, int(m[1]))
    # 指針
    stances = {"強気に変更": 1, "温存に変更": 3, "のんびりに変更": 5}
    if s in stances:
        return A("stance", stances[s])
    m = re.fullmatch(r"(強気|温存)" + N + r"段階目に変更", s)
    if m:
        return A("stance", (1 if m[1] == "強気" else 3) + (1 if m[2] == "2" else 0) * 10)
    # カードの移動・生成
    if s == "眠気を山札のランダムな位置に生成":
        return A("generate", 0, text="眠気")
    if s == "山札か捨札のランダムな眠気を除外に移動":
        return A("exile_sleepy")
    if s == "ランダムな強化済みスキルカードを手札に生成":
        return A("generate_random_plus")
    m = re.fullmatch(r"山札か捨札のランダムなSSRスキルカード" + N + r"枚を山札の一番上に移動", s)
    if m:
        return A("move_top", int(m[1]), 1)
    if s == "山札か捨札のランダムなアクティブスキルカードを山札の一番上に移動":
        return A("move_top", 1, 2)
    m = re.fullmatch(r"ランダムな山札か捨札にあるメンタルスキルカード" + N + r"枚を山札の一番上に移動", s)
    if m:
        return A("move_top", int(m[1]), 3)
    m = re.fullmatch(r"山札か捨札にあるスキルカードを" + N + r"枚まで選択し山札の一番上に移動", s)
    if m:
        return A("move_top", int(m[1]), 4)
    m = re.fullmatch(r"ランダムな手札にある(アクティブ|メンタル)?スキルカード(?:\((SSR|SR|R)\))?1枚をコストを消費せず使用", s)
    if m:
        return A("play_from_hand", {None: 0, "アクティブ": 1, "メンタル": 2}[m[1]], {None: 0, "SSR": 1, "SR": 2, "R": 3}[m[2]])
    if s == "除外以外のスキルカードを1枚選択しコストを消費して使用":
        return A("play_chosen")
    m = re.fullmatch(r"体力消費" + N, s)
    if m:
        return A("hp_lose", int(m[1]))
    if s == "山札か捨札にあるアイドル固有スキルカード1枚を手札に移動":
        return A("move_idol_hand")
    if s in ("手札を全てレッスン中強化", "手札をすべてレッスン中強化"):
        return A("upgrade_hand")
    if s in ("手札を1枚まで選択し山札の一番下に複製", "手札を1枚まで選択し、山札の一番下に複製"):
        return A("copy_hand_bottom")
    if s == "山札か捨札にあるスキルカードを選択し手札に移動":
        return A("choose_to_hand")
    if s == "ランダムな強化済みSSRスキルカードを手札に生成":
        return A("generate_random_plus", 1)
    m = re.fullmatch(r"(.+)を山札の一番上に移動", s)
    if m:
        return A("move_named_top", text=m[1])
    m = re.fullmatch(r"(.+)を山札の一番上に生成", s)
    if m:
        return A("generate", 1, text=m[1])
    m = re.fullmatch(r"山札か捨札の(.+?)(\+?)を" + N + r"枚手札に移動", s)
    if m:
        return A("move_named_hand", int(m[3]), text=m[1])
    if s == "手札を選択し保留に移動":
        return A("hold_choose", 0, 1)
    m = re.fullmatch(r"(山札か捨札|山札)にあるスキルカードを(?:" + N + r"枚(?:まで)?)?選択し保留に移動", s)
    if m:
        return A("hold_choose", 1 if m[1] == "山札か捨札" else 2, int(m[2]) if m[2] else 1)
    if s == "自身を保留に移動":
        return A("self_hold")
    if s == "保留にあるスキルカードを手札に移動":
        return A("hold_to_hand")
    if s == "保留にあるスキルカードをコストを消費せず使用":
        return A("hold_use_free")
    m = re.fullmatch(r"手札のランダムなRスキルカード" + N + r"枚をコストを消費せず使用", s)
    if m:
        return A("use_random_r_free", int(m[1]))
    if s == "レッスン開始時手札に入る":
        return A("start_in_hand")
    # カードの補正(「アクティブスキルカードのパラメータ値増加+13」など)
    m = re.fullmatch(r"(?:(.+?)の)?(パラメータ値|元気値|好印象値|パラメータ上昇回数|体力消費コスト値|全力値コスト値|コスト値)(増加|減少)"
                     r"([+-])" + N, s)
    if m:
        target = m[1]
        if target is None:
            target = ctx.get("mod_target")
            if target is None:
                raise Unsupported("対象のないカード補正: " + s)
        ctx["mod_target"] = target
        value = int(m[5]) * (-1 if m[3] == "減少" else 1)
        field = MOD_FIELDS_CODE[MOD_FIELDS[m[2]]]
        if target in ("自身", "このスキルカード"):
            return A("mod", MOD_TARGETS_CODE["self"], field, value)
        if target in MOD_TARGETS:
            return A("mod", MOD_TARGETS_CODE[MOD_TARGETS[target]], field, value)
        name = target.strip("「」")
        return A("mod", MOD_TARGETS_CODE["named"], field, value, text=name)
    raise Unsupported("アクション: " + s)


BUFFS = {
    "パラメータ上昇量増加": 1, "好印象強化": 2, "好印象増加量増加": 3, "やる気増加量増加": 4, "やる気増加量追加": 5,
    "集中増加量増加": 6, "集中増加量追加": 7, "好調増加量増加": 8, "集中強化": 9, "熱意増加": 10,
    "全力値増加量増加": 11, "全力強化": 12, "active_ban": 13, "enth_add": 14, "好調増加量追加": 15,
}
MOD_TARGETS_CODE = {"all": 0, "active": 1, "mental": 2, "hand": 3, "hold": 4, "strong_cards": 5, "full_cards": 6,
                    "full_active": 7, "self": 8, "named": 9}
MOD_FIELDS_CODE = {"param": 0, "genki": 1, "gi": 2, "hits": 3, "cost": 4, "hp_cost": 5, "fp_cost": 6}

UNSUPPORTED_PREFIXES = ["プライド", "条件付きで"]


def new_trigger(event, scope="card", flt="any", count=-1, turns=-1, every=1, threshold=0, conds=None, per_turn=-1, name=""):
    return {"event": event, "scope": scope, "filter": flt, "count": count, "turns": turns, "every": every,
            "threshold": threshold, "conds": conds or [], "per_turn": per_turn, "name": name}


# [成長] … カード1枚ごとに、試験の最初から有効なトリガー。自身の値を増やす
GROWTH_EVENTS = [
    (r"直接効果で指針を" + N + r"回変更するたび", lambda m: new_trigger("stance_change", "growth", every=int(m[1]))),
    (r"(?:直接効果で)?指針を変更するたび", lambda m: new_trigger("stance_change", "growth")),
    (r"直接効果で強気になった時", lambda m: new_trigger("strong_enter", "growth")),
    (r"直接効果で温存になった時", lambda m: new_trigger("conserve_enter", "growth")),
    (r"全力になった時", lambda m: new_trigger("full_enter", "growth")),
    (r"自身使用後に全力の場合", lambda m: new_trigger("self_used", "growth", conds=["stance_full:0"])),
    (r"強気効果のスキルカード使用後に", lambda m: new_trigger("use_post", "growth", flt="tag_strong")),
]

# 再演: … カードを使ったあとに有効になり、条件を満たすと自身の効果をもう一度発動する
REUSE_EVENTS = [
    (N + r"ターンごとに", lambda m: new_trigger("turn_start", "reuse", every=int(m[1]))),
    (r"スキルカード使用後に手札に(.+?)が" + N + r"枚以上ある場合", lambda m: new_trigger("use_post", "reuse", conds=[f"hand_named_ge:{m[2]}"], name=m[1])),
    (r"直接効果でやる気が" + N + r"回増加した時に", lambda m: new_trigger("mot_gain", "reuse", every=int(m[1]))),
    (r"直接効果で好印象が" + N + r"回増加した時に", lambda m: new_trigger("gi_gain", "reuse", every=int(m[1]))),
    (r"最終ターンのターン開始後に", lambda m: new_trigger("turn_start", "reuse", conds=["final_turn:0"])),
    (r"残り" + N + r"ターン以内のターン終了時に", lambda m: new_trigger("turn_end", "reuse", conds=[f"remaining_le:{m[1]}"])),
    (r"全力の場合ターン内にスキルカードを" + N + r"回使用するごとに", lambda m: new_trigger("use_post", "reuse", every=int(m[1]), conds=["stance_full:0"])),
    (r"(.+?)の使用後に", lambda m: new_trigger("use_post", "reuse", flt="named", name=m[1])),
]

# [移動時効果] … カード1枚ごとに、試験の最初から有効なトリガー
MOVE_EVENTS = [
    (r"手札に移動した時", lambda m: new_trigger("self_to_hand", "move")),
    (r"保留に移動した時", lambda m: new_trigger("self_to_hold", "move")),
]


def match_event_table(table, s):
    for pat, fn in table:
        m = re.match(pat, s)
        if m:
            return fn(m), s[m.end():]
    return None, s


def strip_count(s):
    """末尾の「(N回まで)」「(レッスン中N回)」をはがす"""
    m = re.search(r"\((?:" + N + r"回まで|レッスン中" + N + r"回)\)$", s)
    if m:
        return s[: m.start()], int(m[1] or m[2])
    return s, None


# ---------------------------------------------------------------- 1枚分
def compile_text(text):
    """効果の文章 → 効果の行のリスト。読み取れなければ Unsupported"""
    rows = []
    ctx = {}
    current = None  # 続きの部品が属するトリガー/タイミング
    for group, part in enumerate(split_parts(text)):
        if part.startswith(APPEND_MARK):
            part = part[len(APPEND_MARK):]
            current = None  # カスタマイズで付け足した部品は独立した効果
        for pre in UNSUPPORTED_PREFIXES:
            if part.startswith(pre):
                raise Unsupported("未対応の仕組み: " + part)
        if part.startswith("[成長]") or part.startswith("[移動時効果]") or part.startswith("再演:"):
            if part.startswith("再演:"):
                body = part[len("再演:"):]
                trig, body = match_event_table(REUSE_EVENTS, body)
                if trig:
                    extra, body = peel_conds(body)
                    trig["conds"] += extra
                m = re.fullmatch(r"自身を再使用\(" + N + r"回まで・ターン内" + N + r"回まで\)", body)
                if not trig or not m:
                    raise Unsupported("再演: " + part)
                trig["count"], trig["per_turn"] = int(m[1]), int(m[2])
                action = ("reuse_self", [], "")
            else:
                is_growth = part.startswith("[成長]")
                body = part[len("[成長]"):] if is_growth else part[len("[移動時効果]"):]
                trig, body = match_event_table(GROWTH_EVENTS if is_growth else MOVE_EVENTS, body)
                if not trig:
                    raise Unsupported("トリガー: " + part)
                body, count = strip_count(body)
                if count:
                    trig["count"] = count
                ctx["mod_target"] = "自身"
                action = parse_action(body, ctx)
            rows.append(dict(group=group, trigger=trig, cond=[], timing=("now", 0), action=action))
            current = (trig, ("now", 0), [], group)
            continue
        if part.endswith("使用可") and part.endswith("の場合使用可"):
            c = match_cond(part[: -len("の場合使用可")])
            if not c:
                raise Unsupported("使用条件: " + part)
            rows.append(dict(group=group, trigger=None, cond=[c], timing=("now", 0), action=("use_condition", [], "")))
            continue
        if part.startswith("レッスンCLEAR率"):
            mm = re.search(r"スコア" + N + r"以下", part)
            c = f"score_le:{mm[1]}" if mm else "score_le:1000"
            if not c:
                raise Unsupported("使用条件: " + part)
            rows.append(dict(group=group, trigger=None, cond=[c], timing=("now", 0), action=("use_condition", [], "")))
            continue

        conds, rest = peel_conds(part)
        trigger = None
        if rest.startswith("以降"):
            trigger, rest = parse_trigger(rest)
        timing, rest = parse_timing(rest)
        if trigger is None and timing == ("now", 0) and not conds and current is not None:
            # 前置きのない部品は、直前のトリガー/タイミングの続き
            trigger, timing, conds, g = current
            if trigger is not None and trigger.get("scope") == "growth":
                rest, count = strip_count(rest)
                if count:
                    trigger["count"] = count
            action = parse_action(rest, ctx)
            rows.append(dict(group=g, trigger=trigger, cond=conds, timing=timing, action=action))
            continue
        action = parse_action(rest, ctx)
        rows.append(dict(group=group, trigger=trigger, cond=conds, timing=timing, action=action))
        current = (trigger, timing, conds, group) if (trigger is not None) else None
    return rows


APPEND_MARK = "[追加]"


def parse_custom(spec):
    """"genki_param:2;start_in_hand" → [("genki_param", 2), ("start_in_hand", 1)](名前順に並べる)"""
    out = []
    for item in spec.split(";"):
        item = item.strip()
        if not item:
            continue
        key, _, stage = item.partition(":")
        out.append((key.strip(), int(stage) if stage else 1))
    return sorted(out)


def variant_name(parsed):
    return ";".join(f"{k}:{n}" for k, n in parsed)


def apply_customs(card, plus, parsed, customs, with_once=False):
    """カスタマイズした版のコストと効果の文章を返す(with_once=True なら「レッスン中1回」の上書きも返す)

    customs.csv の op:
      replace: find(文字そのまま)か find_re(正規表現)の最初の1か所を text に置き換える
      append:  効果の最後に text を足す
      cost:    コストを text にする
      once:    「レッスン中1回」を text(yes/no)にする
    """
    cost_type = card["cost_type_plus" if plus == "yes" else "cost_type"]
    cost = card["cost_plus" if plus == "yes" else "cost"]
    text = card["effect_plus" if plus == "yes" else "effect"]
    once = ""
    wanted = dict(parsed)
    found = set()
    appends = []
    for c in customs:  # customs.csv の順番で適用する
        if c["id"] != card["id"] or c["key"] not in wanted or int(c["stage"]) != wanted[c["key"]]:
            continue
        found.add(c["key"])
        if c["op"] == "replace":
            pat = c.get("find_re") or ""
            if pat:
                new, n = re.subn(pat, c["text"], text, count=1)
                if n == 0:
                    raise Unsupported(f"customs.csv: {card['name']} の効果に {pat} がありません")
                text = new
            else:
                if c["find"] not in text:
                    raise Unsupported(f"customs.csv: {card['name']} の効果に「{c['find']}」がありません")
                text = text.replace(c["find"], c["text"], 1)
        elif c["op"] == "set":
            # find_re があれば置き換え、無ければ足す
            new, n = re.subn(c["find_re"], c["text"], text, count=1)
            if n:
                text = new
            else:
                appends.append(c["text"])
        elif c["op"] == "append":
            appends.append(c["text"])
        elif c["op"] == "cost":
            cost = c["text"]
        elif c["op"] == "once":
            once = c["text"]
        else:
            raise Unsupported(f"customs.csv: 知らない op です: {c['op']}")
    missing = set(wanted) - found
    if missing:
        raise SystemExit(f"customs.csv に {card['name']} のカスタマイズ {', '.join(sorted(missing))} がありません")
    if appends:
        # 付け足した部品は、直前のトリガーの続きにしないよう印を付ける
        text = "・".join([text] + [APPEND_MARK + a for a in appends])
    if with_once:
        return cost_type, cost, text, once
    return cost_type, cost, text


def deck_variants(cards_by_id):
    """data/deck_*.csv の custom 列から、作る必要のある (id, plus, variant) を集める"""
    need = set()
    for name in sorted(os.listdir(DATA)):
        if not (name.startswith("deck_") and name.endswith(".csv")):
            continue
        with open(os.path.join(DATA, name), encoding="utf-8-sig") as f:
            for r in csv.DictReader(f):
                spec = (r.get("custom") or "").strip()
                if not spec:
                    continue
                if r["id"] not in cards_by_id:
                    raise SystemExit(f"{name}: id {r['id']} が cards.csv にありません")
                need.add((r["id"], r.get("plus", "no").strip() or "no", variant_name(parse_custom(spec))))
    return sorted(need)


def to_rows(card, plus, variant, rows):
    out = []
    for order, r in enumerate(rows, 1):
        t = r["trigger"]
        name, args, s = r["action"]
        out.append({
            "id": card["id"], "name": card["name"], "plus": plus, "variant": variant, "order": order,
            "group": r["group"],
            "scope": t["scope"] if t else "",
            "trigger": t["event"] if t else "",
            "filter": t["filter"] if t else "",
            "t_count": t["count"] if t else "",
            "t_turns": t["turns"] if t else "",
            "t_every": t["every"] if t else "",
            "t_threshold": t["threshold"] if t else "",
            "t_cond": ";".join(t["conds"]) if t else "",
            "t_per_turn": t["per_turn"] if t else "",
            "t_name": t["name"] if t else "",
            "cond": ";".join(r["cond"]),
            "timing": r["timing"][0], "timing_n": r["timing"][1],
            "action": name, "args": " ".join(map(str, args)), "text": s,
        })
    return out


def compile_pitem(item):
    """Pアイテム: 「トリガー・条件・回数」と「本文」を、本文の全行がトリガーに属する形にする"""
    trig, rest = parse_trigger("以降" + item["trigger"])
    if rest:
        raise Unsupported("トリガーの後ろが読めません: " + rest)
    for c in filter(None, item["condition"].split(";")):
        code = match_cond(c)
        if not code:
            raise Unsupported("条件: " + c)
        trig["conds"].append(code)
    if item["limit"]:
        trig["count"] = int(item["limit"])
    trig["scope"] = "item"
    rows = compile_text(item["effect"])
    for r in rows:
        if r["trigger"] is not None:
            raise Unsupported("本文の中のトリガーには未対応")
        r["trigger"] = trig
        r["group"] = 0
    return rows


def compile_items():
    """drinks.csv と pitems.csv から item_effects.csv を作る。読めなかったものを返す"""
    out, failures = [], []
    with open(DRINKS, encoding="utf-8-sig") as f:
        drinks = list(csv.DictReader(f))
    with open(PITEMS, encoding="utf-8-sig") as f:
        pitems = list(csv.DictReader(f))
    for d in drinks:
        try:
            out += to_rows(d, "no", "", compile_text(d["effect"]))
        except Unsupported as e:
            failures.append((d["id"], d["name"], "", str(e)))
    for it in pitems:
        if it.get("exam", "yes") == "no":
            continue  # プロデュース中だけの効果(試験では使わない)
        try:
            out += to_rows(it, it["plus"], "", compile_pitem(it))
        except Unsupported as e:
            failures.append((it["id"], it["name"], it["plus"], str(e)))
    # アイドルへの道の応援・トラブル: 条件はすべての行の外側の条件にする(そのターンの開始時に確かめる)
    stages = []
    if os.path.exists(STAGES):
        with open(STAGES, encoding="utf-8-sig") as f:
            stages = list(csv.DictReader(f))
    for st in stages:
        item = {"id": st["id"], "name": f"{st['stage']} {st['turn']}ターン目"}
        try:
            conds = []
            for c in filter(None, st["condition"].split(";")):
                code = match_cond(c)
                if not code:
                    raise Unsupported("条件: " + c)
                conds.append(code)
            rows = compile_text(st["effect"])
            for r in rows:
                r["cond"] = conds + r["cond"]
            out += to_rows(item, "no", "", rows)
        except Unsupported as e:
            failures.append((st["id"], item["name"], "", str(e)))
    fields = ["id", "name", "plus", "variant", "order", "group", "scope", "trigger", "filter", "t_count", "t_turns",
              "t_every", "t_threshold", "t_cond", "t_per_turn", "t_name", "cond", "timing", "timing_n", "action",
              "args", "text"]
    with open(ITEM_OUT, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields, lineterminator="\n")
        w.writeheader()
        w.writerows(out)
    return len(drinks), len(pitems) + len(stages), failures


def main():
    with open(CARDS, encoding="utf-8-sig") as f:
        cards = list(csv.DictReader(f))

    out_rows = []
    failures = []  # (card, 版, 理由)
    supported = {}
    for c in cards:
        for plus, col, cost_col in (("no", "effect", "cost"), ("yes", "effect_plus", "cost_plus")):
            text = c[col]
            if not c[cost_col]:
                continue  # この版は存在しない
            try:
                rows = compile_text(text)
            except Unsupported as e:
                failures.append((c, plus, str(e)))
                supported[(c["id"], plus)] = False
                continue
            supported[(c["id"], plus)] = True
            out_rows += to_rows(c, plus, "", rows)

    # カスタマイズした版
    with open(CUSTOMS, encoding="utf-8-sig") as f:
        customs = list(csv.DictReader(f))
    cards_by_id = {c["id"]: c for c in cards}
    variant_rows = []
    for card_id, plus, variant in deck_variants(cards_by_id):
        card = cards_by_id[card_id]
        try:
            cost_type, cost, text, once = apply_customs(card, plus, parse_custom(variant), customs, with_once=True)
            rows = compile_text(text)
        except Unsupported as e:
            raise SystemExit(f"カスタマイズした {card['name']} の効果を読み取れません: {e}")
        out_rows += to_rows(card, plus, variant, rows)
        variant_rows.append({"id": card_id, "name": card["name"], "plus": plus, "variant": variant,
                             "cost_type": cost_type, "cost": cost, "once_per_lesson": once,
                             "effect": text.replace(APPEND_MARK, "")})
    with open(VARIANTS, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["id", "name", "plus", "variant", "cost_type", "cost", "once_per_lesson", "effect"],
                           lineterminator="\n")
        w.writeheader()
        w.writerows(variant_rows)

    fields = ["id", "name", "plus", "variant", "order", "group", "scope", "trigger", "filter", "t_count", "t_turns", "t_every",
              "t_threshold", "t_cond", "t_per_turn", "t_name", "cond", "timing", "timing_n", "action", "args", "text"]
    with open(OUT, "w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields, lineterminator="\n")
        w.writeheader()
        w.writerows(out_rows)

    # 対応状況のレポート
    total = len(supported)
    ok = sum(supported.values())
    by_plan = {}
    for c in cards:
        for plus, cost_col in (("no", "cost"), ("yes", "cost_plus")):
            if (c["id"], plus) in supported:
                p = by_plan.setdefault(c["plan"], [0, 0])
                p[1] += 1
                p[0] += supported[(c["id"], plus)]
    lines = ["# 効果の対応状況", "",
             "`python tools/compile_effects.py` が自動で作るファイル。手で編集しない。", "",
             f"対応しているカード(無印と+を別々に数える): {ok} / {total}", "",
             "| プラン | 対応 | 全体 |", "|---|---|---|"]
    for plan in ("free", "sense", "logic", "anomaly"):
        if plan in by_plan:
            lines.append(f"| {plan} | {by_plan[plan][0]} | {by_plan[plan][1]} |")
    lines += ["", "## 未対応のカード", "", "| id | カード | 版 | 理由 |", "|---|---|---|---|"]
    for c, plus, reason in failures:
        lines.append(f"| {c['id']} | {c['name']} | {'+' if plus == 'yes' else '無印'} | {reason.replace('|', '/')} |")
    with open(REPORT, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    print(f"対応 {ok} / {total}(詳細は docs/coverage.md)")
    print(f"カスタマイズした版: {len(variant_rows)} 種類(data/variants.csv)")
    nd, npi, item_failures = compile_items()
    print(f"Pドリンク {nd} 種、Pアイテムとステージ {npi} 行(data/item_effects.csv)。読めなかったもの {len(item_failures)}")
    for i, n, plus, reason in item_failures:
        print(f"  {i} {n}{'+' if plus == 'yes' else ''}: {reason}")
    for plan, (a, b) in by_plan.items():
        print(f"  {plan}: {a} / {b}")


if __name__ == "__main__":
    main()
