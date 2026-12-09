"""wikiwiki「スキルカード一覧」(保存した HTML)から data/cards.csv のコスト・タイプ・制限を埋める。

使い方(gakumas_ai フォルダで。import_game8.py の後に実行する):
    python tools/import_wiki_cards.py "raw/スキルカード一覧 - 学園アイドルマスターコンテスト Wiki_.html"

- 効果の文は game8 を正とする(import_game8.py で入れたもの)。この wiki からは次だけを取る
  - コスト(「消費N」= 元気コスト、「体力消費N」など)と強化後のコスト
  - タイプ(アクティブ/メンタル)・レッスン中1回・重複不可
  - レア(白=N・銀=R・金=SR・虹=SSR・LR)と解放 PLv
- 「レジェンドスキル」の表にあるカードは legend=yes にする(H.I.F では使えない)
- cards.csv に無いカードは wiki の効果で足す
"""
import csv
import io
import os
import re
import sys
import unicodedata

from bs4 import BeautifulSoup

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLAN = {"センス": "sense", "ロジック": "logic", "アノマリー": "anomaly", "フリー": "free", "トラブル": "free"}
COLOR = {"白": "N", "銀": "R", "金": "SR", "虹": "SSR", "LR": "LR"}
COST = [
    (r"^消費(\d+)$", "normal"), (r"^体力消費(\d+)$", "hp"), (r"^やる気消費(\d+)$", "motivation"),
    (r"^好調消費(\d+)ターン$", "good_condition"), (r"^絶好調消費(\d+)ターン$", "perfect_condition"),
    (r"^集中消費(\d+)$", "concentration"), (r"^好印象消費(\d+)$", "good_impression"),
    (r"^全力値?消費(\d+)$", "full_power"),
]


def key(name):
    x = unicodedata.normalize("NFKC", name)
    x = re.sub(r"[\s♪・.…~〜～!?、♡]", "", x)
    for a, b in [("光り", "光"), ("あの時", "あのとき"), ("私を支", "わたしを支"), ("きまぐれ", "気まぐれ")]:
        x = x.replace(a, b)
    return x


def cell_lines(cell):
    for br in cell.find_all("br"):
        br.replace_with("\n")
    return [x.strip() for x in cell.get_text("").split("\n") if x.strip()]


def cost_of(lines):
    if not lines:
        return None
    first = unicodedata.normalize("NFKC", lines[0])
    for pat, typ in COST:
        m = re.match(pat, first)
        if m:
            return typ, m.group(1)
    return None


def to_effect(lines):
    out = []
    for l in lines[1:]:
        x = unicodedata.normalize("NFKC", l).replace("、", "").replace("パラメーター", "パラメータ")
        out.append(x)
    return "・".join(out)


