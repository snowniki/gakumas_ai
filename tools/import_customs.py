"""wikiwiki「カスタマイズ早見表」(保存した HTML)から data/customs.csv を作る。

使い方(gakumas_ai フォルダで):
    python tools/import_customs.py "raw/カスタマイズ早見表 - 学園アイドルマスターコンテスト Wiki_.html"

customs.csv の1行 = 1枚のカードの1つの強化枠(A/B/C)の1つの段階(①②③)
    key      : 強化枠(a / b / c)。デッキ csv の custom 列には「a:2;c:1」のように書く
    label    : 強化枠の種類(バフ・パラメータ・元気・コスト など。wiki の表記)
    stage    : 段階(1〜3)
    op       : replace(find_re を text に置き換え)/ append(効果の最後に足す)/ cost(コストを text に)/ once(レッスン中1回を text に)
    cost_pp  : その段階にするのに使う P ポイント
    max      : そのカードの強化上限(段階の合計)
    status   : ok = 無印・+どちらでもシミュレーターが読める。それ以外は理由(探索では使わない)

表の値は「強化後の数値」として、効果の文の数値を置き換える(例: バフ 好印象5 → 好印象+N を 好印象+5 に)。
効果に無いものは足す(例: パラメータ 好印象60% → 好印象の60%分パラメータ上昇 を足す)。
"""
import csv
import io
import os
import re
import sys
import unicodedata

from bs4 import BeautifulSoup

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compile_effects import Unsupported, apply_customs, compile_text  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = ["固定元気", "元気", "やる気", "好印象", "絶好調", "好調", "集中", "全力値", "パラメータ"]
TURN_RES = {"好調", "絶好調"}


def key(name):
    x = unicodedata.normalize("NFKC", name)
    x = re.sub(r"[\s♪・.…~〜～!?、♡]", "", x).rstrip("+")
    for a, b in [("光り", "光"), ("あの時", "あのとき"), ("私を支", "わたしを支"), ("きまぐれ", "気まぐれ"), ("夏代", "夏夜")]:
        x = x.replace(a, b)
    return x


def res_pat(res):
    # 「好調」は「絶好調」の一部にもなるので、前に「絶」が無いことを確かめる。好調・絶好調は「好調3ターン」と書く
    lead = "(?<!絶)" if res == "好調" else "(?<!固定)" if res == "元気" else ""
    if res in TURN_RES:
        return lead + re.escape(res) + r"\d+ターン"
    return lead + re.escape(res) + r"\+\d+"


def res_text(res, n):
    return f"{res}{n}ターン" if res in TURN_RES else f"{res}+{n}"


RES_RE = "(" + "|".join(RES) + r")\+?(\d+)(ターン)?"


def convert(cat, val, text):
    """(op, find_re, new_text) を返す。わからなければ None"""
    v = unicodedata.normalize("NFKC", val).replace("、", "").replace(",", "").replace("×", "*").strip()
    v = re.sub(r"\((?:追加|[^()]*?\+[^()]*?|追加効果側も上昇)\)$", "", v).strip()  # 「(追加)」「(45+12)」などの注記
    v = re.sub(r"^.*→", "", v)                                                     # 「集中5→6」「好調3→好調5」
    v = re.sub(r"^(別枠|追加)", "", v)
    m = re.fullmatch(r"(元気|好印象|やる気|集中)追加(\d+)", v)
    if m:
        v = f"{m.group(1)}{m.group(2)}追加"
    m = re.fullmatch(r"消費(?:体力)?減少(?:追加)?\(?(\d+)\)?(ターン)?", v)
    if m:
        v = f"消費体力減少{m.group(1)}ターン"
    c = unicodedata.normalize("NFKC", cat)
    num = re.findall(r"\d+(?:\.\d+)?", v)
    if "制限" in v or "制限" in c:
        return ("once", "", "no")
    if c in ("コスト",) or "コスト" in c or "コスト" in v or v.startswith("直接体力消費") or re.match(r"^好調消費\d+ターン$", v):
        return ("cost", "", num[-1]) if num else None
    if "開始時手札" in v:
        return ("append", "", "レッスン開始時手札に入る")
    if "2段階目に変更" in v:
        base = v.replace("2段階目に変更", "に変更")
        if base in text:
            return ("replace", re.escape(base), v)
        return ("append", "", v)
    if "パラメータ上昇回数+1" in v:
        m = re.search(r"(パラメータ\+\d+)\((\d+)回\)", text)
        if m:
            return ("replace", r"(パラメータ\+\d+)\(\d+回\)", r"\g<1>(" + str(int(m.group(2)) + 1) + "回)")
        return ("replace", r"(パラメータ\+\d+)(?!\d|\()", r"\g<1>(2回)")
    if "条件変更" in c:
        if v.endswith("使用可"):
            return ("replace", r"[^・]*?の場合使用可", v)
        m = re.match(r"^(.+?)が\d+以上の場合$", v)
        if m:
            return ("replace", re.escape(m.group(1)) + r"が\d+以上の場合", v)
        return None
    # 数字だけ(パラメータ 15 / 元気 9)
    if re.fullmatch(r"\d+", v):
        res = "パラメータ" if "パラメータ" in c else "元気" if "元気" in c else None
        if not res:
            return None
        if "追加" in c:
            return ("append", "", f"{res}+{v}")
        return ("set", res_pat(res), f"{res}+{v}")
    # 「元気140%」「好印象60%」「160%」
    m = re.fullmatch(r"(元気|やる気|好印象|好調|集中|全力値|累積全力値)?の?(\d+(?:\.\d+)?)%", v)
    if m:
        res, n = m.group(1), m.group(2)
        if res:
            pat = re.escape(res) + r"の\d+(?:\.\d+)?%分"
            if re.search(pat, text):
                return ("replace", pat, f"{res}の{n}%分")
            if "パラメータ" in c:
                return ("append", "", f"{res}の{n}%分パラメータ上昇")
            return None
        if len(re.findall(r"\d+(?:\.\d+)?%", text)) == 1:
            return ("replace", r"\d+(?:\.\d+)?%", f"{n}%")
        if len(re.findall(r"の\d+(?:\.\d+)?%分", text)) >= 1:
            return ("replace", r"の\d+(?:\.\d+)?%分", f"の{n}%分")
        return None
    # 「好印象5」「好調4ターン」「元気+9」「好印象2追加」
    # 「パラメータ18*2」「18*2」
    m = re.fullmatch(r"(?:パラメータ\+?)?(\d+)\*(\d+)", v)
    if m:
        return ("replace", r"パラメータ\+\d+(?:\(\d+回\))?", f"パラメータ+{m.group(1)}({m.group(2)}回)")
    # 条件つき(「好調状態の場合、集中5」「パラメータ+16集中が6以上の場合、パラメータ+18」)→ 複数の置き換え
    if "場合" in v:
        segs = re.split(r"(?<=場合)", v)
        reps = []
        cond = ""
        for seg in segs:
            if seg.endswith("場合"):
                m0 = re.match("^" + RES_RE + "(.*場合)$", seg)
                if m0:
                    reps.append((m0.group(1), m0.group(2), ""))
                    cond = m0.group(4)
                else:
                    cond = seg
                continue
            m1 = re.fullmatch(RES_RE, seg)
            if not m1:
                return None
            reps.append((m1.group(1), m1.group(2), cond))
            cond = ""
        out = []
        for res, n, cnd in reps:
            if cnd:
                pat = re.escape(cnd.replace("、", "")) + res_pat(res)
                out.append(("replace", pat, cnd.replace("、", "") + res_text(res, n)))
            else:
                out.append(("replace", "(?<!場合)" + res_pat(res), res_text(res, n)))
        return ("multi", out)
    m = re.fullmatch(RES_RE + r"(追加)?", v)
    if m:
        res, n = m.group(1), m.group(2)
        new = res_text(res, n)
        if "追加" in c or m.group(4):
            return ("append", "", new)
        return ("set", res_pat(res), new)
    # 文のまま足すもの
    fixed = {
        "次のターン温存に変更": "次のターン温存に変更", "強気に変更": "強気に変更", "温存に変更": "温存に変更",
        "手札をすべてレッスン中強化": "手札を全てレッスン中強化",
    }
    if v in fixed:
        return ("append", "", fixed[v])
    if v in ("スキルカード使用数追加+1",):
        return ("append", "", v)
    m = re.fullmatch(r"消費体力減少(\d+)ターン", v)
    if m:
        return ("set", r"消費体力減少\d+ターン", v)
    m = re.fullmatch(r"好調(\d+)ターン", v)
    if m:
        return ("append", "", v)
    return None


