"""Compare the web and UE Tokyo Dome seat silhouettes from A25 row 6 seat 4.

  python -I docs/ue5/compare_dome_seat_masks.py

Inputs in .ue5-local/captures/dome-seats: web-mask.png (2560x1440, near seats white on black, from
docs/ue5/export-dome-seats.mjs) and ue-basecolor.png (1280x720 BaseColor view of /Game/Dev/DomeSeats,
nothing but seats, so any non-black pixel is a seat). Writes mask-overlay.png
(red = UE only, green = web only, yellow = both).
"""

import json
import os
import sys

import numpy as np
from PIL import Image

DIR = os.path.join(os.path.dirname(__file__), "..", "..", ".ue5-local", "captures", "dome-seats")


def main():
    web = Image.open(os.path.join(DIR, "web-mask.png")).convert("L").resize((1280, 720), Image.BOX)
    web = np.asarray(web) > 127
    ue = np.asarray(Image.open(os.path.join(DIR, "ue-basecolor.png")).convert("RGB")).max(axis=2) > 12
    bands = {"all": slice(0, 720), "stands (y<500)": slice(0, 500), "near rows (y>=500)": slice(500, 720)}
    report = {}
    for name, rows in bands.items():
        u, w = ue[rows], web[rows]
        union = (u | w).sum()
        report[name] = {"iou": round(float((u & w).sum() / union), 4) if union else None,
                        "ue_px": int(u.sum()), "web_px": int(w.sum())}
    # how far the silhouettes are apart: shift UE by up to +-3 px and keep the best IoU
    best = max(((float((np.roll(ue, (dy, dx), (0, 1)) & web).sum() / (np.roll(ue, (dy, dx), (0, 1)) | web).sum()), dy, dx)
                for dy in range(-3, 4) for dx in range(-3, 4)))
    report["best_shift"] = {"iou": round(best[0], 4), "dy": best[1], "dx": best[2]}
    print(json.dumps(report, indent=2))
    Image.fromarray(np.stack([ue * 255, web * 255, np.zeros_like(ue)], -1).astype(np.uint8)).save(
        os.path.join(DIR, "mask-overlay.png"))
    return 0 if report["all"]["iou"] >= 0.9 else 1


sys.exit(main())
