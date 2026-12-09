"""game8 の「スキルカード一覧」ページ(保存した HTML)から data/cards.csv を直す。

使い方(gakumas_ai フォルダで):
    python tools/import_game8.py "raw/【学マス】スキルカード一覧【学園アイドルマスター】｜ゲームエイト.html"
    python tools/import_game8.py <html> --dry-run     # cards.csv は変えず、違いの一覧だけ作る

やること:
    - game8 の表(カード名・効果・強化後・プラン・レア)を読む
    - 名前で data/cards.csv のカードと対応づけ、効果・強化後・レア・プラン・コストを game8 に合わせる
    - game8 に無い情報(タイプ・レッスン中1回・重複不可・入手元・元気コストの値)は今の cards.csv のまま
    - cards.csv に無いカードは新しい id で足す(タイプなどは推定。checked=要確認)
    - game8 の強化後が空・「-」のときは、今の強化後を残す
    - 違いの一覧を docs/game8_import.md に書く
"""
import argparse
import csv
import io
import os
import re
import sys
import unicodedata

from bs4 import BeautifulSoup

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compile_effects import Unsupported, compile_text  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLAN = {"センス": "sense", "ロジック": "logic", "アノマリー": "anomaly", "フリー": "free"}
RARITY = {"レジェンド": "LR", "SSR": "SSR", "SR": "SR", "R": "R", "N": "N", "": ""}
COST = [  # (正規表現, cost_type)
    (r"^体力消費(\d+)$", "hp"),
    (r"^集中消費(\d+)$", "concentration"),
    (r"^好調消費(\d+)ターン$", "good_condition"),
    (r"^絶好調消費(\d+)ターン$", "perfect_condition"),
    (r"^好印象消費(\d+)$", "good_impression"),
    (r"^やる気消費-?(\d+)$", "motivation"),
    (r"^全力値?消費(\d+)$", "full_power"),
    (r"^元気-(\d+)$", "normal"),
    (r"^元気消費-?(\d+)$", "normal"),
    (r"^体力消費-(\d+)$", "hp"),
    (r"^体力-(\d+)$", "hp"),
    (r"^好調消費-(\d+)(?:ターン)?$", "good_condition"),
]
# 強化後のコスト変更(「コストを元気-5に変更」など)
COST_CHANGE = [
    (r"^コスト(?:を|が)元気-?(\d+)に(?:変更|軽減|減少)$", "normal"),
    (r"^元気-?(\d+)$", "normal"),
    (r"^元気消費(\d+)$", "normal"),
    (r"^体力消費を(\d+)に変更$", "hp"),
    (r"^コスト(?:を|が)体力-?(\d+)に(?:変更|軽減|減少)$", "hp"),
    (r"^体力-(\d+)に変更$", "hp"),
    (r"^\(?コストを元気-\d+から元気-(\d+)に(?:変更|軽減|減少)\)?$", "normal"),
]


def key(name):
    x = unicodedata.normalize("NFKC", name)
    x = re.sub(r"[\s♪・.…~〜～!?、♡]", "", x)
    for a, b in [("光り", "光"), ("あの時", "あのとき"), ("私を支", "わたしを支"), ("きまぐれ", "気まぐれ")]:
        x = x.replace(a, b)
    return x


def clean(line):
    """game8 の1行を、compile_effects.py が読める書き方に近づける"""
    x = unicodedata.normalize("NFKC", line).strip()
    x = x.replace("パラメーター", "パラメータ").replace("スキルカード使用回数", "スキルカード使用数")
    x = re.sub(r"^\+\d+(?=\D)", "", x)          # アイコンの「+1」
    x = re.sub(r"(?<![A-Za-z])[A-OQ-Z](?=[ぁ-んァ-ヶ一-龠])", "", x)  # アイコンの文字(B=消費体力, M=メンタル など)
    x = x.replace("成長:", "[成長]").replace("[成長]", "[成長]")
    x = re.sub(r"以降の(\d+)ターンの間", r"以降\1ターンの間", x)
    x = x.replace("使用可能", "使用可").replace("やるき", "やる気")
    x = x.replace("除外以外にある", "除外以外の").replace("レッスンCLEARの", "レッスンCLEAR率")
    x = x.replace("スキルカードの使用回数追加", "スキルカード使用数追加")
    x = re.sub(r"スキルカード使用数\+", "スキルカード使用数追加+", x)
    x = x.replace("分パラメータ上昇させ", "分パラメータを上昇させ")
    x = x.replace("、", "").replace(" ", "")
    return x


