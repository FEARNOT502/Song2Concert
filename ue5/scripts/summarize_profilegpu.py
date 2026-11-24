"""Summarise UE ProfileGPU dumps in a log: for each profile, the events whose inclusive GPU time is at least
--min ms, indented by depth (relative to RenderGraphExecute), with their exclusive time.

  python ue5/scripts/summarize_profilegpu.py <log> [--min 0.2] [--depth 4]
"""
import argparse
import re
import sys

ap = argparse.ArgumentParser()
ap.add_argument("log")
ap.add_argument("--min", type=float, default=0.2)
ap.add_argument("--depth", type=int, default=4)
args = ap.parse_args()

row = re.compile(r"┃(.*?)┃(.*?)┃( *)(\S.*?)\s*┃\s*$")
ms = re.compile(r"([\d.]+) ms")
label = re.compile(r"ProfileGPU at song ([\d.]+) s \(section (\d)\)")

lines = open(args.log, encoding="utf-8", errors="replace").read().splitlines()
out = sys.stdout
cur, base = None, None
for line in lines:
    m = label.search(line)
    if m:
        cur, base = m.group(0), None
        out.write("\n== %s\n" % cur)
        continue
    if cur is None or "┃" not in line:
        continue
    r = row.search(line)
    if not r:
        continue
    ex, inc, pad, name = r.groups()
    e, i = ms.search(ex), ms.search(inc)
    if not e or not i:
        continue
    depth = len(pad) // 3
    if name.startswith("RenderGraphExecute - /ViewFamilies"):
        base = depth
    if base is None or depth <= base:
        continue
    rel = depth - base
    if rel <= args.depth and float(i.group(1)) >= args.min:
        out.write("%s%-60s incl %6.3f  excl %6.3f\n" % ("  " * (rel - 1), name[:60], float(i.group(1)), float(e.group(1))))
