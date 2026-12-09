"""wikiwiki「HIF/メモリーアビリティ」(保存した HTML)から data/hif_abilities.csv を作る。

使い方: python tools/import_hif_abilities.py "raw/HIF_メモリーアビリティ - 学園アイドルマスターコンテスト Wiki_.html"

- 見出しの(計N)より多く並んでいるカードは、後から足されたスイッチのカードとして入れない(今回は考えない)
"""
import csv
import io
import os
import re
import sys
import unicodedata

from bs4 import BeautifulSoup

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLAN = {"センス": "sense", "ロジック": "logic", "アノマリー": "anomaly"}
KIND = [("眠気を除外", "sleepy", 1), ("スキルカードを引く", "uses_draw", 1), ("以降2回まで", "uses", 2)]
TXT = {"sleepy": "試験ごとに、以降1回まで、{}使用後、ランダムな山札か捨札の眠気を除外に移動",
       "uses_draw": "試験ごとに、以降1回まで、{}使用後、スキルカード使用数追加+1・スキルカードを引く",
       "uses": "試験ごとに、以降2回まで、{}使用後、スキルカード使用数追加+1"}
ZEN = str.maketrans("０１２３４５６７８９", "0123456789")


def key(x):
    x = unicodedata.normalize("NFKC", x)
    return re.sub(r"[\s♪・.…~〜～!?、♡]", "", x).replace("きまぐれ", "気まぐれ")


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    s = BeautifulSoup(open(sys.argv[1], encoding="utf-8"), "lxml")
    txt = s.get_text("\n", strip=True)
    txt = txt[txt.find("HIF本戦で獲得できる"):txt.find("HIFアビリティ未実装スキル")]
    cards = {key(r["name"]): r for r in csv.DictReader(open(os.path.join(ROOT, "data/cards.csv"), encoding="utf-8-sig"))}
    plan = kind = None
    rows, skipped, missing = [], [], []
    for line in txt.split("\n"):
        m = re.match(r"^(センス|ロジック|アノマリー)[\uff08(]", line)
        if m:
            plan = PLAN[m.group(1)]
            continue
        if line.startswith("試験ごとに"):
            kind = next(k for k in KIND if k[0] in line)
            continue
        m = re.match(r"^[\uff08(]計(\d+)[\uff09)](.*)$", line.translate(ZEN))
        if not (m and plan and kind):
            continue
        n = int(m.group(1))
        names = [x for x in m.group(2).split("・") if x.strip()]
        for i, name in enumerate(names):
            if i >= n:
                skipped.append(f"{name}({plan})")
                continue
            c = cards.get(key(name))
            if c is None:
                missing.append(f"{name}({plan})")
            rows.append({"card_id": c["id"] if c else "", "name": name, "plan": plan,
                         "rarity": c["rarity"] if c else "", "once_per_lesson": c["once_per_lesson"] if c else "",
                         "ability": kind[1], "times": kind[2], "text": TXT[kind[1]].format(name),
                         "status": "確認済み", "source": "wikiwiki HIF/メモリーアビリティ"})
    o = io.StringIO()
    w = csv.DictWriter(o, fieldnames=list(rows[0].keys()), lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
    open(os.path.join(ROOT, "data/hif_abilities.csv"), "w", encoding="utf-8-sig").write(o.getvalue())
    by = {}
    for r in rows:
        by[r["plan"]] = by.get(r["plan"], 0) + 1
    print("HIF アビリティ:", by)
    if skipped:
        print("後から足されたカードとして入れなかった:", "、".join(skipped))
    if missing:
        print("cards.csv に無いカード:", "、".join(missing))


if __name__ == "__main__":
    main()