END_OK = re.compile(r"(\d|%|\)|\d+ターン|変更|引く|使用可|移動|生成|付与|無効\d*回?)$")


def split_lines(lines):
    """1つのセルに「、」でつながった効果が入っていることがあるので、効果の切れ目の「、」だけで分ける"""
    out = []
    for l in lines:
        l = unicodedata.normalize("NFKC", l)
        m = re.match(r"^(元気消費-?\d+|元気-\d+|体力消費-?\d+)(?=[^\d、])", l)
        if m:
            out.append(m.group(1))
            l = l[m.end():]
        parts, cur = [], ""
        for seg in l.split("、"):
            cur = cur + "、" + seg if cur else seg
            if END_OK.search(cur) and "(" not in cur.replace(")", "").replace("(", "(") or (END_OK.search(cur) and cur.count("(") == cur.count(")")):
                parts.append(cur)
                cur = ""
        if cur:
            parts.append(cur)
        out += parts
    return out


def parse_cost(lines, table):
    cost = None
    rest = []
    for l in lines:
        c = clean(l)
        hit = None
        for pat, typ in table:
            m = re.match(pat, c)
            if m:
                hit = (typ, m.group(1))
                break
        if hit and cost is None:
            cost = hit
        else:
            rest.append(c)
    return cost, [r for r in rest if r]


NUM = re.compile(r"\d+(?:\.\d+)?")


def readable(text):
    try:
        compile_text(text)
        return True
    except Unsupported:
        return False
    except Exception:
        return False


def choose_text(old, new):
    """game8 の文(new)と今の文(old)のどちらを使うか。戻り値: (文, 状態)"""
    if not new or new == old:
        return old, ""
    if readable(new):
        return new, "game8"
    if NUM.findall(old) == NUM.findall(new) and readable(old):
        return old, ""  # 書き方が違うだけ
    no, nn = NUM.findall(old), NUM.findall(new)
    if old and len(no) == len(nn):
        it = iter(nn)
        moved = NUM.sub(lambda m: next(it), old)
        if readable(moved):
            return moved, "数値をgame8に合わせた"
    if readable(old):
        return old, "要確認(game8の文が読めないので今の文のまま。数値が違う)"
    return new, "要手直し(game8の文がまだ読めない)"