def read_wiki(path):
    s = BeautifulSoup(open(path, encoding="utf-8"), "lxml")
    out = []
    for t in s.find_all("table"):
        head = t.find("tr").get_text("|", strip=True)
        if "スキル名" not in head:
            continue
        legend = "強化効果" not in head
        for r in t.find_all("tr")[1:]:
            c = r.find_all(["td", "th"])
            if len(c) < 4:
                continue
            if legend:
                base, plus, lim, note = cell_lines(c[1]), [], c[2].get_text("/", strip=True), c[3].get_text("/", strip=True)
            else:
                base = cell_lines(c[1])
                plus = cell_lines(c[3]) if len(c) > 5 else []
                lim, note = c[4].get_text("/", strip=True), c[5].get_text("/", strip=True)
            parts = [x for x in c[0].get_text("\n", strip=True).split("\n") if x]
            out.append({"name": parts[0], "support": parts[1] if len(parts) > 1 else "", "base": base, "plus": plus, "legend": legend,
                        "limit": lim.replace(" ", "/").split("/"), "note": note.split("/")})
    return out


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    wiki = read_wiki(sys.argv[1])
    path = os.path.join(ROOT, "data/cards.csv")
    rows = list(csv.DictReader(open(path, encoding="utf-8-sig")))
    fields = list(rows[0].keys())
    if "legend" not in fields:
        fields.insert(fields.index("checked"), "legend")
    by = {key(r["name"]): r for r in rows}
    next_no = {}
    for r in rows:
        p, n = r["id"].rsplit("_", 1)
        next_no[p] = max(next_no.get(p, 0), int(n))
    filled, added, conflicts = 0, [], []
    for w in wiki:
        lim = set(w["limit"])
        plan = next((PLAN[x] for x in w["limit"] if x in PLAN), "free")
        typ = "active" if "アクティブ" in lim else ("mental" if "メンタル" in lim else "trouble")
        rar = COLOR.get(w["note"][0], "")
        unlock = next((x.replace("PLv初期", "初期") for x in w["note"] if x.startswith("PLv")), "")
        if unlock.startswith("PLv") and unlock != "PLv-":
            unlock = unlock
        c0, c1 = cost_of(w["base"]), cost_of(w["plus"])
        r = by.get(key(w["name"]))
        if r is None:
            next_no[plan] = next_no.get(plan, 0) + 1
            r = {k: "" for k in fields}
            r.update(id=f"{plan}_{next_no[plan]:03d}", name=w["name"], plan=plan, source="common",
                     effect=to_effect(w["base"]), effect_plus=to_effect(w["plus"]) if w["plus"] else "",
                     checked="no", note="wikiwiki から追加")
            rows.append(r)
            added.append(f"{r['id']} {w['name']}")
        else:
            filled += 1
            if c0 and r["cost"] and (r["cost_type"], r["cost"]) != c0:
                conflicts.append(f"{r['id']} {r['name']}: コスト {r['cost_type']} {r['cost']} → {c0[0]} {c0[1]}")
        r["type"] = typ
        r["once_per_lesson"] = "yes" if "レッスン中1回" in lim else "no"
        r["no_duplicate"] = "yes" if "重複不可" in lim else "no"
        if rar:
            r["rarity"] = rar
        if unlock:
            r["unlock"] = "-" if unlock == "PLv-" else unlock
        if c0:
            r["cost_type"], r["cost"] = c0
        if c1:
            r["cost_type_plus"], r["cost_plus"] = c1
        elif w["plus"] == [] and not w["legend"]:
            pass
        r["legend"] = "yes" if w["legend"] else "no"
        if "要確認" in r.get("checked", "") and r["note"].startswith("game8 から追加"):
            r["note"] = "game8 から追加。タイプ・制限・コストは wikiwiki"
            r["checked"] = "no"
    # game8 は強化後のコストの下がり方を「元気+1」と書くことがある。元気コストの差と同じなら消す
    for r in rows:
        m = re.match(r"^元気\+(\d+)・", r["effect_plus"])
        if (m and "元気+" not in r["effect"] and r["cost_type"] == r["cost_type_plus"] == "normal" and r["cost"]
                and r["cost_plus"] and int(r["cost"]) - int(r["cost_plus"]) == int(m.group(1))):
            r["effect_plus"] = r["effect_plus"][m.end():]
    for r in rows:
        r.setdefault("legend", "")
        if not r.get("legend"):
            r["legend"] = "no"
    o = io.StringIO()
    w = csv.DictWriter(o, fieldnames=fields, lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
    open(path, "w", encoding="utf-8-sig").write(o.getvalue())
    print(f"wiki {len(wiki)} 枚(うちレジェンド {sum(x['legend'] for x in wiki)})/ 埋めた {filled} / 足した {len(added)}")
    for a in added:
        print("  足した:", a)
    if conflicts:
        print(f"コストが変わったカード {len(conflicts)} 枚:")
        for c in conflicts:
            print("  " + c)


if __name__ == "__main__":
    main()
