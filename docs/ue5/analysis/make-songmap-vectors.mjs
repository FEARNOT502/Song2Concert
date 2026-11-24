// Generates deterministic 22050 Hz mono float32 reference test vectors and Web analyzeSong() JSON outputs.
// Usage: node docs/ue5/analysis/make-songmap-vectors.mjs

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { analyzeSong } from '../../../src/three/songmap.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const OUT_DIR = path.join(__dirname, 'vectors');
const SR = 22050;

// Exact port of src/songMap.js:45-60 waveformPeaks(pcm, slices = 1024)
function waveformPeaks(pcm, slices = 1024) {
  const peaks = new Float32Array(slices);
  const step = pcm.length / slices;
  let top = 1e-6;
  for (let s = 0; s < slices; s++) {
    let p = 0;
    for (let i = Math.floor(s * step), end = Math.floor((s + 1) * step); i < end; i++) {
      const v = Math.abs(pcm[i]);
      if (v > p) p = v;
    }
    peaks[s] = p;
    if (p > top) top = p;
  }
  for (let s = 0; s < slices; s++) peaks[s] /= top;
  return Array.from(peaks);
}

function makeRng(seed) {
  let a = seed >>> 0;
  return () => {
    a |= 0;
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const midiToHz = (m) => 440 * Math.pow(2, (m - 69) / 12);

function addKick(buf, tSec, sr, amp = 0.85) {
  const start = Math.round(tSec * sr);
  const len = Math.round(0.24 * sr);
  let phase = 0;
  for (let i = 0; i < len && start + i < buf.length; i++) {
    if (start + i < 0) continue;
    const t = i / sr;
    const freq = 46 + 110 * Math.exp(-t * 36);
    phase += (2 * Math.PI * freq) / sr;
    const env = Math.exp(-t * 14) * (1 - Math.exp(-t * 400));
    buf[start + i] += amp * env * Math.sin(phase);
  }
}

function addSnare(buf, tSec, sr, amp = 0.55, rng = null) {
  const start = Math.round(tSec * sr);
  const len = Math.round(0.18 * sr);
  const rand = rng || makeRng(start + 17);
  let lp = 0;
  for (let i = 0; i < len && start + i < buf.length; i++) {
    if (start + i < 0) continue;
    const t = i / sr;
    const noise = rand() * 2 - 1;
    lp += 0.25 * (noise - lp); // bright snap around mid-high
    const hp = noise - lp;
    const body = Math.sin(2 * Math.PI * 195 * t) * Math.exp(-t * 28);
    const env = Math.exp(-t * 22);
    buf[start + i] += amp * (0.72 * hp * env + 0.38 * body);
  }
}

function addHat(buf, tSec, sr, amp = 0.22, rng = null) {
  const start = Math.round(tSec * sr);
  const len = Math.round(0.06 * sr);
  const rand = rng || makeRng(start + 99);
  let prev = 0;
  for (let i = 0; i < len && start + i < buf.length; i++) {
    if (start + i < 0) continue;
    const t = i / sr;
    const n = rand() * 2 - 1;
    const hp = n - prev;
    prev = n;
    buf[start + i] += amp * hp * Math.exp(-t * 70);
  }
}

function addChord(buf, tStart, tEnd, midiNotes, sr, amp = 0.2, harmonics = 3) {
  const start = Math.max(0, Math.round(tStart * sr));
  const end = Math.min(buf.length, Math.round(tEnd * sr));
  const dur = Math.max(0.01, (end - start) / sr);
  for (let i = start; i < end; i++) {
    const t = (i - start) / sr;
    const env = Math.min(1, t / 0.015) * Math.min(1, (dur - t) / 0.02);
    let s = 0;
    for (let ni = 0; ni < midiNotes.length; ni++) {
      const f = midiToHz(midiNotes[ni]);
      for (let h = 1; h <= harmonics; h++) {
        if (f * h >= sr * 0.45) break;
        s += Math.sin(2 * Math.PI * f * h * (i / sr)) / (h * h);
      }
    }
    buf[i] += (amp / Math.max(1, midiNotes.length)) * env * s;
  }
}

function softClipInPlace(buf) {
  for (let i = 0; i < buf.length; i++) {
    const v = buf[i];
    if (Math.abs(v) > 0.98) buf[i] = Math.tanh(v);
  }
}

// Vector 1: 120 BPM Kick-Snare Loop (24 bars = 48.0 s)
function gen120BpmKickSnare() {
  const bpm = 120;
  const beatSec = 60 / bpm;
  const bars = 24;
  const n = Math.round(bars * 4 * beatSec * SR);
  const x = new Float32Array(n);
  const rng = makeRng(101);
  const prog = [
    [48, 60, 64, 67], // C maj
    [43, 59, 62, 67], // G maj
    [45, 57, 60, 64], // A min
    [41, 57, 60, 65], // F maj
  ];
  for (let b = 0; b < bars; b++) {
    const barT = b * 4 * beatSec;
    addChord(x, barT, barT + 4 * beatSec, prog[b % prog.length], SR, 0.25, 3);
    for (let beat = 0; beat < 4; beat++) {
      const t = barT + beat * beatSec;
      if (beat === 0 || beat === 2) addKick(x, t, SR, beat === 0 ? 0.9 : 0.72);
      if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.55, rng);
      addHat(x, t, SR, 0.16, rng);
      addHat(x, t + 0.5 * beatSec, SR, 0.12, rng);
    }
  }
  softClipInPlace(x);
  return { name: '01_120bpm_kick_snare', x, desc: '120 BPM 4/4 킥·스네어 + 4마디 코드 루프 (48초)' };
}

// Vector 2: 93 BPM Swing Groove (20 bars ≈ 51.61 s)
function gen93BpmSwing() {
  const bpm = 93;
  const beatSec = 60 / bpm;
  const bars = 20;
  const n = Math.round(bars * 4 * beatSec * SR);
  const x = new Float32Array(n);
  const rng = makeRng(202);
  const prog = [
    [50, 62, 65, 69, 72], // Dm7
    [43, 59, 62, 65, 67], // G7
    [48, 60, 64, 67, 71], // Cmaj7
    [45, 61, 64, 67, 69], // A7
  ];
  const swing = 0.62;
  for (let b = 0; b < bars; b++) {
    const barT = b * 4 * beatSec;
    addChord(x, barT, barT + 2 * beatSec, prog[(b * 2) % prog.length], SR, 0.24, 3);
    addChord(x, barT + 2 * beatSec, barT + 4 * beatSec, prog[(b * 2 + 1) % prog.length], SR, 0.24, 3);
    for (let beat = 0; beat < 4; beat++) {
      const t = barT + beat * beatSec;
      if (beat === 0) addKick(x, t, SR, 0.9);
      if (beat === 2) {
        addKick(x, t, SR, 0.75);
        addKick(x, t + swing * beatSec, SR, 0.55);
      }
      if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.52, rng);
      addHat(x, t, SR, 0.20, rng);
      addHat(x, t + swing * beatSec, SR, 0.24, rng); // swung offbeat
    }
  }
  softClipInPlace(x);
  return { name: '02_93bpm_swing', x, desc: '93 BPM 스윙 셔플 리듬 (약 51.6초)' };
}

