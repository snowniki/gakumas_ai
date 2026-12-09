"""data/cards.csv に記録されているカードを、プランごとに一覧(Markdown)にする。

使い方(gakumas_ai フォルダで):
    python tools/card_list.py sense                 # 画面に表示
    python tools/card_list.py sense --out docs/cards_sense.md
"""
import argparse
import csv
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = {"common": "共通(プラン別の通常カード)", "support": "サポートカードのスキル", "idol": "Pアイドルの固有カード"}
TYPE = {"active": "アクティブ", "mental": "メンタル", "trouble": "トラブル"}
HIF = {"sleepy": "眠気除外(1回)", "uses_draw": "使用数+1・ドロー(1回)", "uses": "使用数+1(2回)"}


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8-sig") as f:
        return list(csv.DictReader(f))


def cell(s):
    return (s or "").replace("|", "／").replace("\n", " ")


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("plan", help="sense / logic / anomaly / free")
    ap.add_argument("--out", default="")
    a = ap.parse_args()

    cards = [c for c in read("data/cards.csv") if c["plan"] == a.plan]
    hif = {h["card_id"]: h for h in read("data/hif_abilities.csv")} if os.path.exists(
        os.path.join(ROOT, "data/hif_abilities.csv")) else {}
    lines = [f"# {a.plan} のカード一覧({len(cards)} 枚)", "",
             "`python tools/card_list.py " + a.plan + "` で作った一覧。元データは data/cards.csv。", ""]
    for src in ["common", "support", "idol"]:
        xs = [c for c in cards if c["source"] == src]
        if not xs:
            continue
        lines += [f"## {SOURCE[src]}({len(xs)} 枚)", "",
                  "| id | カード | レア | タイプ | 入手 | 1回 | 重複不可 | コスト | 効果 | 効果(+) | HIFアビリティ |",
                  "|---|---|---|---|---|---|---|---|---|---|---|"]
        for c in xs:
            cost = f"{c['cost_type']} {c['cost']}"
            h = hif.get(c["id"])
            hs = f"{HIF[h['ability']]}・{h['status']}" if h else ""
            unlock = c["source_detail"] if src != "common" and c["source_detail"] else c["unlock"]
            lines.append("| " + " | ".join(cell(x) for x in [
                c["id"], c["name"], c["rarity"], TYPE.get(c["type"], c["type"]), unlock,
                "○" if c["once_per_lesson"] == "yes" else "", "○" if c["no_duplicate"] == "yes" else "",
                cost, c["effect"], c["effect_plus"], hs]) + " |")
        lines.append("")
    text = "\n".join(lines)
    if a.out:
        with open(os.path.join(ROOT, a.out), "w", encoding="utf-8") as f:
            f.write(text)
        print(f"{a.out} に書きました({len(cards)} 枚)")
    else:
        print(text)


if __name__ == "__main__":
    main()
