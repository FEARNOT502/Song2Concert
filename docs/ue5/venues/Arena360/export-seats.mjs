// Export the actual picker catalog, map and FOH view for Arena 360.
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openArena360, root } from './web-arena-360-session.mjs';

const bundle = await build({
  stdin: {
    contents: [
      "import { ARENA_OZ, getArenaSeatCatalog } from './src/three/venues/arena.js';",
      "import { SSA_BLOCKS } from './src/three/venues/ssa-blocks.js';",
      "import { STAGE_Z, stagePlan } from './src/three/stage-plan.js';",
      "import { WALK } from './src/three/walk.js';",
      "window.pickerSource = { getArenaSeatCatalog, SSA_BLOCKS, STAGE_Z, stagePlan, ARENA_OZ, WALK };",
    ].join('\n'),
    resolveDir: root, loader: 'js',
  },
  bundle: true, format: 'iife', write: false, logLevel: 'error',
  loader: { '.glb': 'empty', '.png': 'empty', '.jpg': 'empty' },
});

const { page, errors, close } = await openArena360({ port: 5205, viewport: { width: 2560, height: 1440 } });
try {
  await page.addScriptTag({ content: bundle.outputFiles[0].text });
  const data = await page.evaluate(() => {
    const { getArenaSeatCatalog, SSA_BLOCKS, STAGE_Z, stagePlan, ARENA_OZ, WALK } = window.pickerSource;
    const { venue, pipe, walker } = window.__stage.debug;
    const catalog = getArenaSeatCatalog('360');
    const { outer, field, blocks } = SSA_BLOCKS;
    const dz = ARENA_OZ;
    const stageZ = STAGE_Z.arena['360'];
    const plan = stagePlan('arena', '360', stageZ);
    const defaultSeat = walker.currentSeat;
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
      blockMap: {
        outer, field, dz, blocks: blocks.map(({ n, lv, c, p }) => ({ n, lv, c, p })),
        decks: plan.decks.map(({ ring }) => ring), steps: plan.steps.map(({ ring }) => ring), masts: plan.masts,
      },
      ue: {
        map: '/Game/Maps/Arena360', fohEye: venue.camera.pos.toArray(), stageTarget, stageZ, defaultSeat,
        camera: {
          eye: cam.position.toArray(), direction: cam.getWorldDirection(cam.position.clone()).toArray(),
          quaternion: cam.quaternion.toArray(), up: cam.up.toArray(), target: walker.home.target.toArray(),
          fov: cam.fov, aspect: cam.aspect, near: cam.near, far: cam.far,
          canvas: [pipe.renderer.domElement.width, pipe.renderer.domElement.height],
        },
      },
    };
  });
  const dir = path.join(root, 'ue5', 'Content', 'NonAssets', 'Venues');
  await mkdir(dir, { recursive: true });
  for (const [name, value] of [
    ['arena-360-seats.json', data.seats], ['arena-360-block-map.json', data.blockMap], ['arena-360.ue.json', data.ue],
  ]) {
    await writeFile(path.join(dir, name), JSON.stringify(value) + '\n');
  }
  const captures = path.join(root, '.ue5-local', 'captures', 'arena-360');
  await mkdir(captures, { recursive: true });
  await page.screenshot({ path: path.join(captures, 'web-foh-idle.png') });
  console.log(JSON.stringify({ seats: data.seats.count, blocks: data.seats.blocks.length, ...data.ue, errors }));
} finally {
  await close();
}
