"""Frame-to-frame noise in a run of game-window captures of a frozen scene (Run-Packaged.ps1 -Shots with
-S2CFreezeAt): per pixel, the standard deviation of luminance over the shots. Writes a heat map (bright = flicker)
next to the first shot and prints the mean noise over the whole frame and over named regions.

  python ue5/scripts/temporal_noise.py <run dir> [--name heat.png]
"""
import argparse
import glob
import os

import numpy as np
from PIL import Image

ap = argparse.ArgumentParser()
ap.add_argument("run")
ap.add_argument("--name", default="noise-heat.png")
args = ap.parse_args()

shots = sorted(glob.glob(os.path.join(args.run, "printwindow-*.png")))
frames = np.stack([np.asarray(Image.open(p).convert("RGB"), dtype=np.float32) / 255.0 for p in shots])
lum = frames @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
std = lum.std(axis=0)
h, w = std.shape
# the stat-unit text at the top right is not scene
std[: int(h * 0.33), int(w * 0.9):] = 0
# regions as fractions of the QHD frame at the A25 camera
regions = {
    "frame": (0, 0, 1, 1),
    "stage props (deck, equipment)": (0.40, 0.52, 0.60, 0.60),
    "back wall / drapes": (0.32, 0.36, 0.68, 0.53),
    "trusses above stage": (0.25, 0.30, 0.75, 0.38),
    "roof": (0.10, 0.0, 0.90, 0.25),
    "crowd near": (0.0, 0.65, 1, 1),
}
for name, (x0, y0, x1, y1) in regions.items():
    r = std[int(y0 * h): int(y1 * h), int(x0 * w): int(x1 * w)]
    print("%-32s mean %.4f  p99 %.4f  >0.02: %5.2f %%" % (name, r.mean(), np.percentile(r, 99), 100 * (r > 0.02).mean()))
heat = np.clip(std / 0.05, 0, 1)
img = (np.stack([heat, heat * 0.6, heat * 0.2], axis=-1) * 255).astype(np.uint8)
out = os.path.join(args.run, args.name)
Image.fromarray(img).save(out)
print("shots %d, heat map %s" % (len(shots), out))
