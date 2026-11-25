// Export Stadium UI data (seats, block map, UE venue metadata) from the web sources.
//
//   node docs/ue5/venues/stadium/export-stadium-ui-data.mjs [--mode general|360]
//
// Writes to ue5/Content/NonAssets/Venues/:
//   stadium-seats.json / stadium-360-seats.json
//   stadium-block-map.json / stadium-360-block-map.json
//   stadium.ue.json / stadium-360.ue.json
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { build } from 'esbuild';
import { chromium } from 'playwright';

const modeArgIdx = process.argv.indexOf('--mode');
const mode = modeArgIdx > 0 && process.argv[modeArgIdx + 1] === '360' ? '360' : 'general';
const key = mode === '360' ? 'stadium-360' : 'stadium';
const mapPath = mode === '360' ? '/Game/Maps/Stadium360' : '/Game/Maps/Stadium';

const root = fileURLToPath(new URL('../../../../', import.meta.url));
const outDir = path.join(root, 'ue5', 'Content', 'NonAssets', 'Venues');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: {
    contents: `
      import { getStadiumSeatCatalog, STADIUM_ZC } from './src/three/venues/stadium.js';
      import { WB_BLOCKS } from './src/three/venues/wb-blocks.js';
      import { STAGE_Z, CONCERT_LAYOUTS, stagePlan } from './src/three/stage-plan.js';
      window.S2CStadiumData = { getStadiumSeatCatalog, STADIUM_ZC, STAGE_Z, CONCERT_LAYOUTS, stagePlan, WB_BLOCKS };
    `,
    resolveDir: root,
    loader: 'js',
  },
  bundle: true,
  format: 'iife',
  write: false,
  logLevel: 'error',
  loader: { '.glb': 'empty', '.png': 'empty', '.jpg': 'empty' },
});

const browser = await chromium.launch({ channel: 'chrome', headless: true });
try {
  const page = await browser.newPage();
  await page.setContent('<html><body></body></html>');
  await page.addScriptTag({ content: bundle.outputFiles[0].text });
  const data = await page.evaluate(({ mode, mapPath }) => {
    const { getStadiumSeatCatalog, STADIUM_ZC, STAGE_Z, CONCERT_LAYOUTS, stagePlan, WB_BLOCKS } = window.S2CStadiumData;
    const cat = getStadiumSeatCatalog(mode);
    const r4 = (x) => Math.round(x * 1e4) / 1e4;
    const seats = {};
    let count = 0;
    for (const b of cat.blocks) {
      seats[b] = {};
      for (const row of cat.getRows(b)) {
        seats[b][row] = cat.getNums(b, row).map((num) => {
          const s = cat.getSeat(b, row, num);
          count++;
          return [num, r4(s.x), r4(s.y), r4(s.z), r4(s.yaw ?? 0), 0];
        });
      }
    }
    const cz = STAGE_Z.stadium[mode];
    const L = CONCERT_LAYOUTS.stadium[mode];
    const round = mode === '360';
    const focusY = r4(round ? Math.max(8, L.wall[2] * 0.73) : (L.wall[2] + L.wall[1] * 0.55) * 0.66);
    const stageTarget = [0, focusY, cz];
    const fohEye = [0, 2.8, 126];
    const st = stagePlan('stadium', mode, cz);
    const blockMap = {
      outer: WB_BLOCKS.outer,
      field: WB_BLOCKS.field,
      dz: STADIUM_ZC,
      blocks: WB_BLOCKS.blocks.map((b) => ({ n: b.n, lv: b.lv, c: b.c, p: b.p })),
      decks: st.decks.map((x) => x.ring),
      steps: st.steps.map((x) => x.ring),
      masts: st.masts,
    };
    const ueMeta = {
      map: mapPath,
      fohEye,
      stageTarget,
      defaultSeat: null,
      camera: { pos: fohEye, target: stageTarget, fov: 59, near: 0.16, far: 1800 },
    };
    return {
      seatsJson: {
        blocks: cat.blocks,
        seats,
        count,
        defaultSeat: null,
        eye: { sit: 1.2, stand: 1.6, back: 0.12 },
        stageTarget,
      },
      blockMap,
      ueMeta,
    };
  }, { mode, mapPath });

  await writeFile(path.join(outDir, `${key}-seats.json`), JSON.stringify(data.seatsJson));
  await writeFile(path.join(outDir, `${key}-block-map.json`), JSON.stringify(data.blockMap));
  await writeFile(path.join(outDir, `${key}.ue.json`), JSON.stringify(data.ueMeta, null, 2));
  console.log(JSON.stringify({
    key,
    mapPath,
    seats: data.seatsJson.count,
    blocks: data.seatsJson.blocks.length,
    stageTarget: data.ueMeta.stageTarget,
    fohEye: data.ueMeta.fohEye,
  }, null, 2));
} finally {
  await browser.close();
}
