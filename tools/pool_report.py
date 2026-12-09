"""デッキ探索に使うカードのプール(候補)を確認する。

使い方(gakumas_ai フォルダで):
    python tools/pool_report.py
    python tools/pool_report.py --plans sense,logic,anomaly,free --out data/pool_hif_mixed.csv
    python tools/pool_report.py --owned data/owned_cards.csv     # 持っているカードだけにする

やること:
    1. data/cards.csv から候補を集める(トラブルカードは除く)
    2. シミュレーターが効果を読めるか(data/effects.csv に行があるか)を無印・+ごとに調べる
    3. アイドル固有カードは、data/p_idols.csv で owned=yes の P アイドルのものだけ候補にする
    4. プラン・タイプ・レア度ごとの枚数と、使えないカードの一覧を表示する
    5. --out を付けると、候補の一覧を CSV に書く。in_pool 列を no にすれば、そのカードは探索で使わない
"""
import argparse
import collections
import csv
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8-sig") as f:
        return list(csv.DictReader(f))


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("--plans", default="free,sense,logic,anomaly", help="候補にするプラン(カンマ区切り)")
    ap.add_argument("--owned", default="", help="持っているカードの CSV(id 列)。なければ全カード")
    ap.add_argument("--all-idol-cards", action="store_true", help="持っていない P アイドルの固有カードも候補にする")
    ap.add_argument("--with-legend", action="store_true", help="レジェンドスキルも候補にする(H.I.F では使えない)")
    ap.add_argument("--extra", default="", help="プラン外でも使えるカード名(カンマ区切り。例 届いて!,輝くキミへ)")
    ap.add_argument("--out", default="", help="候補の一覧を書く CSV(例 data/pool_hif_mixed.csv)")
    args = ap.parse_args()

    plans = set(args.plans.split(","))
    norm = lambda n: n.replace("！", "!").replace("〜", "～").strip()
    extra = {norm(n) for n in args.extra.split(",") if n.strip()}
    found_extra = set()
    hif = {}
    if os.path.exists(os.path.join(ROOT, "data/hif_abilities.csv")):
        for h in read("data/hif_abilities.csv"):
            hif[h["card_id"]] = h
    cards = read("data/cards.csv")
    effects = read("data/effects.csv")
    readable = collections.defaultdict(set)  # id → {"no", "yes"}
    for e in effects:
        readable[e["id"]].add(e["plus"])

    switch = {}
    if os.path.exists(os.path.join(ROOT, "data/card_switch.csv")):
        for r in read("data/card_switch.csv"):
            switch[r["card_a"]] = r["name_b"]
            switch[r["card_b"]] = r["name_a"]
    owned_idol_cards = {}
    for p in read("data/p_idols.csv"):
        if p.get("owned", "yes") == "yes" and p.get("unique_card"):
            owned_idol_cards.setdefault(p["unique_card"], []).append(p["name"])
    owned = None
    if args.owned:
        owned = {r["id"] for r in read(args.owned)}

    pool, skipped = [], collections.Counter()
    for c in cards:
        if c.get("legend") == "yes" and not args.with_legend:
            skipped["レジェンドスキル(H.I.F では使えない)"] += 1
            continue
        if c["type"] == "trouble" or c["source"] == "trouble":
            skipped["トラブルカード"] += 1
            continue
        if c["plan"] not in plans and norm(c["name"]) not in extra:
            skipped["プランが対象外"] += 1
            continue
        if norm(c["name"]) in extra:
            found_extra.add(norm(c["name"]))
        if owned is not None and c["id"] not in owned:
            skipped["持っていない"] += 1
            continue
        note = []
        in_pool = "yes"
        if c["source"] == "idol":
            if c["id"] in owned_idol_cards:
                note.append("固有: " + " / ".join(owned_idol_cards[c["id"]]))
            elif not args.all_idol_cards:
                skipped["持っていない P アイドルの固有カード"] += 1
                continue
            else:
                note.append("固有(P アイドル未所持)")
        base_ok = "no" in readable[c["id"]]
        has_plus = bool(c["effect_plus"].strip()) and c["effect_plus"].strip() != "-"
        plus_ok = "yes" in readable[c["id"]]
        if not has_plus:
            note.append("+の効果が cards.csv に無い(強化できない、または未登録)")
        if not base_ok and not plus_ok:
            in_pool = "no"
            note.append("効果が未対応")
        pool.append({
            "id": c["id"], "name": c["name"], "plan": c["plan"], "source": c["source"],
            "rarity": c["rarity"], "type": c["type"], "cost_type": c["cost_type"], "cost": c["cost"],
            "no_duplicate": c["no_duplicate"], "once_per_lesson": c["once_per_lesson"],
            "readable_base": "yes" if base_ok else "no",
            "readable_plus": "yes" if plus_ok else ("none" if not has_plus else "no"),
            "switch_with": switch.get(c["id"], ""),
            "hif_ability": hif[c["id"]]["ability"] if c["id"] in hif else "",
            "hif_status": hif[c["id"]]["status"] if c["id"] in hif else "",
            "in_pool": in_pool, "note": "・".join(note),
        })

    for n in sorted(extra - found_extra):
        print(f"※ --extra のカード「{n}」が data/cards.csv にありません")
    print(f"カード全体 {len(cards)} 枚 → 候補 {sum(p['in_pool'] == 'yes' for p in pool)} 枚")
    for k, v in skipped.items():
        print(f"  除外: {k} {v} 枚")
    print()

    print("■ プラン × タイプ(候補のみ)")
    t = collections.Counter((p["plan"], p["type"]) for p in pool if p["in_pool"] == "yes")
    print(f"{'プラン':<10}{'アクティブ':>8}{'メンタル':>8}{'計':>6}")
    for plan in ["free", "sense", "logic", "anomaly"]:
        if not any(p["plan"] == plan for p in pool):
            continue
        a, m = t[(plan, "active")], t[(plan, "mental")]
        print(f"{plan:<10}{a:>8}{m:>8}{a + m:>6}")
    print()

    print("■ 入手元 × レア度(候補のみ)")
    r = collections.Counter((p["source"], p["rarity"]) for p in pool if p["in_pool"] == "yes")
    rar = ["LR", "SSR", "SR", "R", "N"]
    print(f"{'入手元':<10}" + "".join(f"{x:>6}" for x in rar))
    for src in ["common", "support", "idol"]:
        print(f"{src:<10}" + "".join(f"{r[(src, x)]:>6}" for x in rar))
    print()

    weak = [p for p in pool if p["in_pool"] == "no" or p["readable_plus"] == "no" or p["readable_base"] == "no"]
    print(f"■ シミュレーターが一部または全部読めないカード {len(weak)} 枚")
    for p in weak:
        which = "無印・+とも" if p["in_pool"] == "no" else ("+" if p["readable_plus"] == "no" else "無印")
        print(f"  {p['id']:<12} {p['name']}({which}が未対応)")
    noplus = [p for p in pool if p["readable_plus"] == "none" and p["in_pool"] == "yes"]
    print(f"\n■ +の効果が登録されていないカード {len(noplus)} 枚(無印で探索する。強化できるなら cards.csv に+の効果を足す)")
    print("  " + "、".join(p["name"] for p in noplus))
    print()

    hp = [p for p in pool if p["hif_ability"] and p["in_pool"] == "yes"]
    print(f"\n■ H.I.F アビリティを付けられるカード {len(hp)} 枚(data/hif_abilities.csv)")
    for st in ["確認済み", "推定", "不明"]:
        xs = [f"{p['name']}({p['hif_ability']})" for p in hp if p["hif_status"] == st]
        if xs:
            print(f"  {st} {len(xs)}: " + "、".join(xs))
    print()

    drinks = read("data/drinks.csv")
    item_ids = {e["id"] for e in read("data/item_effects.csv")}
    dr_ok = [d for d in drinks if d["id"] in item_ids and (d["plan"] in plans)]
    for d in dr_ok:
        pass
    print(f"■ ドリンク: {len(drinks)} 種のうち候補(プラン対象・効果対応) {len(dr_ok)} 種")
    by = collections.Counter(d["plan"] for d in dr_ok)
    print("  " + "  ".join(f"{k}:{v}" for k, v in sorted(by.items())))
    missing = [d["name"] for d in drinks if d["id"] not in item_ids]
    if missing:
        print("  効果が未対応: " + "、".join(missing))

    if args.out:
        path = os.path.join(ROOT, args.out)
        with open(path, "w", encoding="utf-8-sig", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(pool[0].keys()), lineterminator="\n")
            w.writeheader()
            w.writerows(pool)
        print(f"\n候補の一覧を {args.out} に書きました。使わないカードは in_pool を no にしてください")


if __name__ == "__main__":
    main()
