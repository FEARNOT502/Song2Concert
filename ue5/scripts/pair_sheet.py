"""Web vs UE show captures side by side, matched by song time (capture-web-show.mjs web-<t>-<part>.png and the
director's -S2CShotAt ue-<t>-<part>.png).

  python ue5/scripts/pair_sheet.py <web dir> <ue dir> <out.jpg> [--width 560] [--from 0] [--to 999]
"""
import argparse
import glob
import os
import re

from PIL import Image, ImageDraw

ap = argparse.ArgumentParser()
ap.add_argument("web")
ap.add_argument("ue")
ap.add_argument("out")
ap.add_argument("--width", type=int, default=560)
ap.add_argument("--from", dest="t0", type=float, default=0)
ap.add_argument("--to", dest="t1", type=float, default=999)
args = ap.parse_args()


def shots(d, prefix):
    out = []
    for f in sorted(glob.glob(os.path.join(d, prefix + "-*.png"))):
        m = re.match(prefix + r"-([\d.]+)-(\w+)\.png", os.path.basename(f))
        if m:
            out.append((float(m.group(1)), m.group(2), f))
    return out


web, ue = shots(args.web, "web"), shots(args.ue, "ue")
pairs = []
for t, part, f in ue:
    if not (args.t0 <= t <= args.t1):
        continue
    w = min(web, key=lambda x: abs(x[0] - t))
    pairs.append((w, (t, part, f)))
W = args.width
first = Image.open(pairs[0][1][2])
H = int(W * first.height / first.width)
sheet = Image.new("RGB", (2 * W, H * len(pairs)), (0, 0, 0))
d = ImageDraw.Draw(sheet)
for i, (w, u) in enumerate(pairs):
    for j, (t, part, f) in enumerate((w, u)):
        im = Image.open(f).convert("RGB")
        # crop the web's chrome bars away so both frames show the same view
        if j == 0:
            im = im.crop((0, int(im.height * 0.075), im.width, int(im.height * 0.89)))
        im = im.resize((W, H), Image.LANCZOS)
        sheet.paste(im, (j * W, i * H))
        d.rectangle([j * W, i * H, j * W + 190, i * H + 18], fill=(0, 0, 0))
        d.text((j * W + 4, i * H + 3), "%s %.2f %s" % ("WEB" if j == 0 else "UE", t, part), fill=(255, 220, 0))
sheet.save(args.out, quality=88)
print(args.out, len(pairs))
