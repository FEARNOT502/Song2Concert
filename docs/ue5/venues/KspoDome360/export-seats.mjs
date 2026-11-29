// Export the actual picker catalog, map and FOH view for KSPO DOME 360.
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openKspo360, root } from './web-kspo-360-session.mjs';

const bundle = await build({
  stdin: {
    contents: [
      "import { getGymnasticSeatCatalog, gymBlockMap } from './src/three/venues/gymnastic-seats.js';",
      "import { GYM_FOH, gymStagePlan } from './src/three/gymnastic-arena-plan.js';",
      "import { WALK } from './src/three/walk.js';",
      "window.pickerSource = { getGymnasticSeatCatalog, gymBlockMap, GYM_FOH, gymStagePlan, WALK };",
    ].join('\n'),
    resolveDir: root, loader: 'js',
  },
  bundle: true, format: 'iife', write: false, logLevel: 'error',
  loader: { '.glb': 'empty', '.png': 'empty', '.jpg': 'empty' },
});

const { page, errors, close } = await openKspo360({ port: 5195, viewport: { width: 2560, height: 1440 } });
try {
  await page.addScriptTag({ content: bundle.outputFiles[0].text });
  const data = await page.evaluate(() => {
    const { getGymnasticSeatCatalog, gymBlockMap, GYM_FOH, gymStagePlan, WALK } = window.pickerSource;
    const { venue, pipe, walker } = window.__stage.debug;
    const catalog = getGymnasticSeatCatalog('360');
    const { outer, field, blocks } = gymBlockMap('360');
    const dz = 0;   // gymnastic-arena-plan.js: app metres at the centre of the KSPO floor
    const stageZ = 0;   // gymnastic-show.js: the round stage's centre is (0, deck, 0)
    const plan = gymStagePlan('360');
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
    const eye = cam.getWorldPosition(cam.position.clone());
    const direction = cam.getWorldDirection(cam.position.clone());
    const { eye: homeEye, target } = walker.home;
    const homeDirection = target.clone().sub(homeEye).normalize();
    const tolerance = 1e-5;
    if (defaultSeat || eye.distanceTo(homeEye) > tolerance || eye.distanceTo(venue.camera.pos) > tolerance
      || direction.distanceTo(homeDirection) > tolerance || target.distanceTo(venue.camera.target) > tolerance) {
      throw new Error('Rendered KSPO 360 camera does not match the picker FOH');
    }
    return {
      seats: { blocks: catalog.blocks, seats, count, defaultSeat, stageTarget, eye: { sit: WALK.sit, stand: WALK.eye, back: 0.12 } },
      blockMap: {
        outer, field, dz, blocks: blocks.map(({ n, lv, c, p }) => ({ n, lv, c, p })),
        decks: plan.decks.map(({ ring }) => ring), steps: plan.steps.map(({ ring }) => ring), masts: plan.masts,
      },
      ue: {
        map: '/Game/Maps/KspoDome360', fohDeck: GYM_FOH['360'], fohEye: eye.toArray(), stageTarget, stageZ, defaultSeat,
        camera: {
          eye: eye.toArray(), direction: direction.toArray(),
          quaternion: cam.getWorldQuaternion(cam.quaternion.clone()).toArray(), up: cam.up.toArray(), target: target.toArray(),
          fov: cam.fov, aspect: cam.aspect, near: cam.near, far: cam.far,
          canvas: [pipe.renderer.domElement.width, pipe.renderer.domElement.height],
        },
      },
    };
  });
  const dir = path.join(root, 'ue5', 'Content', 'NonAssets', 'Venues');
  await mkdir(dir, { recursive: true });
  for (const [name, value] of [
    ['kspo-360-seats.json', data.seats], ['kspo-360-block-map.json', data.blockMap], ['kspo-360.ue.json', data.ue],
  ]) {
    await writeFile(path.join(dir, name), JSON.stringify(value) + '\n');
  }
  const captures = path.join(root, '.ue5-local', 'captures', 'kspo-360');
  await mkdir(captures, { recursive: true });
  await page.screenshot({ path: path.join(captures, 'web-foh-idle.png') });
  console.log(JSON.stringify({ seats: data.seats.count, blocks: data.seats.blocks.length, ...data.ue, errors }));
} finally {
  await close();
}
