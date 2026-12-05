#!/usr/bin/env python3
"""Build an offline catalog. Sources are data only; never execute downloaded files.
https://github.com/AmiiboDB/Amiibo
https://github.com/N3evin/AmiiboAPI (ID/name/series and transparent figure images)
"""
import concurrent.futures
import hashlib
import io
import json
from pathlib import Path
import subprocess
import urllib.request
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets/library"
OUT.mkdir(parents=True, exist_ok=True)
db = json.loads((ROOT / "data/amiibo-source.json").read_text())
entries = {}
skipped = []
for path in sorted((ROOT / "vendor/amiibo-db").rglob("*.bin")):
    if path.stat().st_size not in (540, 572):
        skipped.append(str(path.relative_to(ROOT)))
        continue
    raw = path.read_bytes()[:540]  # 572-byte dumps append a 32-byte signature, outside NTAG memory.
    ident = raw[84:92].hex()
    item = db["amiibos"].get("0x" + ident)
    if not item or ident in entries:
        continue
    kind = raw[87]
    series = db["amiibo_series"].get(f"0x{raw[90]:02x}", "Other")
    entries[ident] = (kind, item["name"], series)
    (OUT / f"{ident}.bin").write_bytes(raw)

def fetch(ident):
    target = OUT / f"{ident}.png"
    if target.exists():
        return None
    url = f"https://raw.githubusercontent.com/N3evin/AmiiboAPI/master/images/icon_{ident[:8]}-{ident[8:]}.png"
    try:
        with urllib.request.urlopen(url, timeout=30) as reply:
            data = reply.read(8 * 1024 * 1024)
        image = Image.open(io.BytesIO(data)).convert("RGBA")
        image.thumbnail((380, 380))
        image.save(target, optimize=True)
    except Exception as exc:
        return f"{ident}: {exc}"

with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
    errors = [err for err in pool.map(fetch, entries) if err]
def clean(value):
    return value.replace("\t", " ").replace("\n", " ")
ordered = sorted(entries, key=lambda i: (entries[i][0] != 0, entries[i][2], entries[i][1], i))
(OUT / "catalog.tsv").write_text("".join(f"{i}\t{entries[i][0]}\t{clean(entries[i][1])}\t{clean(entries[i][2])}\n" for i in ordered))
rev = subprocess.check_output(["git", "-C", str(ROOT / "vendor/amiibo-db"), "rev-parse", "HEAD"], text=True).strip()
(OUT / "SOURCES.txt").write_text(f"Tag data: https://github.com/AmiiboDB/Amiibo/tree/{rev}\nNames and images: https://github.com/N3evin/AmiiboAPI\nCatalog SHA256: {hashlib.sha256((ROOT / 'data/amiibo-source.json').read_bytes()).hexdigest()}\n")
print(json.dumps({"entries":len(entries), "figures":sum(v[0]==0 for v in entries.values()), "skipped_invalid_sizes":skipped, "image_errors":errors}, indent=2))
