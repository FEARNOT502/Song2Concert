// Capture the web show at given song times, to review the UE port against it (Tokyo Dome GENERAL, A25 row 6
// seat 4). Runs headed Chrome on the GPU so the show plays in real time.
//
//   npm.cmd run build
//   node docs/ue5/capture-web-show.mjs <audio file> <out dir> <t1,t2,...> [--width 1600 --height 900]
//
// Writes web-<song time>-<part>.png (the song time the frame was drawn for, read from the stage's beat tracker).
import { mkdir } from 'node:fs/promises';
import path from 'node:path';
import { openDome } from './web-dome-session.mjs';

const [file, outDir, list] = process.argv.slice(2);
const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? Number(process.argv[i + 1]) : d; };
const times = list.split(',').map(Number).sort((a, b) => a - b);
await mkdir(outDir, { recursive: true });

const { page, close } = await openDome({ headed: true, viewport: { width: arg('--width', 1600), height: arg('--height', 900) } });
try {
  // the song time each frame is drawn for (stage.js passes it to the beat tracker)
  await page.evaluate(() => {
    const b = window.__stage.debug.beat;
    const update = b.update.bind(b);
    window.__songT = NaN;
    b.update = (dt, o) => {
      window.__songT = o.time; window.__part = b.part;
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
    if (await page.evaluate(() => window.__songT > 0.2)) break;
    if (i % 10 === 5) {
      const play = page.getByRole('button', { name: /^(재생|Play)$/ });
      if (await play.count()) await play.first().click({ force: true });
    }
    await page.waitForTimeout(1000);
  }
  try {
    await page.waitForFunction(() => window.__songT > 0.2, undefined, { timeout: 30_000, polling: 100 });
  } catch (e) {
    await page.screenshot({ path: path.join(outDir, 'failed-start.png') });
    console.log('state', JSON.stringify(await page.evaluate(() => ({ songT: window.__songT, part: window.__part, stats: window.__stage.stats?.() }))));
    throw e;
  }
  const shots = [];
  for (const t of times) {
    await page.waitForFunction((x) => window.__songT >= x, t, { timeout: 200_000, polling: 16 });
    const [now, part] = await page.evaluate(() => [window.__songT, window.__part]);
    const name = `web-${now.toFixed(2).padStart(6, '0')}-${part}.png`;
    await page.screenshot({ path: path.join(outDir, name) });
    shots.push(name);
  }
  console.log(shots.join('\n'));
  console.log('sections', JSON.stringify(await page.evaluate(() => window.__sections)));
} finally {
  await close();
}
