"""ゲーム画面(録画やスクリーンショット)から数値とカード名を読み取り、再現モードの csv のもとを作る。

必要なもの: Python 3、opencv-python、pytesseract、Tesseract 本体(日本語データ jpn 付き)

使い方(gakumas_ai フォルダで実行):
  1. 位置合わせ用の画像を作る
       python tools/read_screen.py grid 録画.mp4 --at 12.5
     → 12.5 秒目の画面に、10% ごとの目盛りを描いた画像 screen_grid.png を作る。
       これを見て、data/screen_layout.json の各項目の位置(画面の幅・高さに対する割合)を書く。
  2. 書いた位置で正しく切り抜けているか確かめる
       python tools/read_screen.py check 録画.mp4 --at 12.5
     → 各項目を切り抜いた画像を screen_check/ に保存し、読み取った値を表示する。
  3. 録画全体を読み取る
       python tools/read_screen.py read 録画.mp4 --fps 2 --out timeline.csv
     → 0.5 秒ごとに読み取り、値が変わったところだけを timeline.csv に書く。
  4. 再現モードの csv にする
       python tools/read_screen.py replay timeline.csv --out replay_from_video.csv
     → 数値の変化から check 行を作る。手札の変化から draw / use 行を推測する(推測なので確認が必要)。

録画のかわりに、スクリーンショットの入ったフォルダを渡してもよい(ファイル名の順に読む)。
"""
import csv
import difflib
import json
import os
import re
import sys

import cv2
import numpy as np

try:
    import pytesseract
except ImportError:  # 位置合わせ(grid)だけなら無くても動く
    pytesseract = None

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
LAYOUT = os.path.join(ROOT, "data", "screen_layout.json")
CARDS = os.path.join(ROOT, "data", "cards.csv")


# ---------------------------------------------------------------- 画像を読む
def frames(source, fps=2.0, at=None):
    """(秒, 画像) を順に返す。source は動画ファイルか、画像の入ったフォルダ"""
    if os.path.isdir(source):
        names = sorted(n for n in os.listdir(source) if n.lower().endswith((".png", ".jpg", ".jpeg")))
        for i, n in enumerate(names):
            if at is not None and i != int(at):
                continue
            img = cv2.imdecode(np.fromfile(os.path.join(source, n), dtype=np.uint8), cv2.IMREAD_COLOR)
            yield float(i), img
        return
    cap = cv2.VideoCapture(source)
    if not cap.isOpened():
        raise SystemExit(f"{source} を開けません")
    video_fps = cap.get(cv2.CAP_PROP_FPS) or 30.0
    if at is not None:
        cap.set(cv2.CAP_PROP_POS_MSEC, at * 1000)
        ok, img = cap.read()
        if ok:
            yield at, img
        return
    step = max(1, int(round(video_fps / fps)))
    i = 0
    while True:
        ok, img = cap.read()
        if not ok:
            break
        if i % step == 0:
            yield i / video_fps, img
        i += 1


def load_layout():
    if not os.path.exists(LAYOUT):
        raise SystemExit("data/screen_layout.json がありません。先に grid で位置を調べて書いてください")
    with open(LAYOUT, encoding="utf-8") as f:
        layout = json.load(f)
    return {k: v for k, v in layout["regions"].items() if v and v.get("box")}


def crop(img, box):
    """box は [左, 上, 幅, 高さ] を画面の幅・高さに対する割合(0〜1)で書く"""
    h, w = img.shape[:2]
    x, y, bw, bh = box
    return img[int(y * h):int((y + bh) * h), int(x * w):int((x + bw) * w)]


# ---------------------------------------------------------------- 文字を読む
def prepare_white(img):
    """白い文字(縁取りつき)だけを取り出して、白地に黒い文字にする。ゲームの数字はこの形が多い"""
    big = cv2.resize(img, None, fx=4, fy=4, interpolation=cv2.INTER_CUBIC)
    hsv = cv2.cvtColor(big, cv2.COLOR_BGR2HSV)
    mask = cv2.inRange(hsv, (0, 0, 205), (180, 70, 255))
    mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
    return cv2.copyMakeBorder(255 - mask, 20, 20, 20, 20, cv2.BORDER_CONSTANT, value=255)


def prepare(img, invert=False, white=False):
    """読み取りやすいように、拡大して白黒にする"""
    if white:
        return prepare_white(img)
    gray = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY)
    gray = cv2.resize(gray, None, fx=3, fy=3, interpolation=cv2.INTER_CUBIC)
    _, bw = cv2.threshold(gray, 0, 255, cv2.THRESH_BINARY + cv2.THRESH_OTSU)
    if invert or bw.mean() < 127:  # 文字が白いときは反転して黒い文字にする
        bw = 255 - bw
    return bw


def read_number(img, invert=False, white=False):
    if pytesseract is None:
        raise SystemExit("pytesseract がありません(pip install pytesseract)")
    text = pytesseract.image_to_string(prepare(img, invert, white),
                                       config="--psm 7 -c tessedit_char_whitelist=0123456789")
    digits = re.sub(r"\D", "", text)
    return int(digits) if digits else None


def read_text(img, invert=False, white=False):
    if pytesseract is None:
        raise SystemExit("pytesseract がありません(pip install pytesseract)")
    text = pytesseract.image_to_string(prepare(img, invert, white), lang="jpn", config="--psm 7")
    return re.sub(r"\s", "", text)


