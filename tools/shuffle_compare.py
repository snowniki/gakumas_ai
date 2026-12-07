"""シャッフルの調査: 再現モードが書き出した「シャッフルの記録」を比べる。

使い方(gakumas_ai フォルダで実行):
    python tools/shuffle_compare.py 記録1.csv 記録2.csv ... [--out data/shuffle_table.csv]

記録は ./replay 再現.csv --run 設定.csv --shuffle-report 記録.csv で作る。

調べる仮説:
    「同じ回目のシャッフルで枚数が同じなら、並べ替え方(順列)はいつも同じ」
    (乱数の種が固定されていて、並べ替える前のリストの順番だけが結果を変える、という考え)

各記録には「引いたカードが、並べ替える前のリストの何番目だったか」が引いた順に並んでいる。
効果で山札の上に置かれたカードは外してあるので、これは並べ替え方の一部(順番だけがわかる)。
同じ (回目, 枚数) の記録どうしで、2枚の順番が逆になっているものがあれば仮説は成り立たない。
矛盾がなければ、すべての記録をまとめた順番を --out の表に書く。
この表を挑戦の設定に shuffle_table として書くと、シミュレーターがその並べ替え方でシャッフルする。
"""
import csv
import sys
from collections import defaultdict


def read_reports(paths):
    groups = defaultdict(list)  # (cycle, n) → [(file, [番号...])]
    for path in paths:
        with open(path, encoding="utf-8-sig") as f:
            for r in csv.DictReader(f):
                seq = [int(x) for x in r["positions"].split("/") if x and x != "?"]
                groups[(int(r["cycle"]), int(r["n"]))].append((r["replay"], seq))
    return groups


def merge(observations):
    """順番の記録をまとめる。(まとめた順番, 矛盾のリスト) を返す"""
    before = defaultdict(set)  # a → a より後に来る番号
    pairs = {}
    conflicts = []
    for name, seq in observations:
        for i, a in enumerate(seq):
            for b in seq[i + 1:]:
                if (b, a) in pairs:
                    conflicts.append(f"{a} と {b} の順番が {pairs[(b, a)]} と {name} で逆")
                pairs[(a, b)] = name
                before[a].add(b)
    if conflicts:
        return None, conflicts
    # 順番がわかっているものを並べる(トポロジカルソート)。同時に並べられるものが複数あれば、順番は一意に決まらない
    nodes = {x for _, seq in observations for x in seq}
    indeg = {x: 0 for x in nodes}
    for a in before:
        for b in before[a]:
            indeg[b] += 1
    order, ambiguous = [], False
    ready = sorted(x for x in nodes if indeg[x] == 0)
    while ready:
        if len(ready) > 1:
            ambiguous = True
        x = ready.pop(0)
        order.append(x)
        for b in sorted(before[x]):
            indeg[b] -= 1
            if indeg[b] == 0:
                ready.append(b)
        ready.sort()
    return (order, ambiguous), []


def main():
    args = sys.argv[1:]
    out = None
    if "--out" in args:
        i = args.index("--out")
        out = args[i + 1]
        args = args[:i] + args[i + 2:]
    if not args:
        print(__doc__)
        return
    groups = read_reports(args)
    rows = []
    ok_all = True
    for (cycle, n), obs in sorted(groups.items()):
        merged, conflicts = merge(obs)
        label = f"{cycle}回目のシャッフル・{n}枚"
        if conflicts:
            ok_all = False
            print(f"✗ {label}: 記録 {len(obs)} 件のあいだで矛盾あり → この枚数では「並べ替え方はいつも同じ」が成り立たない")
            for c in conflicts[:5]:
                print("    " + c)
            continue
        order, ambiguous = merged
        known = len(order)
        state = "一部の順番は未確定" if ambiguous else "順番は確定"
        print(f"✓ {label}: 記録 {len(obs)} 件で矛盾なし。わかったカード {known}/{n} 枚({state})")
        rows.append([cycle, n, "/".join(map(str, order)), len(obs), "未確定あり" if ambiguous else ""])
    if out:
        with open(out, "w", encoding="utf-8-sig", newline="") as f:
            w = csv.writer(f, lineterminator="\n")
            w.writerow(["cycle", "n", "perm", "observations", "note"])
            w.writerows(rows)
        print(f"\n並べ替え方の表を {out} に書きました")
    if len(groups) and ok_all:
        print("\nどの組み合わせでも矛盾はありませんでした(記録が増えるほど確かになります)")


if __name__ == "__main__":
    main()
