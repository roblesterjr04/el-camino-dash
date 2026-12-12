#!/usr/bin/env python3
"""Runs build/doom_preview with a scripted start (menu, new game, walk, turn, fire) and tiles the shots into a PNG.

    python3 tools/doom_preview/preview.py IWAD OUT.png [--panel 800] [--mode fit|fill]

Needs Pillow. Build first with tools/doom_preview/build.sh.
"""
import argparse
import glob
import os
import subprocess
import sys
import tempfile

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

# ms:key:down. The title page times out into the attract demo at about 4.9 s; the menu keys land well before that.
EVENTS = ("1000:esc:1 1050:esc:0 1600:enter:1 1650:enter:0 2200:enter:1 2250:enter:0 2800:enter:1 2850:enter:0 "
          "5000:up:1 6000:up:0 6100:right:1 6400:right:0 6500:fire:1 6900:fire:0")
SHOTS = "800 1400 2500 4500 6050 6700"
LABELS = ["title", "menu (ESC)", "skill (ENTER x2)", "E1M1", "walked forward", "turned, firing"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iwad")
    ap.add_argument("out")
    ap.add_argument("--panel", type=int, default=800, help="square panel size: 800 (3.4C) or 720 (4\")")
    ap.add_argument("--mode", choices=["fit", "fill"], default="fit")
    args = ap.parse_args()

    exe = os.path.join(HERE, "build", "doom_preview")
    if not os.path.exists(exe):
        sys.exit("build first: tools/doom_preview/build.sh")
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([exe, args.iwad, str(args.panel), str(args.panel), args.mode, tmp, EVENTS, SHOTS],
                       check=True, stdout=subprocess.DEVNULL)
        frames = [Image.open(f).convert("RGB") for f in sorted(glob.glob(os.path.join(tmp, "*.ppm")))]
    tile = 400
    sheet = Image.new("RGB", (3 * tile, 2 * tile), (0, 0, 0))
    for i, im in enumerate(frames):
        sheet.paste(im.resize((tile, tile), Image.LANCZOS), ((i % 3) * tile, (i // 3) * tile))
    sheet.save(args.out)
    print("wrote %s (%s)" % (args.out, ", ".join(LABELS[: len(frames)])))


if __name__ == "__main__":
    main()
