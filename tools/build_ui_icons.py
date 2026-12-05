#!/usr/bin/env python3
"""Render bold, solid Nintendo Switch / Wii U style filled SVG icons (128x128 PNG via rsvg-convert).
Solid filled silhouettes stay razor-sharp at 20-24px on a 720p Switch Lite screen (no thin blurry strokes)."""
import subprocess
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "assets/icons"
OUT.mkdir(parents=True, exist_ok=True)

BASE = '<svg xmlns="http://www.w3.org/2000/svg" width="128" height="128" viewBox="0 0 24 24">{body}</svg>'

ICONS = {
    # Crisp thick magnifying glass
    "search": (
        '<circle cx="10.5" cy="10.5" r="6.8" fill="none" stroke="#ffffff" stroke-width="2.8"/>'
        '<line x1="15.8" y1="15.8" x2="20.8" y2="20.8" stroke="#ffffff" stroke-width="3.0" stroke-linecap="round"/>'
    ),
    # Clean filled speaker + bold waves
    "sound_on": (
        '<path d="M3 9.5h3.6L11.5 5a.8.8 0 0 1 1.3.6v12.8a.8.8 0 0 1-1.3.6L6.6 14.5H3a1 1 0 0 1-1-1v-3a1 1 0 0 1 1-1z" fill="#ffffff"/>'
        '<path d="M15.8 8.8a4.5 4.5 0 0 1 0 6.4" fill="none" stroke="#ffffff" stroke-width="2.4" stroke-linecap="round"/>'
        '<path d="M18.8 6a8.5 8.5 0 0 1 0 12" fill="none" stroke="#ffffff" stroke-width="2.4" stroke-linecap="round"/>'
    ),
    "sound_off": (
        '<path d="M3 9.5h3.6L11.5 5a.8.8 0 0 1 1.3.6v12.8a.8.8 0 0 1-1.3.6L6.6 14.5H3a1 1 0 0 1-1-1v-3a1 1 0 0 1 1-1z" fill="#ffffff"/>'
        '<line x1="16" y1="9.2" x2="21.2" y2="14.4" stroke="#ffffff" stroke-width="2.6" stroke-linecap="round"/>'
        '<line x1="21.2" y1="9.2" x2="16" y2="14.4" stroke="#ffffff" stroke-width="2.6" stroke-linecap="round"/>'
    ),
    # Unmistakable half-filled contrast circle for Dark/Light theme
    "moon": (
        '<circle cx="12" cy="12" r="8.5" fill="none" stroke="#ffffff" stroke-width="2.4"/>'
        '<path d="M12 3.5a8.5 8.5 0 0 0 0 17z" fill="#ffffff"/>'
    ),
    "sun": (
        '<circle cx="12" cy="12" r="8.5" fill="none" stroke="#ffffff" stroke-width="2.4"/>'
        '<path d="M12 3.5a8.5 8.5 0 0 1 0 17z" fill="#ffffff"/>'
    ),
    # Unmistakable sleep-moon for turning off screen
    "screen_off": (
        '<path d="M20.4 14.6A8.4 8.4 0 0 1 9.4 3.6a8.6 8.6 0 1 0 11 11z" fill="#ffffff"/>'
    ),
    # Classic solid Nintendo HOME house
    "home": (
        '<path d="M12 3L3 10.6V20a1.4 1.4 0 0 0 1.4 1.4H9.6V15a1 1 0 0 1 1-1h2.8a1 1 0 0 1 1 1v6.4h5.2A1.4 1.4 0 0 0 21 20v-9.4L12 3z" fill="#ffffff"/>'
    ),
    # Bold filled controller silhouette
    "gamepad": (
        '<path d="M7.5 6.5h9a5.5 5.5 0 0 1 0 11h-2.1l-1.4-1.6h-2l-1.4 1.6H7.5a5.5 5.5 0 0 1 0-11z" fill="#ffffff"/>'
        '<rect x="5.4" y="11" width="4.4" height="1.8" rx="0.6" fill="#000000" fill-opacity="0.45"/>'
        '<rect x="6.7" y="9.7" width="1.8" height="4.4" rx="0.6" fill="#000000" fill-opacity="0.45"/>'
        '<circle cx="15.4" cy="13.1" r="1.2" fill="#000000" fill-opacity="0.45"/>'
        '<circle cx="17.8" cy="10.9" r="1.2" fill="#000000" fill-opacity="0.45"/>'
    ),
    # Solid rounded 5-point star
    "star": (
        '<path d="M12 2.4l2.9 5.9 6.5.95-4.7 4.6 1.1 6.5L12 17.3l-5.8 3.05 1.1-6.5-4.7-4.6 6.5-.95L12 2.4z" fill="#ffffff"/>'
    ),
    # Bold rounded checkmark
    "check": (
        '<polyline points="4.5 12.6 9.6 17.8 19.6 6.8" fill="none" stroke="#ffffff" stroke-width="3.2" stroke-linecap="round" stroke-linejoin="round"/>'
    ),
    # 2x2 rounded squircle grid for All Games
    "grid": (
        '<rect x="3" y="3" width="7.8" height="7.8" rx="2.3" fill="#ffffff"/>'
        '<rect x="13.2" y="3" width="7.8" height="7.8" rx="2.3" fill="#ffffff"/>'
        '<rect x="3" y="13.2" width="7.8" height="7.8" rx="2.3" fill="#ffffff"/>'
        '<rect x="13.2" y="13.2" width="7.8" height="7.8" rx="2.3" fill="#ffffff"/>'
    ),
    "reload": (
        '<path d="M20 12a8 8 0 1 1-2.3-5.6" fill="none" stroke="#ffffff" stroke-width="2.6" stroke-linecap="round"/>'
        '<polyline points="20 4.5 20 9.5 15 9.5" fill="none" stroke="#ffffff" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round"/>'
    ),
}

for name, body in ICONS.items():
    svg = BASE.format(body=body).encode("utf-8")
    subprocess.run(["rsvg-convert", "-w", "128", "-h", "128", "-o", str(OUT / f"{name}.png")], input=svg, check=True)
print(f"Rendered {len(ICONS)} bold filled Nintendo-style icons!")
