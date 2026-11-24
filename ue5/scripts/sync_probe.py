"""Light/sound sync from a -S2CSyncProbe=<dir> run (S2CSyncProbe.cpp).

The probe recorded what Windows sent to the default output (WASAPI loopback, each packet stamped with its QPC
time) and, every frame, the song time the show's lights used. For windows spread over the run this script finds,
by cross-correlation against the source file, which song position was being output at a known QPC time, and
compares it with the lights' song time at that moment:

    error = lights' song time - output song time        (> 0: the lights run ahead of the sound)

  python ue5/scripts/sync_probe.py <probe dir> <source wav> [--window 0.5] [--every 2.0]
"""
import argparse
import csv
import json
import os
import wave

import numpy as np
from scipy.signal import fftconvolve, resample_poly

ap = argparse.ArgumentParser()
ap.add_argument("dir")
ap.add_argument("source")
ap.add_argument("--window", type=float, default=0.5)
ap.add_argument("--every", type=float, default=2.0)
ap.add_argument("--search", type=float, default=0.25, help="+- seconds searched around the lights' song time")
args = ap.parse_args()

meta = json.load(open(os.path.join(args.dir, "loopback.json")))
if meta.get("error"):
    raise SystemExit("probe error: " + meta["error"])
rate = meta["rate"]
loop = np.fromfile(os.path.join(args.dir, "loopback.f32"), dtype=np.float32)
stamps = np.array(meta["stamps"], dtype=np.float64)          # (first sample index, qpc s)
frames = np.array([[float(r["qpc_s"]), float(r["song_s"]), int(r["playing"]), float(r.get("lead_s", 0) or 0)]
                   for r in csv.DictReader(open(os.path.join(args.dir, "frames.csv")))])

with wave.open(args.source) as w:
    sr, ch, width = w.getframerate(), w.getnchannels(), w.getsampwidth()
    raw = w.readframes(w.getnframes())
dtype = {2: np.int16, 4: np.int32}[width]
src = np.frombuffer(raw, dtype=dtype).astype(np.float64).reshape(-1, ch).mean(axis=1) / float(np.iinfo(dtype).max)
if sr != rate:
    g = np.gcd(sr, rate)
    src = resample_poly(src, rate // g, sr // g)


def qpc_of(index):
    """QPC seconds of a loopback sample: from the packet it is in (packets are contiguous within one)."""
    k = np.searchsorted(stamps[:, 0], index, side="right") - 1
    return stamps[k, 1] + (index - stamps[k, 0]) / rate


play = frames[frames[:, 2] == 1]
if len(play) < 2:
    raise SystemExit("no playing frames")
win = int(args.window * rate)
results = []
for centre_q in np.arange(play[0, 0] + 1.0, play[-1, 0] - 1.0, args.every):
    # the loopback window centred on that QPC time
    k = np.searchsorted(stamps[:, 1], centre_q) - 1
    if k < 0:
        continue
    centre_i = int(stamps[k, 0] + (centre_q - stamps[k, 1]) * rate)
    seg = loop[centre_i - win // 2: centre_i + win // 2]
    if len(seg) < win or np.sqrt(np.mean(seg ** 2)) < 1e-4:
        continue
    q = qpc_of(centre_i)
    lights = np.interp(q, play[:, 0], play[:, 1])
    lo = int((lights - args.search) * rate) - win // 2
    hi = int((lights + args.search) * rate) + win // 2
    if lo < 0 or hi > len(src):
        continue
    ref = src[lo:hi]
    corr = fftconvolve(ref, seg[::-1], mode="valid")
    norm = np.sqrt(fftconvolve(ref ** 2, np.ones(win), mode="valid") * np.sum(seg ** 2)) + 1e-12
    c = corr / norm
    j = int(np.argmax(c))
    # parabolic refinement of the peak
    if 0 < j < len(c) - 1:
        a, b, d = c[j - 1], c[j], c[j + 1]
        j = j + 0.5 * (a - d) / (a - 2 * b + d)
    output_song = (lo + j + win / 2) / rate
    lead = np.interp(q, play[:, 0], play[:, 3])
    # the clock: the audio player's song time (lights' time without the display lead) against the output
    results.append((lights, output_song, (lights - lead - output_song) * 1000.0, float(c.max()), lead * 1000.0))

r = np.array(results)
good = r[r[:, 3] > 0.5]
print("windows %d (correlation > 0.5: %d)" % (len(r), len(good)))
if len(good):
    e = good[:, 2]
    print("audio clock - output: mean %+.2f ms, median %+.2f ms, sd %.2f ms, min %+.2f, max %+.2f, |err| <= 5 ms in %.0f %%"
          % (e.mean(), np.median(e), e.std(), e.min(), e.max(), 100 * np.mean(np.abs(e) <= 5)))
    print("display lead added to the lights: mean %.2f ms (min %.2f, max %.2f)" % (good[:, 4].mean(), good[:, 4].min(), good[:, 4].max()))
with open(os.path.join(args.dir, "sync.csv"), "w") as f:
    f.write("lights_song_s,output_song_s,clock_error_ms,correlation,display_lead_ms\n")
    for row in results:
        f.write("%.4f,%.4f,%.3f,%.3f,%.2f\n" % row)
