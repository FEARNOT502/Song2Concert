// Reference palettes for the UE port of extractPalette (src/three/core.js), from the web code itself.
//
//   node docs/ue5/export-palette-vectors.mjs
//
// Draws a few test sleeves (256², flat blocks on a 4 px grid, so a 64² downscale is exact in any filter, plus
// a smooth gradient), runs extractPalette on each in Chrome and writes docs/ue5/palette/<name>.png and
// docs/ue5/palette/expected.json (a/b/c/d as linear RGB, and the kind). The UE automation test
// Song2Concert.Show.Palette reads both.
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { chromium } from 'playwright';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../../', import.meta.url));
const outDir = path.join(root, 'docs', 'ue5', 'palette');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: { contents: "import { extractPalette } from './src/three/core.js'; window.S2CExtractPalette = extractPalette;", resolveDir: root, loader: 'js' },
  bundle: true, format: 'iife', write: false, logLevel: 'error',
});

const browser = await chromium.launch({ channel: 'chrome', headless: true });
try {
  const page = await browser.newPage();
  await page.setContent('<html><body></body></html>');
  await page.addScriptTag({ content: bundle.outputFiles[0].text });
  const result = await page.evaluate(() => {
    const S = 256;
    const make = (draw) => { const c = document.createElement('canvas'); c.width = c.height = S; const g = c.getContext('2d'); g.imageSmoothingEnabled = false; draw(g); return c; };
    const sleeves = {
      duo: make((g) => { g.fillStyle = '#d03030'; g.fillRect(0, 0, 152, S); g.fillStyle = '#2040c0'; g.fillRect(152, 0, S - 152, S); }),
      mono: make((g) => { g.fillStyle = '#000'; g.fillRect(0, 0, S, S); g.fillStyle = '#e8c040'; g.fillRect(64, 64, 128, 128); }),
      neutral: make((g) => { for (let i = 0; i < 4; i++) { const v = 40 + i * 60; g.fillStyle = `rgb(${v},${v},${v})`; g.fillRect(i * 64, 0, 64, S); } }),
      skin: make((g) => { g.fillStyle = '#e0b090'; g.fillRect(0, 0, S, S); g.fillStyle = '#3060d0'; g.fillRect(0, 180, S, S - 180); }),
      trio: make((g) => { g.fillStyle = '#10a050'; g.fillRect(0, 0, S, 112); g.fillStyle = '#f0e020'; g.fillRect(0, 112, S, 72); g.fillStyle = '#a020c0'; g.fillRect(0, 184, S, S - 184); }),
      gradient: make((g) => {
        const lg = g.createLinearGradient(0, 0, S, S); lg.addColorStop(0, '#2830a0'); lg.addColorStop(1, '#f040c0');
        g.fillStyle = lg; g.fillRect(0, 0, S, S);
        g.fillStyle = '#ffd65a'; g.beginPath(); g.arc(S * 0.62, S * 0.4, S * 0.2, 0, Math.PI * 2); g.fill();
      }),
    };
    const out = {};
    for (const [name, c] of Object.entries(sleeves)) {
      const p = window.S2CExtractPalette(c);
      out[name] = { png: c.toDataURL('image/png'), kind: p.kind, a: p.a.toArray(), b: p.b.toArray(), c: p.c.toArray(), d: p.d.toArray() };
    }
    return out;
  });
  const expected = {};
  for (const [name, r] of Object.entries(result)) {
    await writeFile(path.join(outDir, `${name}.png`), Buffer.from(r.png.split(',')[1], 'base64'));
    expected[name] = { kind: r.kind, a: r.a, b: r.b, c: r.c, d: r.d };
  }
  await writeFile(path.join(outDir, 'expected.json'), JSON.stringify(expected, null, 2));
  console.log(JSON.stringify(Object.fromEntries(Object.entries(expected).map(([k, v]) => [k, v.kind]))));
} finally {
  await browser.close();
}
