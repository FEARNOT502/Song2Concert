// Capture the web show for Stadium at given song times to compare side by side with UE.
//
//   npm.cmd run build
//   node docs/ue5/venues/stadium/capture-stadium-web-show.mjs <audio file> <out dir> <t1,t2,...> [--mode general|360] [--width 1600 --height 900]
import { mkdir } from 'node:fs/promises';
import path from 'node:path';
import { openVenue } from '../web-venue-session.mjs';

const [file, outDir, list] = process.argv.slice(2);
const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? process.argv[i + 1] : d; };
const mode = arg('--mode', 'general') === '360' ? '360' : 'general';
const times = list.split(',').map(Number).sort((a, b) => a - b);
await mkdir(outDir, { recursive: true });

const { page, close } = await openVenue({
  venueId: 'stadium',
  venueLabel: 'Stadium',
  mode,
  seat: null,
  headed: true,
  viewport: { width: Number(arg('--width', 1600)), height: Number(arg('--height', 900)) },
});
try {
  await page.evaluate(() => {
    const b = window.__stage.debug.beat;
    const update = b.update.bind(b);
    window.__songT = NaN;
    b.update = (dt, o) => {
      window.__songT = o.time;
      window.__part = b.part;
      if (o.map && !window.__sections) window.__sections = o.map.sections.map((s) => ({ start: +s.start.toFixed(3), end: +s.end.toFixed(3), light: s.light, role: s.role }));
      return update(dt, o);
    };
  });
  await page.getByRole('button', { name: /Drop a FLAC \/ WAV to begin/i }).click({ force: true });
  await page.locator('input[type=file]').first().waitFor({ state: 'attached', timeout: 15_000 });
  await page.locator('input[type=file]').first().setInputFiles(path.resolve(file));
  await page.getByRole('button', { name: /^Play( now)?$/ }).click({ force: true, timeout: 30_000 });
  for (let i = 0; i < 40; i++) {
    if (await page.evaluate(() => window.__songT > 0.2)) break;
    if (i % 10 === 5) {
      const play = page.getByRole('button', { name: /^(재생|Play)$/ });
      if (await play.count()) await play.first().click({ force: true });
    }
    await page.waitForTimeout(1000);
  }
  await page.waitForFunction(() => window.__songT > 0.2, undefined, { timeout: 30_000, polling: 100 });
  // Wait for ~6 animation frames so initial WebGL shader compilation finishes before checking playback time.
  await page.evaluate(() => new Promise((resolve) => {
    let frames = 0;
    const step = () => (++frames >= 6 ? resolve() : requestAnimationFrame(step));
    requestAnimationFrame(step);
  }));
  const songTNow = await page.evaluate(() => window.__songT ?? 0);
  if (times.length && songTNow > times[0] - 2) {
    const scrubber = page.locator('.flex-1.cursor-pointer').first();
    const box = await scrubber.boundingBox();
    if (box) {
      await page.mouse.click(box.x + 1, box.y + box.height / 2);
      await page.waitForFunction(() => (window.__songT ?? 0) < 3, undefined, { timeout: 15_000, polling: 100 });
    }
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
