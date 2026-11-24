"""Compare UE and web seat renders in .ue5-local/captures/seat-compare.

  python -I docs/ue5/compare_seat_renders.py

Seat pixels are the blue-dominant pixels inside the seat area (the blue +Z marker cube sits
below it and is excluded). Reports silhouette IoU, colour error on shared seat pixels, and how
close the rendered base colours are to the GLB COLOR_0 values encoded to sRGB.
"""

import json
import os
import struct
import sys

import numpy as np
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DIR = os.path.join(ROOT, ".ue5-local", "captures", "seat-compare")
GLB = os.path.join(ROOT, "public", "assets", "tokyo-dome-general-seat.glb")
SEAT_BOX = (420, 220, 900, 500)  # x0, y0, x1, y1 around the three seats, above the +Z marker


def load(name):
    return np.asarray(Image.open(os.path.join(DIR, name)).convert("RGB")).astype(np.int32)


def seat_mask(img):
    r, g, b = img[..., 0], img[..., 1], img[..., 2]
    mask = (b > r + 25) & (b > g + 10)
    box = np.zeros_like(mask)
    x0, y0, x1, y1 = SEAT_BOX
    box[y0:y1, x0:x1] = True
    return mask & box


def source_srgb():
    data = open(GLB, "rb").read()
    jlen = struct.unpack_from("<I", data, 12)[0]
    gltf = json.loads(data[20:20 + jlen])
    blob = data[20 + jlen + 8:]
    acc = gltf["accessors"][gltf["meshes"][0]["primitives"][0]["attributes"]["COLOR_0"]]
    view = gltf["bufferViews"][acc["bufferView"]]
    vals = struct.unpack_from("<%df" % (acc["count"] * 3), blob, view.get("byteOffset", 0))
    cols = {tuple(round(v, 6) for v in vals[i:i + 3]) for i in range(0, len(vals), 3)}
    enc = lambda c: 255 * (12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055)
    return np.array(sorted({tuple(round(enc(v)) for v in c) for c in cols}))


def nearest_error(img, mask, palette):
    px = img[mask][:, None, :]
    d = np.abs(px - palette[None, :, :]).max(axis=2).min(axis=1)
    return {"median": float(np.median(d)), "p95": float(np.percentile(d, 95))}


def main():
    ue, web = load("ue-basecolor.png"), load("web-basecolor.png")
    mu, mw = seat_mask(ue), seat_mask(web)
    both = mu & mw
    diff = np.abs(ue[both] - web[both]).max(axis=1)
    palette = source_srgb()
    report = {
        "seat_pixels": {"ue": int(mu.sum()), "web": int(mw.sum()), "shared": int(both.sum())},
        "silhouette_iou": float(both.sum() / (mu | mw).sum()),
        "shared_pixel_max_channel_diff": {"median": float(np.median(diff)), "p95": float(np.percentile(diff, 95))},
        "source_colors_srgb": palette.tolist(),
        "ue_error_to_source_srgb": nearest_error(ue, mu, palette),
        "web_error_to_source_srgb": nearest_error(web, mw, palette),
    }
    print(json.dumps(report, indent=2))
    Image.fromarray(np.stack([mu * 255, mw * 255, np.zeros_like(mu, dtype=np.int32)], -1).astype(np.uint8)).save(
        os.path.join(DIR, "silhouette-overlay.png"))  # red = UE only, green = web only, yellow = both
    return 0 if report["silhouette_iou"] > 0.9 and report["ue_error_to_source_srgb"]["median"] <= 6 else 1


sys.exit(main())
