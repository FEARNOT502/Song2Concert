// Data for the UE app's venue picker, from the web's own sources (src/data.js VENUES, the dome's seat catalog):
//
//   node docs/ue5/export-venue-ui-data.mjs
//
// Writes ue5/Content/NonAssets/Venues/:
//   venues.json             the rooms in the web's order with their facts (name, capacity, kind, RT60, distance, ...)
//   dome-general-seats.json every sellable dome seat: { blocks: [name...], seats: { block: { row: [[num, x, y, z, yaw, standing]] } } }
//                           in web metres (+Y up), as walk.js sitAt reads them
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { build } from 'esbuild';
import { chromium } from 'playwright';

const root = fileURLToPath(new URL('../../', import.meta.url));
const outDir = path.join(root, 'ue5', 'Content', 'NonAssets', 'Venues');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: {
    contents: "import { VENUES } from './src/data.js'; import { getDomeSeatCatalog } from './src/three/venues/dome.js';"
      + " import { TD_BLOCKS } from './src/three/venues/td-blocks.js'; import { STAGE_Z, stagePlan } from './src/three/stage-plan.js';"
      + ' window.S2CVenues = VENUES; window.S2CDomeSeats = getDomeSeatCatalog; window.S2CBlocks = TD_BLOCKS;'
      + ' window.S2CStage = stagePlan("dome", "general", STAGE_Z.dome.general);',
    resolveDir: root, loader: 'js',
  },
  bundle: true, format: 'iife', write: false, logLevel: 'error', loader: { '.glb': 'empty', '.png': 'empty', '.jpg': 'empty' },
});

const browser = await chromium.launch({ channel: 'chrome', headless: true });
try {
  const page = await browser.newPage();
  await page.setContent('<html><body></body></html>');
  await page.addScriptTag({ content: bundle.outputFiles[0].text });
  const data = await page.evaluate(() => {
    const plain = (v) => JSON.parse(JSON.stringify(v, (k, x) => (typeof x === 'function' ? undefined : x)));
    const venues = window.S2CVenues.map(plain);
    const cat = window.S2CDomeSeats();
    const seats = {};
    let n = 0;
    const r4 = (x) => Math.round(x * 1e4) / 1e4;
    for (const b of cat.blocks) {
      seats[b] = {};
      for (const row of cat.getRows(b)) {
        seats[b][row] = cat.getNums(b, row).map((num) => {
          const s = cat.getSeat(b, row, num);
          n++;
          return [num, r4(s.x), r4(s.y), r4(s.z), r4(s.yaw ?? 0), s.standing ? 1 : 0];
        });
      }
    }
    const d = cat.defaultSeat || null;
    // DomeBlockMap.jsx: the block outlines (data metres, home plate at 0,0; app z = data z + 114), the stage plan
    const B = window.S2CBlocks, st = window.S2CStage;
    const map = {
      outer: B.outer, field: B.field, dz: 114,
      blocks: B.blocks.map((b) => ({ n: b.n, lv: b.lv, c: b.c, p: b.p })),
      decks: st.decks.map((x) => x.ring), steps: st.steps.map((x) => x.ring), masts: st.masts,
    };
    return { venues, map, dome: { blocks: cat.blocks, seats, count: n, defaultSeat: d && { block: d.block, row: d.row, num: d.num } } };
  });
  await writeFile(path.join(outDir, 'dome-block-map.json'), JSON.stringify(data.map));
  // the UE app leaves the concert hall out (the user: not ported, not in the venue picker)
  const UE_EXCLUDED = new Set(['concerthall']);
  await writeFile(path.join(outDir, 'venues.json'), JSON.stringify(data.venues.filter((v) => !UE_EXCLUDED.has(v.id)), null, 1));
  await writeFile(path.join(outDir, 'dome-general-seats.json'), JSON.stringify({ ...data.dome, eye: { sit: 1.2, stand: 1.6, back: 0.12 }, stageTarget: [0, 9.9132, 28] }));
  console.log('venues', data.venues.map((v) => v.id).join(','), 'dome seats', data.dome.count, 'blocks', data.dome.blocks.length);
} finally {
  await browser.close();
}
