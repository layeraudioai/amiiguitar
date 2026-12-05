#!/usr/bin/env python3
"""Fetch official Nintendo square game covers (160x160 rounded PNG) via Nintendo Europe search API."""
import concurrent.futures
import io
import json
import urllib.parse
import urllib.request
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
GAMES_TSV = ROOT / "assets/library/games.tsv"
OUT_DIR = ROOT / "assets/games"
OUT_DIR.mkdir(parents=True, exist_ok=True)

games = []
seen = set()
for line in GAMES_TSV.read_text(encoding="utf-8").splitlines():
    parts = line.split("\t")
    if len(parts) >= 2 and parts[1] not in seen:
        seen.add(parts[1])
        games.append(parts[1])

HEADERS = {"User-Agent": "Mozilla/5.0"}

ALIASES = {
    "Yu-Gi-Oh! Rush Duel Saikyo Battle Royale": "Yu-Gi-Oh! RUSH DUEL",
    "Shovel Knight": "Shovel Knight: Treasure Trove",
    "Super Mario Galaxy": "Super Mario 3D All-Stars",
    "Super Mario Galaxy 2": "Super Mario Galaxy 2",
}


def query_nintendo(title: str, switch_only: bool):
    params = {
        "q": title,
        "fq": "type:GAME AND system_type:nintendoswitch*" if switch_only else "type:GAME",
        "rows": "3",
        "wt": "json",
    }
    url = "https://searching.nintendo-europe.com/en/select?" + urllib.parse.urlencode(params)
    req = urllib.request.Request(url, headers=HEADERS)
    with urllib.request.urlopen(req, timeout=12) as resp:
        docs = json.loads(resp.read().decode("utf-8")).get("response", {}).get("docs", [])
    for d in docs:
        img_url = d.get("image_url_sq_s") or d.get("image_url")
        if img_url:
            if img_url.startswith("//"):
                img_url = "https:" + img_url
            return img_url
    return None


def fetch_one(idx_name):
    idx, name = idx_name
    out_path = OUT_DIR / f"{idx}.png"
    if out_path.exists() and out_path.stat().st_size > 1000:
        return idx, name, "cached"
    q = ALIASES.get(name, name)
    try:
        img_url = query_nintendo(q, True) or query_nintendo(q, False)
        if not img_url:
            return idx, name, "missing"
        req = urllib.request.Request(img_url, headers=HEADERS)
        with urllib.request.urlopen(req, timeout=15) as resp:
            raw = resp.read()
        img = Image.open(io.BytesIO(raw)).convert("RGBA")
        # Center-crop to square if rectangular
        w, h = img.size
        if w != h:
            side = min(w, h)
            left = (w - side) // 2
            top = (h - side) // 2
            img = img.crop((left, top, left + side, top + side))
        img = img.resize((160, 160), Image.Resampling.LANCZOS)
        mask = Image.new("L", (160, 160), 0)
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, 159, 159), radius=24, fill=255)
        out_img = Image.new("RGBA", (160, 160), (0, 0, 0, 0))
        out_img.paste(img, (0, 0), mask)
        out_img.save(out_path, "PNG", optimize=True)
        return idx, name, "ok"
    except Exception as e:
        return idx, name, f"err:{e}"


missing = []
with concurrent.futures.ThreadPoolExecutor(max_workers=10) as pool:
    for idx, name, status in pool.map(fetch_one, enumerate(games)):
        if status not in ("ok", "cached"):
            missing.append((idx, name, status))

print(f"Done: {len(games) - len(missing)}/{len(games)} covers ready.")
if missing:
    for m in missing:
        print("  MISSING:", m)
