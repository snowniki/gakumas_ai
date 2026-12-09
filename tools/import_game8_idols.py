"""game8「キャラ一覧とプロフィール」(保存した HTML)から data/p_idols.csv に全Pアイドルを入れる。

使い方: python tools/import_game8_idols.py "raw/【学マス】キャラ一覧とプロフィール【学園アイドルマスター】｜ゲームエイト.html"

- 今ある行(所持アイドルの体力・特訓・才能開花など)はそのまま残し、プラン・効果・レア・入手方法を足す
- 新しいPアイドルは owned=no で足す(体力などは空)
- 固有カードは data/cards.csv の source_detail(【衣装】名前)から探す。2枚あれば ; でつなぐ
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
SUB = {"好調": "good_condition", "集中": "concentration", "好印象": "good_impression", "やる気": "motivation",
       "強気": "strong", "全力": "full_power", "温存": "conserve"}


def norm(x):
    x = unicodedata.normalize("NFKC", x)
    x = x.replace("゚∀゚", "").replace("ﾟ∀ﾟ", "")
    return re.sub(r"[\s♪・.…~〜～!?、♡()\[\]【】]", "", x)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    s = BeautifulSoup(open(sys.argv[1], encoding="utf-8"), "lxml")
    table = next(t for t in s.find_all("table") if "入手方法" in t.find("tr").get_text())
    idols = {r["name"]: r["id"] for r in csv.DictReader(open(os.path.join(ROOT, "data/idols.csv"), encoding="utf-8-sig"))}
    idols.setdefault("氷渡香名江", "kanae")
    path = os.path.join(ROOT, "data/p_idols.csv")
    rows = list(csv.DictReader(open(path, encoding="utf-8-sig")))
    fields = list(rows[0].keys())
    for f in ["sub_plan", "obtain", "game8_eval"]:
        if f not in fields:
            fields.insert(fields.index("owned"), f)
    by_name = {norm(r["name"]): r for r in rows}
    cards = list(csv.DictReader(open(os.path.join(ROOT, "data/cards.csv"), encoding="utf-8-sig")))
    uniq = {}
    for c in cards:
        if c["source"] == "idol" and c["source_detail"]:
            uniq.setdefault(norm(c["source_detail"]), []).append(c)
    added, updated = [], 0
    used_ids = {r["id"] for r in rows}
    for tr in table.find_all("tr")[1:]:
        td = tr.find_all("td")
        if len(td) < 6 or not td[0].find("img"):
            continue
        alt = td[0].find("img")["alt"].replace("画像", "")
        m = re.match(r"^[［\[](.*)[］\]](.*)$", alt)
        if not m:
            continue
        title, chara = m.group(1), m.group(2)
        a = lambda c: (c.find("img")["alt"].replace("の画像", "") if c.find("img") else "")
        plan, sub, rar = PLAN.get(a(td[2]), ""), SUB.get(a(td[3]), a(td[3])), a(td[4])
        name = f"【{title}】{chara}"
        r = by_name.get(norm(name))
        if r is None:
            cid = idols.get(chara, "x")
            base = f"{cid}_" + re.sub(r"[^0-9A-Za-z]", "", unicodedata.normalize("NFKC", title)).lower()[:12]
            if base == f"{cid}_":
                base = f"{cid}_p"
            i, nid = 1, base
            while nid in used_ids:
                i += 1
                nid = f"{base}{i}"
            used_ids.add(nid)
            r = {k: "" for k in fields}
            r.update(id=nid, name=name, character=cid, owned="no", checked="no",
                     note="game8 のキャラ一覧から追加。体力・固有Pアイテムは未登録")
            rows.append(r)
            added.append(name)
        else:
            updated += 1
        r["rarity"] = rar or r.get("rarity", "")
        r["plan"] = plan or r.get("plan", "")
        r["sub_plan"] = sub
        r["obtain"] = td[5].get_text(strip=True)
        r["game8_eval"] = a(td[1])
        cs = uniq.get(norm(name), [])
        if cs and not r.get("unique_card"):
            r["unique_card"] = ";".join(c["id"] for c in cs)
            r["unique_card_name"] = ";".join(c["name"] for c in cs)
    o = io.StringIO()
    w = csv.DictWriter(o, fieldnames=fields, lineterminator="\n", extrasaction="ignore")
    w.writeheader()
    w.writerows(rows)
    open(path, "w", encoding="utf-8-sig").write(o.getvalue())
    print(f"Pアイドル: 更新 {updated} / 追加 {len(added)} / 合計 {len(rows)}")
    sense = [r for r in rows if r.get("plan") == "sense"]
    print(f"センス {len(sense)} 人。固有カードあり {sum(1 for r in sense if r.get('unique_card'))}、"
          f"固有Pアイテムあり {sum(1 for r in sense if r.get('unique_pitem'))}")


if __name__ == "__main__":
    main()
