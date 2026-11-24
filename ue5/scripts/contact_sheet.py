"""A labelled contact sheet of the PNGs in a folder (sorted by name), for reviewing a run of show captures.

  python ue5/scripts/contact_sheet.py <dir> <out.jpg> [--cols 4] [--width 480] [--glob "*.png"]
"""
import argparse
import glob
import os

from PIL import Image, ImageDraw

ap = argparse.ArgumentParser()
ap.add_argument("dir")
ap.add_argument("out")
ap.add_argument("--cols", type=int, default=4)
ap.add_argument("--width", type=int, default=480)
ap.add_argument("--glob", default="*.png")
args = ap.parse_args()

files = sorted(glob.glob(os.path.join(args.dir, args.glob)))
ims = [Image.open(f).convert("RGB") for f in files]
w = args.width
h = int(w * ims[0].height / ims[0].width)
rows = (len(ims) + args.cols - 1) // args.cols
sheet = Image.new("RGB", (w * args.cols, h * rows), (0, 0, 0))
d = ImageDraw.Draw(sheet)
for i, (f, im) in enumerate(zip(files, ims)):
    x, y = (i % args.cols) * w, (i // args.cols) * h
    sheet.paste(im.resize((w, h), Image.LANCZOS), (x, y))
    d.rectangle([x, y, x + 200, y + 18], fill=(0, 0, 0))
    d.text((x + 4, y + 3), os.path.splitext(os.path.basename(f))[0], fill=(255, 220, 0))
sheet.save(args.out, quality=90)
print(args.out, len(ims))
