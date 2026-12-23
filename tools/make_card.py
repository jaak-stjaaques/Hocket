#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The screenshots (docs/screenshots/) and the FM-1 Firmware Hub card (docs/fmhub-card.png: the boot logo and three
pages, 988 x 988, as LOOPHEADS', SWELL's, SINEFX's, LARSEN's, SKIRL's, ROSIN's, CEPHEID's, ALEA's and BROWNOUT's cards), from the host build's screens:

  sh tests/run_host.sh tests/scripts/shots.txt && python3 tools/make_card.py"""
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parent.parent
host = root / "build/host"
shots = {"boot": 900, "home": 6200, "edit-string": 8400, "edit-brass": 8700, "edit-voice": 9100, "edit-chip": 9500, "env": 9900,
         "fx": 10300, "lfo": 10700, "arp": 14600, "seq": 20650, "glo": 21100, "glo2": 23100, "bypitch": 25100}
out = root / "docs/screenshots"
out.mkdir(parents=True, exist_ok=True)
for name, t in shots.items():
    Image.open(host / f"dinghy-{t}.png").convert("RGB").save(out / f"{name}.png")
    print("docs/screenshots/" + name + ".png")

card = Image.new("RGB", (988, 988), (25, 28, 32))
for i, name in enumerate(["boot", "home", "edit-voice", "fx"]):
    card.paste(Image.open(out / f"{name}.png").resize((480, 480), Image.NEAREST), (8 + (i % 2) * 492, 8 + (i // 2) * 492))
card.save(root / "docs/fmhub-card.png")
print("docs/fmhub-card.png")