// Vector 3: Constant 128 BPM Pop Structure (Intro -> Verse -> Pre -> Chorus -> Verse -> Pre -> Chorus -> Bridge -> Chorus -> Outro, 76 bars = 142.5s)
function genPopStructure() {
  const bpm = 128;
  const beatSec = 60 / bpm;
  const layout = [
    { kind: 'intro', bars: 8 },
    { kind: 'verse', bars: 8 },
    { kind: 'pre', bars: 8 },
    { kind: 'chorus', bars: 8 },
    { kind: 'verse', bars: 8 },
    { kind: 'pre', bars: 8 },
    { kind: 'chorus', bars: 8 },
    { kind: 'bridge', bars: 8 },
    { kind: 'chorus', bars: 8 },
    { kind: 'outro', bars: 4 },
  ];
  const totalBars = layout.reduce((s, q) => s + q.bars, 0);
  const n = Math.round(totalBars * 4 * beatSec * SR);
  const x = new Float32Array(n);
  const rng = makeRng(303);

  const chordsVerse = [[45, 57, 60, 64], [41, 57, 60, 65], [48, 60, 64, 67], [43, 59, 62, 67]];
  const chordsPre = [[41, 57, 60, 65], [43, 59, 62, 67], [45, 60, 64, 69], [43, 59, 62, 67]];
  const chordsChorus = [[48, 60, 64, 67, 72], [43, 59, 62, 67, 71], [45, 57, 60, 64, 69], [41, 57, 60, 65, 69]];
  const chordsBridge = [[50, 62, 65, 69], [41, 57, 60, 65], [48, 60, 64, 67], [43, 59, 62, 67]];

  let curBar = 0;
  for (const seg of layout) {
    for (let lb = 0; lb < seg.bars; lb++) {
      const b = curBar + lb;
      const barT = b * 4 * beatSec;
      const progIdx = lb % 4;
      if (seg.kind === 'intro') {
        addChord(x, barT, barT + 4 * beatSec, chordsBridge[progIdx], SR, 0.05, 1);
      } else if (seg.kind === 'verse') {
        addChord(x, barT, barT + 4 * beatSec, chordsVerse[progIdx], SR, 0.22, 3);
        for (let beat = 0; beat < 4; beat++) {
          const t = barT + beat * beatSec;
          if (beat === 0 || beat === 2) addKick(x, t, SR, 0.55);
          if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.35, rng);
          addHat(x, t, SR, 0.10, rng);
        }
      } else if (seg.kind === 'pre') {
        const ramp = 0.35 + 0.55 * (lb / Math.max(1, seg.bars - 1));
        addChord(x, barT, barT + 4 * beatSec, chordsPre[progIdx], SR, 0.26 * ramp + 0.14, 4);
        for (let beat = 0; beat < 4; beat++) {
          const t = barT + beat * beatSec;
          addKick(x, t, SR, 0.45 * ramp + 0.2);
          if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.45 * ramp, rng);
          addHat(x, t + 0.5 * beatSec, SR, 0.18 * ramp, rng);
        }
      } else if (seg.kind === 'chorus') {
        addChord(x, barT, barT + 4 * beatSec, chordsChorus[progIdx], SR, 0.52, 6);
        for (let beat = 0; beat < 4; beat++) {
          const t = barT + beat * beatSec;
          addKick(x, t, SR, 0.95);
          if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.72, rng);
          addHat(x, t, SR, 0.26, rng);
          addHat(x, t + 0.5 * beatSec, SR, 0.26, rng);
        }
      } else if (seg.kind === 'bridge') {
        addChord(x, barT, barT + 4 * beatSec, chordsBridge[progIdx], SR, 0.14, 2);
        addKick(x, barT, SR, 0.32);
      } else if (seg.kind === 'outro') {
        const fade = 1 - lb / Math.max(1, seg.bars);
        addChord(x, barT, barT + 4 * beatSec, chordsBridge[progIdx], SR, 0.05 * Math.max(0.2, fade), 1);
      }
    }
    curBar += seg.bars;
  }
  softClipInPlace(x);
  return { name: '03_pop_structure_sections', x, desc: '128 BPM 고정 템포 팝 구조 (Intro/Verse/Pre/Chorus/Bridge/Outro, 142.5초)' };
}