def try_card(card, plus, group):
    has = card["cost_plus" if plus == "yes" else "cost"]
    if not has:
        return True
    try:
        _, _, text = apply_customs(card, plus, [(group[0]["key"], int(group[0]["stage"]))], group)
        compile_text(text)
        return True
    except (Unsupported, SystemExit) as e:
        return str(e)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    s = BeautifulSoup(open(sys.argv[1], encoding="utf-8"), "lxml")
    cards = list(csv.DictReader(open(os.path.join(ROOT, "data/cards.csv"), encoding="utf-8-sig")))
    by = {}
    for c in cards:
        by.setdefault(key(c["name"]), c)
    rows, missing, ng = [], [], 0
    for t in s.find_all("table"):
        if "強化枠A" not in t.find("tr").get_text():
            continue
        for tr in t.find_all("tr")[1:]:
            cell = [x.get_text("", strip=True) for x in tr.find_all(["td", "th"])]
            if len(cell) < 23 or not cell[0]:
                continue
            card = by.get(key(cell[0]))
            if card is None:
                missing.append(cell[0])
                continue
            text = card["effect_plus"] or card["effect"]
            for k in range(3):
                b = 2 + k * 7
                cat = cell[b]
                if not cat:
                    continue
                for j in range(3):
                    pp, val = cell[b + 1 + 2 * j], cell[b + 2 + 2 * j]
                    if not val:
                        continue
                    conv = convert(cat, val, text)
                    parts = conv[1] if conv and conv[0] == "multi" else [conv]
                    group = []
                    for part in parts:
                        group.append({"id": card["id"], "name": card["name"], "key": "abc"[k], "label": cat,
                                      "stage": str(j + 1), "op": part[0] if part else "", "find": "",
                                      "find_re": part[1] if part else "", "text": part[2] if part else "",
                                      "cost_pp": pp, "max": cell[1], "wiki": val, "status": "", "note": ""})
                    if not conv:
                        status = "未対応: 表の値をどう効果に当てはめるかわからない"
                    else:
                        errs = [r for r in (try_card(card, "no", group), try_card(card, "yes", group)) if r is not True]
                        status = "ok" if not errs else "未対応: " + errs[0][:80]
                    for g in group:
                        g["status"] = status
                    if status != "ok":
                        ng += 1
                    rows += group
    o = io.StringIO()
    w = csv.DictWriter(o, fieldnames=list(rows[0].keys()), lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
    open(os.path.join(ROOT, "data/customs.csv"), "w", encoding="utf-8-sig").write(o.getvalue())
    print(f"カスタマイズ: {len(rows)} 行({len({r['id'] for r in rows})} 枚)/ 使えない {ng} 行")
    if missing:
        print("cards.csv に無いカード:", "、".join(missing))


if __name__ == "__main__":
    main()
