// Export Stadium stage/scoreboard LED screen specs and reference art renders.
//
//   node docs/ue5/venues/stadium/export-stadium-screens.mjs [--mode general|360] [--headed]
//
// Writes to .ue5-local/export/<stadium|stadium-360>/screens/
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { openVenue, root } from '../web-venue-session.mjs';

const modeArgIdx = process.argv.indexOf('--mode');
const mode = modeArgIdx > 0 && process.argv[modeArgIdx + 1] === '360' ? '360' : 'general';
const key = mode === '360' ? 'stadium-360' : 'stadium';
const outDir = path.join(root, '.ue5-local', 'export', key, 'screens');
await mkdir(outDir, { recursive: true });

const { page, errors, close } = await openVenue({
  venueId: 'stadium',
  venueLabel: 'Stadium',
  mode,
  seat: null,
  headed: process.argv.includes('--headed'),
});
try {
  await page.route('**/__s2c_save/**', async (route) => {
    const name = path.basename(new URL(route.request().url()).pathname);
    await writeFile(path.join(outDir, name), route.request().postDataBuffer());
    await route.fulfill({ status: 200, body: 'ok' });
  });

  const collect = (tag) => page.evaluate(async (tag) => {
    const save = (name, canvas) => new Promise((resolve) => canvas.toBlob(async (b) => {
      await fetch(`/__s2c_save/${name}`, { method: 'POST', body: b });
      resolve();
    }, 'image/png'));
    const st = window.__stage.debug;
    st.drawFrame(0.016);
    const walls = [];
    st.venue.root.traverse((o) => {
      const U = o.material?.uniforms;
      if (!o.isMesh || !U?.tArt) return;
      const p = o.geometry.parameters || {};
      const c = o.getWorldPosition(o.position.clone());
      const q = o.getWorldQuaternion(o.quaternion.clone());
      const fwd = new o.position.constructor(0, 0, 1).applyQuaternion(q);
      walls.push({
        name: o.parent?.name || o.name,
        w: p.width,
        h: p.height,
        aspect: p.width / p.height,
        centre: [c.x, c.y, c.z],
        normal: [fwd.x, fwd.y, fwd.z],
        bright: U.uBright.value,
        expo: U.uExpo?.value ?? 1,
        pix: [U.uPix.value.x, U.uPix.value.y],
        pitch: p.width / U.uPix.value.x,
        canvas: U.tArt.value.image,
      });
    });
    walls.sort((a, b) => b.w * b.h - a.w * a.h || a.centre[0] - b.centre[0] || a.centre[2] - b.centre[2]);
    for (let i = 0; i < walls.length; i++) await save(`ref-${i}-${tag}.png`, walls[i].canvas);
    if (tag === 'idle') await save('cover-idle.png', st.art.canvas);
    else await save('cover-blueRoom.png', st.art.canvas);
    return {
      label: st.art.labelColor(),
      palette: st.art.palette && Object.fromEntries(['a', 'b', 'c', 'd'].map((k) => [k, st.art.palette[k].getHexString()])),
      walls: walls.map(({ canvas, ...w }) => ({ ...w, px: [canvas.width, canvas.height] })),
    };
  }, tag);

  const idle = await collect('idle');
  await page.evaluate(() => window.__stage.setArt({ coverId: 'blueRoom', coverSrc: null, title: 'pop-structure-44k', artist: null }));
  await page.waitForTimeout(500);
  const file = await collect('file');
  await writeFile(path.join(outDir, 'screens.json'), JSON.stringify({ idle, file }, null, 2));
  console.log(JSON.stringify({
    mode,
    key,
    walls: idle.walls.map((w) => [w.name, w.w, w.h, w.aspect.toFixed(4), w.bright, w.pitch.toFixed(4), w.centre.map((v) => +v.toFixed(2))]),
    fileLabel: file.label,
    fileExpo: file.walls.map((w) => w.expo),
  }, null, 2));
  if (errors.length) console.log('page errors:', errors.slice(0, 5));
} finally {
  await close();
}
