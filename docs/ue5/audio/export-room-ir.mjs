// Per-room IRs for the UE port: node docs/ue5/audio/export-room-ir.mjs <audio venue id> [basename]
// (export-dome-ir.mjs, for any room the web synthesizes: arena, stadium, gymnastic-arena, gymnastic-arena-360, theater, club)
import assert from 'node:assert/strict';
import { mkdir, writeFile } from 'node:fs/promises';
import { synthesizeIR, venueSeed } from '../../../src/audio/impulse.js';
import { clarity, earlyDecayTime, energy, octaveBand, reverbTimeByBand } from '../../../src/audio/iranalysis.js';
import { AIR_M, BANDS, MATERIALS, SCATTERING, SPEED_OF_SOUND, midRT } from '../../../src/audio/roomacoustics.js';
import { DIRECTIVITY, DIRECTIVITY_Q, FILL_HANGS, RIG_POWER, VENUE_ROOMS, listeningDistance, sourcePositions } from '../../../src/audio/venuerooms.js';

const venueId = process.argv[2] ?? 'dome';   // the web's audio venue (data.js audioVenueForMode: KSPO 360 is gymnastic-arena-360)
const sampleRate = 48_000; // scripts/verify-ir.mjs:18,67–68
const seed = venueSeed(venueId);
const ir = synthesizeIR({ venueId, sampleRate, seed });
const room = VENUE_ROOMS[venueId];
const output = new URL('../../../.ue5-local/export/ir/', import.meta.url);
const basename = process.argv[3] ?? venueId;

// Source first, then ear: src/audio/impulse.js:395–429; scripts/verify-ir.mjs:69–73.
const channelOrder = ['L→L', 'L→R', 'R→L', 'R→R'];
assert.equal(ir.channels.length, channelOrder.length);
for (const channel of ir.channels) assert.equal(channel.length, ir.length);

function levelStats(samples) {
  let peak = 0;
  for (const value of samples) {
    assert(Number.isFinite(value), 'Non-finite IR sample');
    peak = Math.max(peak, Math.abs(value));
  }
  return { peak, rms: Math.sqrt(energy(samples) / samples.length) };
}

function floatWave(channels, rate) {
  const frames = channels[0].length;
  const bytesPerSample = 4;
  const blockAlign = channels.length * bytesPerSample;
  const data = Buffer.allocUnsafe(frames * blockAlign);
  let offset = 0;
  for (let frame = 0; frame < frames; frame++) {
    for (const samples of channels) {
      data.writeFloatLE(samples[frame], offset);
      offset += bytesPerSample;
    }
  }

  const extensible = channels.length > 2;
  const fmt = Buffer.alloc(extensible ? 40 : 18);
  fmt.writeUInt16LE(extensible ? 0xfffe : 3, 0);
  fmt.writeUInt16LE(channels.length, 2);
  fmt.writeUInt32LE(rate, 4);
  fmt.writeUInt32LE(rate * blockAlign, 8);
  fmt.writeUInt16LE(blockAlign, 12);
  fmt.writeUInt16LE(32, 14);
  if (extensible) {
    fmt.writeUInt16LE(22, 16);
    fmt.writeUInt16LE(32, 18);
    // The matrix channels have no loudspeaker positions. Keep the channel mask zero.
    const ieeeFloat = Buffer.from('0300000000001000800000aa00389b71', 'hex');
    ieeeFloat.copy(fmt, 24);
  }
  const fact = Buffer.alloc(4);
  fact.writeUInt32LE(frames);
  const payload = Buffer.concat([Buffer.from('WAVE'), riffChunk('fmt ', fmt), riffChunk('fact', fact), riffChunk('data', data)]);
  return riffChunk('RIFF', payload);
}

function riffChunk(tag, body) {
  const header = Buffer.alloc(8);
  header.write(tag, 0, 'ascii');
  header.writeUInt32LE(body.length, 4);
  return Buffer.concat([header, body]);
}

const [ll, lr, rl, rr] = ir.channels;
const left = Float32Array.from(ll, (value, frame) => value + rl[frame]);
const right = Float32Array.from(lr, (value, frame) => value + rr[frame]);
const settled = ir.metrics.gap + ir.metrics.tMix;
const rt60Left = reverbTimeByBand(left, sampleRate, settled);
const rt60Right = reverbTimeByBand(right, sampleRate, settled);
const mean = (a, b) => (a + b) / 2;
const measuredMid = (rt60Left[2] + rt60Left[3] + rt60Right[2] + rt60Right[3]) / 4;
const modelMid = midRT(ir.metrics.rts);
const edt = mean(earlyDecayTime(left, sampleRate), earlyDecayTime(right, sampleRate));
const c80 = mean(clarity(left, sampleRate, 80, 1), clarity(right, sampleRate, 80, 1));