// Vector 4: Silence / Ultra-short fallback (< 64 spectrum frames, 1.0 s)
function genShortSilenceFallback() {
  const n = Math.round(1.0 * SR);
  const x = new Float32Array(n);
  // Subtle single click at 0.2s so waveformPeaks isn't degenerate all-zero while S.nf < 64
  addKick(x, 0.2, SR, 0.05);
  return { name: '04_short_silence_fallback', x, desc: '1.0초 극단적 짧은 신호 (nf < 64 축약 경로)' };
}

// Vector 5: 140 BPM 4-Minute Song (140 bars = 240.0 s exact)
function gen140Bpm4Min() {
  const bpm = 140;
  const beatSec = 60 / bpm;
  const layout = [
    { kind: 'intro', bars: 8 },
    { kind: 'verse', bars: 16 },
    { kind: 'pre', bars: 8 },
    { kind: 'chorus', bars: 16 },
    { kind: 'verse', bars: 16 },
    { kind: 'pre', bars: 8 },
    { kind: 'chorus', bars: 16 },
    { kind: 'solo', bars: 16 },
    { kind: 'chorus', bars: 24 },
    { kind: 'outro', bars: 12 },
  ]; // 140 bars * 4 beats / 140 bpm = 4.000 minutes = 240.0 s
  const totalBars = layout.reduce((s, q) => s + q.bars, 0);
  const n = Math.round(totalBars * 4 * beatSec * SR);
  const x = new Float32Array(n);
  const rng = makeRng(505);

  const chordsV = [[52, 64, 67, 71], [48, 60, 64, 67], [50, 62, 66, 69], [47, 59, 62, 66]];
  const chordsP = [[48, 60, 64, 67], [50, 62, 66, 69], [52, 64, 67, 71], [47, 59, 63, 66]];
  const chordsC = [[55, 67, 71, 74], [50, 62, 66, 69], [52, 64, 67, 71], [48, 60, 64, 67]];
  const chordsS = [[69, 72, 76, 79], [67, 71, 74, 79], [66, 69, 74, 78], [64, 67, 71, 76]];

  let curBar = 0;
  for (const seg of layout) {
    for (let lb = 0; lb < seg.bars; lb++) {
      const b = curBar + lb;
      const barT = b * 4 * beatSec;
      const idx = lb % 4;
      if (seg.kind === 'intro' || seg.kind === 'outro') {
        addChord(x, barT, barT + 4 * beatSec, chordsV[idx], SR, 0.06, 1);
      } else if (seg.kind === 'verse') {
        for (let beat = 0; beat < 4; beat++) {
          const t = barT + beat * beatSec;
          addChord(x, t, t + 0.72 * beatSec, chordsV[idx], SR, 0.24, 3);
          addKick(x, t, SR, 0.65);
          if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.38, rng);
          addHat(x, t, SR, 0.14, rng);
        }
      } else if (seg.kind === 'pre') {
        for (let beat = 0; beat < 4; beat++) {
          const t = barT + beat * beatSec;
          addChord(x, t, t + 0.72 * beatSec, chordsP[idx], SR, 0.32, 4);
          addKick(x, t, SR, 0.72);
          addSnare(x, t + 0.5 * beatSec, SR, 0.28, rng);
        }
      } else if (seg.kind === 'chorus') {
        for (let beat = 0; beat < 4; beat++) {
          const t = barT + beat * beatSec;
          addChord(x, t, t + 0.85 * beatSec, chordsC[idx], SR, 0.55, 6);
          addKick(x, t, SR, 0.96);
          if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.72, rng);
          addHat(x, t, SR, 0.24, rng);
          addHat(x, t + 0.5 * beatSec, SR, 0.24, rng);
        }
      } else if (seg.kind === 'solo') {
        // Solo: high melody range, low-end pulled back
        for (let beat = 0; beat < 4; beat++) {
          const t = barT + beat * beatSec;
          addChord(x, t, t + 0.72 * beatSec, chordsS[idx], SR, 0.36, 5);
          if (beat === 1 || beat === 3) addSnare(x, t, SR, 0.45, rng);
          addHat(x, t, SR, 0.20, rng);
          addHat(x, t + 0.5 * beatSec, SR, 0.18, rng);
        }
      }
    }
    curBar += seg.bars;
  }
  softClipInPlace(x);
  return { name: '05_140bpm_4min', x, desc: '140 BPM 4분(240초) 풀랭스 멀티섹션 합성 곡' };
}

