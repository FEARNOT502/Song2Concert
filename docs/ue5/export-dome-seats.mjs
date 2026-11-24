// Export the Tokyo Dome GENERAL-mode GLB seat instances exactly as the web app places them, plus the
// A25 row 6 seat 4 camera and a seats-only mask render from it, for the UE port.
//
//   npm.cmd run build   (dist/ must match the source)
//   node docs/ue5/export-dome-seats.mjs [--headed]
//
// Writes .ue5-local/export/dome-general-seats.json and .ue5-local/captures/dome-seats/web-mask.png.
// Each instance is the world matrix the web renders (mesh.matrixWorld x instanceMatrix), stored as
// [x, y, z, yaw, sx, sy, sz] in web metres / radians (+Y up, seat front +Z rotated by yaw about +Y).
import { mkdir, writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';
import { preview } from 'vite';

const root = fileURLToPath(new URL('../../', import.meta.url));
const exportDir = new URL('../../.ue5-local/export/', import.meta.url);
const captureDir = new URL('../../.ue5-local/captures/dome-seats/', import.meta.url);
const viewport = { width: 2560, height: 1440 };
const base = '/Song2Concert/';
const server = await preview({
  root, configFile: false, base, logLevel: 'error',
  preview: { host: '127.0.0.1', port: 5181, strictPort: true },
});

let browser;
try {
  browser = await chromium.launch({ channel: 'chrome', headless: !process.argv.includes('--headed'), args: ['--enable-gpu'] });
  const page = await browser.newPage({ viewport, deviceScaleFactor: 1 });
  page.setDefaultTimeout(60_000);
  const errors = [];
  page.on('pageerror', (e) => errors.push(String(e)));
  await page.goto(`http://127.0.0.1:5181${base}?debug`, { waitUntil: 'domcontentloaded' });
  const click = (locator) => locator.evaluate((button) => button.click());
  await click(page.getByRole('button', { name: /^Venue /i }));
  await click(page.getByRole('option').filter({ has: page.getByText('Dome', { exact: true }) }));
  await click(page.getByRole('button', { name: 'GENERAL', exact: true }));
  await page.getByLabel('Block', { exact: true }).selectOption('A25');
  await page.getByLabel('Row', { exact: true }).selectOption('6');
  await page.getByLabel('Seat', { exact: true }).selectOption('4');
  await click(page.getByRole('button', { name: /^ENTER/ }));
  await page.waitForFunction(() => {
    const stage = window.__stage;
    const seat = stage?.debug.walker.currentSeat;
    return stage?.stats().venue === 'dome' && stage.stats().mode === 'general'
      && seat?.block === 'A25' && seat.row === 6 && seat.num === 4
      && document.querySelector('.s2c-load.is-done')
      && stage.debug.pipe.scene.getObjectByName('Tokyo Dome GLB seating');
  }, undefined, { timeout: 120_000, polling: 500 });
  await page.waitForTimeout(1500);

  const data = await page.evaluate(() => {
    const { pipe, walker } = window.__stage.debug;
    const group = pipe.scene.getObjectByName('Tokyo Dome GLB seating');
    group.updateWorldMatrix(true, true);
    const M = group.matrixWorld.constructor;
    const m = new M(), p = pipe.camera.position.clone(), q = pipe.camera.quaternion.clone(), s = p.clone();
    const r4 = (v) => Math.round(v * 1e4) / 1e4;
    const dump = (mesh) => {
      const out = [];
      let maxTilt = 0;
      for (let i = 0; i < mesh.count; i++) {
        mesh.getMatrixAt(i, m);
        m.premultiply(mesh.matrixWorld).decompose(p, q, s);
        // seat front (+Z) and up (+Y) in world: yaw about +Y, and how far from upright it is
        const fx = 2 * (q.x * q.z + q.w * q.y), fz = 1 - 2 * (q.x * q.x + q.y * q.y);
        const uy = 1 - 2 * (q.x * q.x + q.z * q.z);
        maxTilt = Math.max(maxTilt, Math.acos(Math.min(1, uy)));
        out.push([r4(p.x), r4(p.y), r4(p.z), r4(Math.atan2(fx, fz)), r4(s.x), r4(s.y), r4(s.z)]);
      }
      return { out, maxTilt };
    };
    const parts = { general: [], balcony: [], bench: [], cabinet: [] };
    let maxTilt = 0;
    const rest = [];
    for (const child of group.children) {
      if (child.isLOD) {
        const d = dump(child.levels[0].object);  // the near GLB seat; UE will do its own LOD
        parts.general.push(...d.out); maxTilt = Math.max(maxTilt, d.maxTilt);
      } else if (child.isInstancedMesh) rest.push(child);
    }
    // after the LODs buildDomeSeatMeshes adds balcony, then (if any boxes) bench and cabinet
    ['balcony', 'bench', 'cabinet'].forEach((name, i) => { if (rest[i]) parts[name] = dump(rest[i]).out; });

    // seats-only mask from the home view: near seats in plain white on black, nothing else drawn
    window.__stage.debug.setPaused(true);
    const shown = new Set();
    group.traverse((o) => shown.add(o));
    for (let o = group; o; o = o.parent) shown.add(o);
    const hidden = [];
    pipe.scene.traverse((o) => { if (!shown.has(o) && o.visible && (o.isMesh || o.isPoints || o.isLine || o.isSprite)) { hidden.push(o); o.visible = false; } });
    const lods = [];
    group.traverse((o) => { if (o.isLOD) { lods.push(o); o.autoUpdate = false; o.levels.forEach((l, k) => { l.object.visible = k === 0; }); } });
    const seatMat = group.children.find((c) => c.isLOD).levels[0].object.material;
    const white = new seatMat.constructor({ color: 0x000000, emissive: 0xffffff, side: 2 });
    const { background, fog, overrideMaterial } = pipe.scene;
    pipe.scene.background = null; pipe.scene.fog = null; pipe.scene.overrideMaterial = white;
    const r = pipe.renderer;
    const tm = r.toneMapping;
    r.toneMapping = 0;
    r.setRenderTarget(null);
    r.setClearColor(0x000000, 1);
    r.clear();
    r.render(pipe.scene, pipe.camera);
    const mask = r.domElement.toDataURL('image/png');
    r.toneMapping = tm;
    Object.assign(pipe.scene, { background, fog, overrideMaterial });
    hidden.forEach((o) => { o.visible = true; });
    lods.forEach((o) => { o.autoUpdate = true; });

    const cam = pipe.camera;
    const dir = cam.getWorldDirection(cam.position.clone());
    return {
      source: { url: location.href, sha: null },
      counts: { ...group.userData.seatCounts, fitted: undefined, retained: undefined },
      parts, maxTiltRad: maxTilt,
      camera: {
        eye: cam.position.toArray(), quaternion: cam.quaternion.toArray(), direction: dir.toArray(),
        up: cam.up.toArray(), fov: cam.fov, aspect: cam.aspect, near: cam.near, far: cam.far,
        target: walker.home.target.toArray(), canvas: [r.domElement.width, r.domElement.height],
      },
      seat: walker.currentSeat,
      mask,
    };
  });
  const { mask, ...json } = data;
  json.errors = errors;
  await mkdir(exportDir, { recursive: true });
  await mkdir(captureDir, { recursive: true });
  await writeFile(new URL('dome-general-seats.json', exportDir), `${JSON.stringify(json)}\n`);
  await writeFile(new URL('web-mask.png', captureDir), Buffer.from(mask.split(',')[1], 'base64'));
  console.log(JSON.stringify({
    counts: json.counts, exported: Object.fromEntries(Object.entries(json.parts).map(([k, v]) => [k, v.length])),
    maxTiltDeg: json.maxTiltRad * 180 / Math.PI, camera: json.camera, seat: json.seat, errors,
  }, null, 2));
} finally {
  try { await browser?.close(); } finally { await new Promise((resolve) => server.httpServer.close(resolve)); }
}
