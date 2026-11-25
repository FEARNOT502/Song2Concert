// Capture the web show at given song times, to review the UE port against it (Theater OP SEATING, 1F row 9 seat 23).
// Freeze automatic drawing once the track is analyzed, then render the requested cue times.
//
//   npm.cmd run build
//   node docs/ue5/venues/TheaterOp/capture-web-show.mjs <audio file> <out dir> <t1,t2,...> [--width 896 --height 504]
//
// Writes web-<song time>-<part>.png (the song time the frame was drawn for, read from the stage's beat tracker).
import { mkdir } from 'node:fs/promises';
import path from 'node:path';
import { openTheater } from './web-theater-session.mjs';

const [file, outDir, list] = process.argv.slice(2);
const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? Number(process.argv[i + 1]) : d; };
const times = list.split(',').map(Number).sort((a, b) => a - b);
await mkdir(outDir, { recursive: true });

// This viewport uses the desktop layout and the web app's low renderer preset.
const viewport = { width: arg('--width', 896), height: arg('--height', 504) };
const { page, close } = await openTheater({ port: 5257, pauseAfterLoad: true, viewport });
try {
  const cameraAspect = await page.evaluate(() => window.__stage.debug.pipe.camera.aspect);
  if (Math.abs(cameraAspect - 16 / 9) > 0.001) throw new Error('Expected a desktop 16:9 theater canvas, got ' + cameraAspect);
  // the song time each frame is drawn for (stage.js passes it to the beat tracker)
  await page.evaluate(() => {
    const debug = window.__stage.debug;
    const b = debug.beat;
    const update = b.update.bind(b);
    window.__songT = NaN;
    b.update = (dt, o) => {
      if (o.playing && o.map && Number.isFinite(o.time)) window.__trackReady = true;
      if (Number.isFinite(window.__captureTime)) o = { ...o, time: window.__captureTime, playing: true };
      window.__songT = o.time;
      if (o.map && !window.__sections) window.__sections = o.map.sections.map((s) => ({ start: +s.start.toFixed(3), end: +s.end.toFixed(3), light: s.light, role: s.role }));
      return update(dt, o);
    };
  });
  // the stage's "Drop a FLAC / WAV" opens the file chooser (or the Add music dialog, whose drop zone does)
  // real (trusted) clicks: the audio context only starts on a user gesture
  // the button opens "Add music": the file into its hidden input, then Play
  await page.getByRole('button', { name: /Drop a FLAC \/ WAV to begin/i }).click({ force: true });
  await page.locator('input[type=file]').first().waitFor({ state: 'attached', timeout: 15_000 });
  await page.locator('input[type=file]').first().setInputFiles(path.resolve(file));
  await page.getByRole('button', { name: /^Play( now)?$/ }).click({ force: true, timeout: 30_000 });
  // the song time reaches the tracker once the song map is ready; start playback if autoplay did not
  for (let i = 0; i < 40; i++) {
    if (await page.evaluate(() => {
      window.__stage.debug.drawFrame(0.1);
      return window.__trackReady;
    })) break;
    if (i % 10 === 5) {
      const play = page.getByRole('button', { name: /^(재생|Play)$/ });
      if (await play.count()) await play.first().click({ force: true });
    }
    await page.waitForTimeout(1000);
  }
  try {
    await page.waitForFunction(() => window.__trackReady, undefined, { timeout: 30_000, polling: 100 });
  } catch (e) {
    await page.screenshot({ path: path.join(outDir, 'failed-start.png') });
    console.log('state', JSON.stringify(await page.evaluate(() => ({ songT: window.__songT, part: window.__part, stats: window.__stage.stats?.() }))));
    throw e;
  }
  // The debug URL exposes the stage API; hide its diagnostic overlay in the evidence.
  const stats = page.getByText('gpu ms', { exact: true });
  if (await stats.count()) await stats.evaluate((label) => { label.parentElement.parentElement.hidden = true; });
  const shots = [];
  for (const t of times) {
    const [now, part] = await page.evaluate((time) => {
      const debug = window.__stage.debug;
      window.__captureTime = time - 0.08;
      debug.drawFrame(0.75);
      window.__captureTime = time;
      debug.drawFrame(0.08);
      return [window.__songT, debug.beat.part];
    }, t);
    const name = `web-${now.toFixed(2).padStart(6, '0')}-${part}.png`;
    await page.screenshot({ path: path.join(outDir, name) });
    shots.push(name);
  }
  console.log(shots.join('\n'));
  console.log('sections', JSON.stringify(await page.evaluate(() => window.__sections)));
} finally {
  await close();
}