// Vector 6: Short 6-second groove (nb < 8 fallback path even when nf >= 64)
function genShortBeatsFallback() {
  const bpm = 120;
  const beatSec = 60 / bpm;
  const n = Math.round(6.0 * SR);
  const x = new Float32Array(n);
  const rng = makeRng(606);
  for (let i = 0; i < 12; i++) {
    const t = i * beatSec;
    addKick(x, t, SR, 0.8);
    if (i % 2 === 1) addSnare(x, t, SR, 0.5, rng);
  }
  softClipInPlace(x);
  return { name: '06_short_6sec_fallback', x, desc: '6.0초 단편 (beat < 16 또는 bar < 8 축약 경로)' };
}

fs.mkdirSync(OUT_DIR, { recursive: true });

const generators = [
  gen120BpmKickSnare,
  gen93BpmSwing,
  genPopStructure,
  genShortSilenceFallback,
  gen140Bpm4Min,
  genShortBeatsFallback,
];

const manifest = [];
for (const make of generators) {
  const { name, x, desc } = make();
  const t0 = performance.now();
  const map = analyzeSong(x, SR);
  const peaks = waveformPeaks(x, 1024);
  const ms = +(performance.now() - t0).toFixed(2);

  const rawPath = path.join(OUT_DIR, `${name}.raw`);
  const jsonPath = path.join(OUT_DIR, `${name}.json`);

  fs.writeFileSync(rawPath, Buffer.from(x.buffer, x.byteOffset, x.byteLength));
  const payload = {
    name,
    description: desc,
    sampleRate: SR,
    numSamples: x.length,
    ...map,
    peaks,
  };
  fs.writeFileSync(jsonPath, JSON.stringify(payload, null, 2));

  manifest.push(name);
  const roles = map.sections.map((s) => `${s.role}(${s.light})`).join(',');
  console.log(
    `[VEC] ${name}: samples=${x.length} dur=${map.dur.toFixed(3)}s bpm=${map.bpm.toFixed(2)} ` +
    `beats=${map.beats.length} downbeats=${map.downbeats.length} kicks=${map.kicks.length} ` +
    `sections=${map.sections.length} [${roles}] peaks=${peaks.length} (${ms} ms)`
  );
}

fs.writeFileSync(path.join(OUT_DIR, 'manifest.json'), JSON.stringify(manifest, null, 2));
console.log(`[DONE] Generated ${manifest.length} vectors in ${OUT_DIR}`);
