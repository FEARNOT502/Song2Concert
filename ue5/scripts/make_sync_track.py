"""A 90 s, 44.1 kHz stereo test track for the sync probe: band-limited noise bursts of random length and spacing
(no period, so a cross-correlation has one peak), at a moderate level.

  python ue5/scripts/make_sync_track.py <out.wav>
"""
import sys
import wave

import numpy as np
from scipy.signal import butter, sosfilt

rate, seconds = 44100, 90
rng = np.random.default_rng(20261124)
x = np.zeros(rate * seconds)
t = 0.5
while t < seconds - 1:
    n = int(rng.uniform(0.04, 0.35) * rate)
    i = int(t * rate)
    env = np.hanning(n)
    x[i:i + n] += rng.standard_normal(n) * env * rng.uniform(0.3, 1.0)
    t += rng.uniform(0.08, 0.6)
x = sosfilt(butter(4, [80, 6000], btype="band", fs=rate, output="sos"), x)
x *= 0.35 / np.max(np.abs(x))
pcm = (np.stack([x, x], axis=1) * 32767).astype(np.int16)
with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(pcm.tobytes())
print(sys.argv[1], seconds, "s")