const direct = new Float32Array(ir.length);
direct[0] = 1;
const byOctave = BANDS.map((centerHz, index) => {
  const bandL = octaveBand(left, sampleRate, centerHz);
  const bandR = octaveBand(right, sampleRate, centerHz);
  const directEnergy = energy(octaveBand(direct, sampleRate, centerHz));
  return {
    centerHz,
    modelRt60Seconds: ir.metrics.rts[index],
    measuredRt60Seconds: mean(rt60Left[index], rt60Right[index]),
    edtSeconds: mean(earlyDecayTime(bandL, sampleRate), earlyDecayTime(bandR, sampleRate)),
    c80Db: mean(clarity(bandL, sampleRate, 80, directEnergy), clarity(bandR, sampleRate, 80, directEnergy)),
  };
});

const materialNames = new Set([...Object.values(room.surfaces), ...room.absorbers.map(({ material }) => material)]);
const metadata = {
  venueId,
  mode: 'general',
  seed,
  sampleRateHz: sampleRate,
  frames: ir.length,
  durationSeconds: ir.length / sampleRate,
  channelCount: ir.channels.length,
  channelOrder,
  encoding: 'IEEE float32 little-endian, frame-interleaved, raw wet impulse response',
  channelStats: ir.channels.map((samples, index) => ({ index, route: channelOrder[index], ...levelStats(samples) })),
  synthesis: {
    room,
    mainHangsMeters: sourcePositions(venueId),
    fillHangs: FILL_HANGS[venueId],
    listeningDistanceMeters: listeningDistance(venueId),
    usesSelectedVisualSeat: false,
    octaveCentersHz: BANDS,
    absorptionByMaterial: Object.fromEntries([...materialNames].map((name) => [name, MATERIALS[name]])),
    scatteringByMaterial: Object.fromEntries([...materialNames].map((name) => [name, SCATTERING[name]])),
    airAbsorptionPerMeter: AIR_M,
    speedOfSoundMps: SPEED_OF_SOUND,
    imageSourceMaxOrder: 4,
    directivity: DIRECTIVITY[venueId],
    directivityQ: DIRECTIVITY_Q[venueId],
    rigPower: RIG_POWER[venueId],
    mixingTimeSeconds: ir.metrics.tMix,
    initialBoundaryGapSeconds: ir.metrics.gap,
    targetReverberantEnergyRatio: ir.metrics.targetRev,
    convolverNormalize: false,
  },
  analysis: {
    input: 'Centered unit source, wet ears ch0+ch2 and ch1+ch3, mean of the ears',
    rt60FitStartSeconds: settled,
    modelMidRt60Seconds: modelMid,
    measuredMidRt60Seconds: measuredMid,
    edtSeconds: edt,
    c80Db: c80,
    octaveC80Direct: 'Add the energy of the unit impulse filtered through the same octave band to the early wet energy',
    byOctave,
  },
  sources: {
    sampleRate: ['scripts/verify-ir.mjs:18', 'src/audio/engine.js:143–150,264–275', 'src/audio/impulse.js:505–509'],
    synthesis: ['src/audio/impulse.js:370–501,512', 'src/audio/venuerooms.js:363–375,415–435,501–506,578–586', 'src/audio/roomacoustics.js:26–32,39–103'],
    wetMatrix: ['src/audio/impulse.js:395–429', 'src/audio/graph.js:705–722,902–915', 'scripts/verify-ir.mjs:68–73'],
    analysis: ['scripts/verify-ir.mjs:67–96', 'src/audio/iranalysis.js:41–85,146–170'],
  },
};

await mkdir(output, { recursive: true });
const files = [
  // the UE decoder takes exactly 240000 frames (S2CAudioDecode.cpp ReadSamples): a shorter room's tail padded with silence
  [`${basename}.wav`, floatWave(ir.channels.map((c) => { const out = new Float32Array(Math.max(240000, c.length)); out.set(c); return out; }), sampleRate)],
  ...ir.channels.map((samples, index) => [`${basename}-ch${index}.wav`, floatWave([samples], sampleRate)]),
  [`${basename}.json`, Buffer.from(`${JSON.stringify(metadata, null, 2)}\n`)],
];

console.log(`${venueId} | ${sampleRate} Hz | ${ir.channels.length} channels | ${ir.length} frames | ${metadata.durationSeconds.toFixed(2)} s | seed ${seed}`);
console.log(`Mid RT60: model ${modelMid.toFixed(2)} s -> measured ${measuredMid.toFixed(2)} s | EDT ${edt.toFixed(2)} s | C80 ${c80.toFixed(2)} dB`);
for (const { index, route, peak, rms } of metadata.channelStats) {
  console.log(`  ch${index} ${route}: peak ${peak.toFixed(8)}, RMS ${rms.toFixed(8)}`);
}
for (const [name, content] of files) {
  await writeFile(new URL(name, output), content);
  console.log(`  .ue5-local/export/ir/${name} (${content.length} bytes)`);
}