def card_names():
    with open(CARDS, encoding="utf-8-sig") as f:
        return sorted({r["name"] for r in csv.DictReader(f)})


def match_card(text, names, cutoff=0.5):
    """読み取った文字に一番近いカード名(読み間違いがあっても近いものを選ぶ)"""
    if not text:
        return ""
    plus = "+" in text or "＋" in text
    base = text.replace("+", "").replace("＋", "")
    best = difflib.get_close_matches(base, names, n=1, cutoff=cutoff)
    return (best[0] + ("+" if plus else "")) if best else ""


def read_frame(img, layout, names):
    """1枚の画面から、layout に書いた項目をすべて読む"""
    out = {}
    for key, region in layout.items():
        part = crop(img, region["box"])
        if part.size == 0:
            continue
        kind = region.get("kind", "number")
        if kind == "number":
            out[key] = read_number(part, region.get("invert", False), region.get("white", False))
        elif kind == "card":
            out[key] = match_card(read_text(part, region.get("invert", False), region.get("white", False)), names)
        else:
            out[key] = read_text(part, region.get("invert", False), region.get("white", False))
    return out


# ---------------------------------------------------------------- コマンド
def cmd_grid(source, at):
    for t, img in frames(source, at=at):
        h, w = img.shape[:2]
        out = img.copy()
        for i in range(1, 20):
            color = (0, 0, 255) if i % 2 == 0 else (0, 200, 255)
            x, y = int(w * i / 20), int(h * i / 20)
            cv2.line(out, (x, 0), (x, h), color, 1)
            cv2.line(out, (0, y), (w, y), color, 1)
            if i % 2 == 0:
                cv2.putText(out, f"{i * 5}%", (x + 2, 14), cv2.FONT_HERSHEY_SIMPLEX, 0.4, color, 1)
                cv2.putText(out, f"{i * 5}%", (2, y - 2), cv2.FONT_HERSHEY_SIMPLEX, 0.4, color, 1)
        cv2.imwrite("screen_grid.png", out)
        print(f"{t:.1f} 秒目の画面に目盛りを描いて screen_grid.png に保存しました({w}x{h})")


def cmd_check(source, at):
    layout = load_layout()
    names = card_names()
    os.makedirs("screen_check", exist_ok=True)
    for t, img in frames(source, at=at):
        for key, region in layout.items():
            cv2.imwrite(os.path.join("screen_check", f"{key}.png"), crop(img, region["box"]))
        for key, value in read_frame(img, layout, names).items():
            print(f"  {key}: {value}")
        print("切り抜いた画像は screen_check/ にあります")


def cmd_read(source, fps, out_path):
    layout = load_layout()
    names = card_names()
    keys = list(layout.keys())
    last = None
    rows = []
    for t, img in frames(source, fps=fps):
        values = read_frame(img, layout, names)
        row = [values.get(k) for k in keys]
        if row != last:
            rows.append([f"{t:.1f}"] + ["" if v is None else v for v in row])
            last = row
            print(f"{t:6.1f}秒 " + " ".join(f"{k}={v}" for k, v in zip(keys, row) if v not in (None, "")))
    with open(out_path, "w", encoding="utf-8-sig", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["time"] + keys)
        w.writerows(rows)
    print(f"{len(rows)} 行を {out_path} に書きました")


NUMBER_KEYS = {"score": "スコア", "hp": "体力", "genki": "元気", "motivation": "やる気", "good_impression": "好印象",
               "good_condition": "好調", "concentration": "集中", "full_power": "全力値"}


def cmd_replay(timeline, out_path):
    """読み取った値の変化から、再現モードの csv のもとを作る"""
    with open(timeline, encoding="utf-8-sig") as f:
        rows = list(csv.DictReader(f))
    out = [["type", "turn", "value", "note"]]
    prev_hand = []
    prev_turn = None
    for r in rows:
        turn = r.get("turn", "")
        hand = [r[k] for k in sorted(k for k in r if k.startswith("hand")) if r[k]]
        # 手札から消えたカード → 使った(推測)。増えたカード → 引いた(推測)
        if turn == prev_turn:
            for c in prev_hand:
                if c not in hand:
                    out.append(["use", turn, c, f"{r['time']}秒 手札から消えた(推測)"])
        for c in hand:
            if c not in prev_hand:
                out.append(["draw", turn, c, f"{r['time']}秒 手札に増えた(推測)"])
        values = ";".join(f"{NUMBER_KEYS[k]}={r[k]}" for k in NUMBER_KEYS if r.get(k))
        if values:
            out.append(["check", turn, values, f"{r['time']}秒"])
        prev_hand, prev_turn = hand, turn
    with open(out_path, "w", encoding="utf-8-sig", newline="") as f:
        csv.writer(f, lineterminator="\n").writerows(out)
    print(f"{len(out) - 1} 行を {out_path} に書きました。use / draw は推測なので、録画と見比べて直してください")


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        return

    def opt(name, default=None, conv=str):
        if name in args:
            return conv(args[args.index(name) + 1])
        return default

    cmd, source = args[0], args[1]
    if cmd == "grid":
        cmd_grid(source, opt("--at", 0.0, float))
    elif cmd == "check":
        cmd_check(source, opt("--at", 0.0, float))
    elif cmd == "read":
        cmd_read(source, opt("--fps", 2.0, float), opt("--out", "timeline.csv"))
    elif cmd == "replay":
        cmd_replay(source, opt("--out", "replay_from_video.csv"))
    else:
        print(__doc__)


if __name__ == "__main__":
    main()
