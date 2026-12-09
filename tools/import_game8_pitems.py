"""game8「Pアイテム一覧」(保存した HTML)から data/pitems.csv に P アイテムを足す。

使い方: python tools/import_game8_pitems.py "raw/【学マス】Pアイテム一覧【学園アイドルマスター】｜ゲームエイト.html"

- game8 の一覧は1つの文(強化前)だけなので、plus=no の行として足す
- 文を「トリガー(〜時・〜後)」「条件(〜の場合)」「本文」「回数(レッスン内N回)」に分ける
- プロデュース中だけの効果(授業・相談・お出かけなど)は exam=no にする(試験では使わない)
- 今ある行(手で確かめた行・ステージの P アイテム)は残す。同じ名前があれば game8 の行は足さない
"""
import csv
import io
import os
import re
import sys
import unicodedata

from bs4 import BeautifulSoup

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compile_effects import parse_trigger, match_cond, Unsupported  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLAN = {"アノマリー": "anomaly", "ロジック": "logic", "センス": "sense", "フリー": "free"}
PRODUCE = ("授業", "相談", "お出かけ", "営業", "差し入れ", "プロデュース中", "Pポイント", "レッスン終了", "獲得時", "活動",
           "SPレッスン", "休む", "試験終了", "選抜", "Pドリンク獲得", "スキルカード獲得", "強化時", "削除時", "チェンジ")
ATTR = {"ボーカル": "ボーカルターン", "ダンス": "ダンスターン", "ビジュアル": "ビジュアルターン"}


def norm(x):
    x = unicodedata.normalize("NFKC", x)
    return x.replace("パラメーター", "パラメータ").replace("スキルカード使用回数", "スキルカード使用数").strip()


def split_item(lines):
    text = "、".join(norm(l) for l in lines if l.strip())
    limit = ""
    m = re.search(r"[\(]?(?:レッスン内|試験・ステージ内)(\d+)回[\)]?", text)
    if m:
        limit = m.group(1)
        text = (text[:m.start()] + text[m.end():]).strip("、 ")
    conds = []
    m = re.match(r"^【(.*?)】", text)
    if m:
        for a, t in ATTR.items():
            if a in m.group(1):
                conds.append(t)
        text = text[m.end():]
    text = text.strip("、・ ")
    parts = [p.strip("・ ") for p in re.split(r"[、]", text) if p.strip("・ ")]
    trig = ""
    # トリガー: 先頭の部分(または先頭の部分の前半)で、compile_effects が読める一番長いところ
    if parts:
        p0 = parts[0]
        for i in range(len(p0), 0, -1):
            head = p0[:i]
            if not re.search(r"(時|後|ごとに|毎に)$", head):
                continue
            try:
                _, left = parse_trigger("以降" + head)
            except Exception:
                continue
            if not left:
                trig = head
                rest0 = p0[i:]
                parts = ([rest0] if rest0 else []) + parts[1:]
                break
    # 条件: 「〜の場合」を前から読めるだけ
    while parts:
        m = re.match(r"^(.+?)(?:の場合|場合)(.*)$", parts[0])
        if not m or not match_cond(m.group(1)):
            break
        conds.append(m.group(1))
        parts = ([m.group(2)] if m.group(2) else []) + parts[1:]
    effect = "・".join(parts)
    effect = re.sub(r"スキルカード使用数\+", "スキルカード使用数追加+", effect)
    effect = re.sub(r"・+", "・", effect).strip("・")
    return trig, ";".join(conds), limit, effect, text


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    s = BeautifulSoup(open(sys.argv[1], encoding="utf-8"), "lxml")
    path = os.path.join(ROOT, "data/pitems.csv")
    rows = list(csv.DictReader(open(path, encoding="utf-8-sig")))
    fields = list(rows[0].keys())
    if "exam" not in fields:
        fields.insert(fields.index("note"), "exam")
    have = {norm(r["name"]) for r in rows}
    n = max(int(r["id"].split("_")[1]) for r in rows if r["id"].startswith("pitem_"))
    added = skipped = 0
    for t in s.find_all("table"):
        h = t.find_previous(["h2", "h3", "h4"])
        plan = PLAN.get(h.get_text(strip=True) if h else "")
        if not plan:
            continue
        for tr in t.find_all("tr"):
            td = tr.find_all("td")
            if len(td) < 2:
                continue
            name = td[0].get_text(strip=True)
            if norm(name) in have:
                skipped += 1
                continue
            for br in td[1].find_all("br"):
                br.replace_with("\n")
            lines = [x for x in td[1].get_text("").split("\n") if x.strip()]
            trig, cond, limit, effect, original = split_item(lines)
            exam = "no" if any(k in original for k in PRODUCE) else "yes"
            n += 1
            r = {k: "" for k in fields}
            r.update(id=f"pitem_{n:03d}", name=name, plan=plan, source="game8", plus="no",
                     trigger=trig, condition=cond, limit=limit, effect=effect, original=original, exam=exam,
                     note="game8 の P アイテム一覧から追加(強化前のみ。持ち主のアイドルは未登録)")
            rows.append(r)
            have.add(norm(name))
            added += 1
    for r in rows:
        if not r.get("exam"):
            r["exam"] = "yes"
    o = io.StringIO()
    w = csv.DictWriter(o, fieldnames=fields, lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
    open(path, "w", encoding="utf-8-sig").write(o.getvalue())
    print(f"P アイテム: 足した {added} / 既にある {skipped} / 合計 {len(rows)} 行")


if __name__ == "__main__":
    main()