def read_game8(path):
    s = BeautifulSoup(open(path, encoding="utf-8"), "lxml")
    out = []
    for t in s.find_all("table"):
        head = t.find("tr")
        if not head or "効果" not in head.get_text() or "レア" not in head.get_text():
            continue
        for r in t.find_all("tr")[1:]:
            td = r.find_all("td")
            if len(td) < 4:
                continue

            def lines(nodes):
                txt, cur = [], ""
                for n in nodes:
                    if getattr(n, "name", None) == "br":
                        txt.append(cur.strip())
                        cur = ""
                    elif getattr(n, "name", None) == "span" and "強化後" in n.get_text():
                        continue
                    else:
                        cur += n.get_text() if hasattr(n, "get_text") else str(n)
                txt.append(cur.strip())
                return [x for x in txt if x]

            kids = list(td[1].children)
            hr = td[1].find("hr")
            if hr:
                i = kids.index(hr)
                base, plus = lines(kids[:i]), lines(kids[i + 1:])
            else:
                base, plus = lines(kids), []
            img = lambda c: (c.find("img")["alt"].replace("の画像", "") if c.find("img") else c.get_text(strip=True))
            out.append({"name": td[0].get_text(strip=True), "base": base, "plus": plus,
                        "plan": PLAN.get(img(td[2]), img(td[2])), "rarity": RARITY.get(img(td[3]), img(td[3]))})
    return out


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("html")
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()

    g8 = read_game8(a.html)
    path = os.path.join(ROOT, "data/cards.csv")
    rows = list(csv.DictReader(open(path, encoding="utf-8-sig")))
    fields = list(rows[0].keys())
    by_key = {key(r["name"]): r for r in rows}
    report, added = [], []
    next_no = {}
    for r in rows:
        p, n = r["id"].rsplit("_", 1)
        next_no[p] = max(next_no.get(p, 0), int(n))

    for g in g8:
        if g["name"] == "眠気":
            continue
        base_lines = split_lines(g["base"])
        plus_lines = split_lines(g["plus"])
        cost, base = parse_cost(base_lines, COST)
        has_plus = plus_lines and plus_lines not in (["-"], ["強化なし"], ["ー"])
        if has_plus:
            pcost, plus = parse_cost(plus_lines, COST + COST_CHANGE)
        else:
            pcost, plus = None, []
        eff = "・".join(base)
        effp = "・".join(plus)
        r = by_key.get(key(g["name"]))
        if r is None:
            plan = g["plan"] if g["plan"] in PLAN.values() else "free"
            next_no[plan] = next_no.get(plan, 0) + 1
            typ = "active" if re.search(r"(^|・)パラメータ\+|分パラメータ上昇", eff) else "mental"
            r = {k: "" for k in fields}
            r.update(id=f"{plan}_{next_no[plan]:03d}", name=g["name"], plan=plan, source="common",
                     rarity=g["rarity"], type=typ, unlock="-",
                     once_per_lesson="no", no_duplicate="no",
                     cost_type=cost[0] if cost else "normal", cost=cost[1] if cost else "",
                     effect=eff, cost_type_plus=(pcost or cost or ("normal", ""))[0],
                     cost_plus=(pcost or cost or ("normal", ""))[1], effect_plus=effp,
                     checked="要確認",
                     note="game8 から追加。タイプ・入手元・レッスン中1回・重複不可・元気コストは未確認")
            rows.append(r)
            added.append(r)
            continue
        changes = []

        def setv(k, v):
            if v is not None and r[k] != v:
                changes.append((k, r[k], v))
                r[k] = v

        status = []
        if eff:
            t, st = choose_text(r["effect"], eff)
            setv("effect", t)
            if st:
                status.append("無印: " + st)
        if g["rarity"]:
            setv("rarity", g["rarity"])
        if g["plan"] in PLAN.values():
            setv("plan", g["plan"])
        if cost:
            setv("cost_type", cost[0])
            setv("cost", cost[1])
        if has_plus and effp:
            t, st = choose_text(r["effect_plus"], effp)
            setv("effect_plus", t)
            if st:
                status.append("+: " + st)
            c2 = pcost or cost
            if c2:
                setv("cost_type_plus", c2[0])
                setv("cost_plus", c2[1])
        if changes:
            r["note"] = (r["note"] + " " if r["note"] else "") + "game8 で更新(2026-12-09)"
            report.append((r, changes, status))

    lines = ["# game8 のスキルカード一覧との違い", "",
             "`python tools/import_game8.py` が作る。game8 に合わせて直した項目の一覧。", "",
             f"- game8 のカード: {len(g8)} 枚", f"- 直したカード: {len(report)} 枚", f"- 新しく足したカード: {len(added)} 枚", ""]
    lines += ["## 新しく足したカード(タイプなどは推定。要確認)", "", "| id | カード | プラン | レア | タイプ(推定) | 効果 |", "|---|---|---|---|---|---|"]
    for r in added:
        lines.append(f"| {r['id']} | {r['name']} | {r['plan']} | {r['rarity']} | {r['type']} | {r['effect']} |")
    lines += ["", "## 直したカード", ""]
    todo = [(r, st) for r, ch, st in report if any("要手直し" in x or "要確認" in x for x in st)]
    lines += [f"## 要手直し・要確認 {len(todo)} 枚", "",
              "- 要手直し: game8 の文にしたが、シミュレーターがまだ読めない",
              "- 要確認: game8 の文が読めないので今の文のまま。数値が game8 と違うので、どちらが正しいか確かめる", ""]
    for r, st in todo:
        lines.append(f"- {r['id']} {r['name']}: " + " / ".join(st))
    lines += ["", "## 直したカード(全部)", ""]
    for r, ch, st in report:
        lines.append(f"### {r['id']} {r['name']}" + (f"({' / '.join(st)})" if st else ""))
        for k, old, new in ch:
            lines.append(f"- {k}: `{old}` → `{new}`")
        lines.append("")
    if not a.dry_run:
        o = io.StringIO()
        w = csv.DictWriter(o, fieldnames=fields, lineterminator="\n")
        w.writeheader()
        w.writerows(rows)
        open(path, "w", encoding="utf-8-sig").write(o.getvalue())
    open(os.path.join(ROOT, "docs/game8_import.md"), "w", encoding="utf-8").write("\n".join(lines))
    print(f"game8 {len(g8)} 枚 / 直した {len(report)} 枚 / 足した {len(added)} 枚 → docs/game8_import.md")


if __name__ == "__main__":
    main()
