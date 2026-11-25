// Export the actual picker catalog, map and FOH view for Theater OP SEATING.
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openTheater, root } from './web-theater-session.mjs';

const bundle = await build({
  stdin: {
    contents: [
      "import { getTheaterSeatCatalog } from './src/three/venues/theater-seats.js';",
      "import { WALK } from './src/three/walk.js';",
      "window.pickerSource = { getTheaterSeatCatalog, WALK };",
    ].join('\n'),
    resolveDir: root, loader: 'js',
  },
  bundle: true, format: 'iife', write: false, logLevel: 'error',
  loader: { '.glb': 'empty', '.png': 'empty', '.jpg': 'empty' },
});

const { page, errors, close, floors } = await openTheater({ port: 5265, withMap: true, pauseAfterLoad: true });
try {
  await page.addScriptTag({ content: bundle.outputFiles[0].text });
  const data = await page.evaluate(() => {
    const { getTheaterSeatCatalog, WALK } = window.pickerSource;
    const { venue, pipe, walker } = window.__stage.debug;
    const catalog = getTheaterSeatCatalog('op');
    const { block, row, num } = walker.currentSeat;
    const defaultSeat = { block, row, num };
    const stageTarget = venue.stageTarget.toArray();
    const r4 = (x) => Math.round(x * 1e4) / 1e4;
    let count = 0;
    const seats = Object.fromEntries(catalog.blocks.map((block) => [
      block, Object.fromEntries(catalog.getRows(block).map((row) => [
        row, catalog.getNums(block, row).map((num) => {
          const { x, y, z, yaw, standing } = catalog.getSeat(block, row, num);
          count++;
          return [num, r4(x), r4(y), r4(z), r4(yaw ?? 0), standing ? 1 : 0];
        }),
      ])),
    ]));
    const cam = pipe.camera;
    cam.updateWorldMatrix(true, false);
    return {
      seats: { blocks: catalog.blocks, seats, count, defaultSeat, stageTarget, eye: { sit: WALK.sit, stand: WALK.eye, back: 0.12 } },
      ue: {
        map: '/Game/Maps/TheaterOp', fohEye: venue.camera.pos.toArray(), stageTarget, defaultSeat,
        camera: {
          eye: cam.position.toArray(), direction: cam.getWorldDirection(cam.position.clone()).toArray(),
          quaternion: cam.quaternion.toArray(), up: cam.up.toArray(), target: walker.home.target.toArray(),
          fov: cam.fov, aspect: cam.aspect, near: cam.near, far: cam.far,
          canvas: [pipe.renderer.domElement.width, pipe.renderer.domElement.height],
        },
      },
    };
  });
  const blockMap = {
    outer: floors['1F'].outline, field: [], dz: 0,
    blocks: Object.entries(floors).map(([n, floor]) => ({ n, lv: n, c: [0, (floor.viewBox[1] * 2 + floor.viewBox[3]) / 2], p: [floor.outline] })),
    decks: [floors['1F'].stage], steps: [], masts: [], floors,
  };
  const dir = path.join(root, 'ue5', 'Content', 'NonAssets', 'Venues');
  await mkdir(dir, { recursive: true });
  for (const [name, value] of [
    ['theater-op-seats.json', data.seats], ['theater-op-block-map.json', blockMap], ['theater-op.ue.json', data.ue],
  ]) {
    await writeFile(path.join(dir, name), JSON.stringify(value) + '\n');
  }
  const captures = path.join(root, '.ue5-local', 'captures', 'theater-op');
  await mkdir(captures, { recursive: true });
  await page.screenshot({ path: path.join(captures, 'web-1f-9-23-idle.png') });
  console.log(JSON.stringify({ seats: data.seats.count, blocks: data.seats.blocks.length, ...data.ue, errors }));
} finally {
  await close();
}
