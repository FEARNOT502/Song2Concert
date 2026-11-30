// The Windows app icon from the web app's mark (public/song2concert-icon-dark.svg), drawn as the touch icon is: the
// mark on a dark tile. Renders each size from the vector (crisp at 16 px), then make_app_icon.py packs the .ico.
//   node ue5/scripts/make_app_icon.mjs   (then python ue5/scripts/make_app_icon.py)
import { mkdir, readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';

const root = fileURLToPath(new URL('../../', import.meta.url));
const svg = await readFile(path.join(root, 'public', 'song2concert-icon-dark.svg'), 'utf8');
const out = path.join(root, '.ue5-local', 'icon');
await mkdir(out, { recursive: true });
const browser = await chromium.launch({ channel: 'chrome', headless: true });
try {
  for (const size of [256, 128, 64, 48, 40, 32, 24, 20, 16]) {
    const page = await browser.newPage({ viewport: { width: size, height: size }, deviceScaleFactor: 1 });
    // the tile: near-black rounded square (the app's background); the mark ~76 % of it, centred
    const radius = Math.round(size * 0.2), mark = Math.round(size * 0.76), pad = Math.round((size - mark) / 2);
    // the mark's ink sits left of its 24-unit box (x 2.2..18.3, centre 10.25): move it 1.75 units right to centre it
    const shift = Math.round(mark * 1.75 / 24);
    await page.setContent(`<html><body style="margin:0;background:transparent">
      <div style="width:${size}px;height:${size}px;border-radius:${radius}px;background:#0b0b0c;position:relative">
        <div style="position:absolute;left:${pad + shift}px;top:${pad}px;width:${mark}px;height:${mark}px">${svg.replace('width="24" height="24"', `width="${mark}" height="${mark}"`)}</div>
      </div></body></html>`);
    await page.screenshot({ path: path.join(out, `icon-${size}.png`), omitBackground: true });
    await page.close();
  }
} finally {
  await browser.close();
}
console.log('rendered to', out);
