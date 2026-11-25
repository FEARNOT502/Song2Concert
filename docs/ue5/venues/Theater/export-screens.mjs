// Export the web's stage-screen art for the UE port (Theater OPEN PIT, 1F row 9 seat 23).
//
//   npm.cmd run build   (dist/ must match the source)
//   node docs/ue5/venues/Theater/export-screens.mjs
//
// Writes to .ue5-local/export/theater/screens/:
//   cover-idle.png        the sleeve before anything plays (art.js idleSleeve), 1024²
//   cover-blueRoom.png    the drawn sleeve an uploaded file without a picture gets (App.jsx cover: 'blueRoom')
//   ref-<n>-idle.png      what each LED wall shows before a file is loaded (screenContent)
//   ref-<n>-file.png      ... with a picture-less file "pop-structure-44k" loaded (title only, NOW PLAYING)
//   screens.json          per wall: size (m), aspect, world centre, the uBright/uExpo the stage set, the label colour
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { openTheater, root } from './web-theater-session.mjs';

const outDir = path.join(root, '.ue5-local', 'export', 'theater', 'screens');
await mkdir(outDir, { recursive: true });

// OPEN PIT usually has a set in place of the LED wall. Reuse the scene
// export's wall inventory before opening another browser for the artwork.
const sceneFile = path.join(root, '.ue5-local', 'export', 'theater', 'venue.json');
const scene = JSON.parse(await readFile(sceneFile, 'utf8'));
if (!scene.screenMeshes.length) {
  await writeFile(path.join(outDir, 'screens.json'), JSON.stringify({ idle: { walls: [] }, file: { walls: [] } }) + '\n');
  console.log('Theater OPEN PIT: 0 LED walls');
  process.exit(0);
}

const { page, errors, close } = await openTheater({ pauseAfterLoad: true });
try {
  await page.route('**/__s2c_save/**', async (route) => {
    const name = path.basename(new URL(route.request().url()).pathname);
    await writeFile(path.join(outDir, name), route.request().postDataBuffer());
    await route.fulfill({ status: 200, body: 'ok' });
  });

  const collect = (tag) => page.evaluate(async (tag) => {
    const save = (name, canvas) => new Promise((resolve) => canvas.toBlob(async (b) => {
      await fetch(`/__s2c_save/${name}`, { method: 'POST', body: b }); resolve();
    }, 'image/png'));
    const st = window.__stage.debug;
    st.drawFrame(0.016);
    const walls = [];
    st.venue.root.traverse((o) => {
      const U = o.material?.uniforms;
      if (!o.isMesh || !U?.tArt) return;
      const p = o.geometry.parameters || {};
      const c = o.getWorldPosition(o.position.clone());
      const normal = o.position.clone().set(0, 0, 1).transformDirection(o.matrixWorld).toArray();
      walls.push({ normal, light: !!o.parent?.userData.rect, name: o.parent?.name || o.name, w: p.width, h: p.height, aspect: p.width / p.height, centre: [c.x, c.y, c.z],
        bright: U.uBright.value, expo: U.uExpo?.value ?? 1, pix: [U.uPix.value.x, U.uPix.value.y], canvas: U.tArt.value.image });
    });
    walls.sort((a, b) => b.w * b.h - a.w * a.h || a.centre[0] - b.centre[0]);
    for (let i = 0; i < walls.length; i++) await save(`ref-${i}-${tag}.png`, walls[i].canvas);
    if (tag === 'idle') await save('cover-idle.png', st.art.canvas);
    else await save('cover-blueRoom.png', st.art.canvas);
    return { label: st.art.labelColor(), palette: st.art.palette && Object.fromEntries(['a', 'b', 'c', 'd'].map((k) => [k, st.art.palette[k].getHexString()])),
      walls: walls.map(({ canvas, ...w }) => ({ ...w, px: [canvas.width, canvas.height] })) };
  }, tag);

  const idle = await collect('idle');
  await page.evaluate(() => window.__stage.setArt({ coverId: 'blueRoom', coverSrc: null, title: 'pop-structure-44k', artist: null }));
  await page.waitForTimeout(500);
  const file = await collect('file');
  await writeFile(path.join(outDir, 'screens.json'), JSON.stringify({ idle, file }, null, 2));
  console.log(JSON.stringify({ idle: idle.walls.map((w) => [w.name, w.w, w.h, w.aspect.toFixed(4), w.bright, w.expo]), fileLabel: file.label, fileExpo: file.walls.map((w) => w.expo) }));
  if (errors.length) console.log('page errors:', errors.slice(0, 5));
} finally {
  await close();
}
