#!/usr/bin/env python3
"""Read-compatible Switch/Switch 2 games from AmiiboAPI.
Source: https://github.com/N3evin/AmiiboAPI/blob/master/database/games_info.json
Do not advertise write-only features: our controller only implements tag reading.
"""
import json
from pathlib import Path
root = Path(__file__).resolve().parents[1]
data = json.loads((root / "data/games-info-source.json").read_text())["amiibos"]
games = {}
for ident, entry in data.items():
    for platform in ("gamesSwitch", "gamesSwitch2"):
        for game in entry.get(platform, []):
            if not any(not use.get("write", False) for use in game.get("amiiboUsage", [])):
                continue
            name = game["gameName"].replace("\t", " ").replace("\n", " ")
            games.setdefault(name, set()).add(ident.removeprefix("0x"))
rows = [f"{index}\t{name}\t{ident}\n" for index, name in enumerate(sorted(games))
        for ident in sorted(games[name])]
(root / "assets/library/games.tsv").write_text("".join(rows))
print(f"{len(games)} games, {len(rows)} compatibility mappings")
