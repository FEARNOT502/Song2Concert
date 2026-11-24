import { mkdir, writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';
import { preview } from 'vite';

const root = fileURLToPath(new URL('../../', import.meta.url));
const output = new URL('../../.ue5-local/web-baseline/', import.meta.url);
const headed = process.argv.includes('--headed');
const viewport = { width: 2560, height: 1440 };
const route = ['w', 'd', 's', 'a'];
const legMs = 2000;
const base = '/Song2Concert/';
const server = await preview({
  root, configFile: false, base, logLevel: 'error',
  preview: { host: '127.0.0.1', port: 5180, strictPort: true },
});

let browser;
let page;
const errors = [];
try {
  browser = await chromium.launch({ channel: 'chrome', headless: !headed, args: ['--enable-gpu'] });
  page = await browser.newPage({ viewport, deviceScaleFactor: 1 });
  page.setDefaultTimeout(45_000);
  page.on('pageerror', (error) => errors.push(String(error)));
  page.on('console', (message) => {
    if (message.type() === 'error' || /Unable to load Tokyo Dome/.test(message.text())) errors.push(message.text());
  });
  await page.goto(`http://127.0.0.1:5180${base}?debug`, { waitUntil: 'domcontentloaded' });
  const click = (locator) => locator.evaluate((button) => button.click());
  await click(page.getByRole('button', { name: /^Venue /i }));
  await click(page.getByRole('option').filter({ has: page.getByText('Dome', { exact: true }) }));
  await click(page.getByRole('button', { name: 'GENERAL', exact: true }));
  await page.getByLabel('Block', { exact: true }).selectOption('A25');
  await page.getByLabel('Row', { exact: true }).selectOption('6');
  await page.getByLabel('Seat', { exact: true }).selectOption('4');
  const entered = Date.now();
  await click(page.getByRole('button', { name: 'ENTER →', exact: true }));
  await page.waitForFunction(() => {
    const stage = window.__stage;
    const seat = stage?.debug.walker.currentSeat;
    return stage?.stats().venue === 'dome' && stage.stats().mode === 'general'
      && seat?.block === 'A25' && seat.row === 6 && seat.num === 4
      && document.querySelector('.s2c-load.is-done');
  }, undefined, { timeout: 90_000, polling: 250 });
  const enterToReadyMs = Date.now() - entered;

  const snapshot = () => page.evaluate(() => {
    const stage = window.__stage;
    const { pipe, walker } = stage.debug;
    const gl = pipe.renderer.getContext();
    const adapter = gl.getExtension('WEBGL_debug_renderer_info');
    return {
      time: performance.now(), ...stage.stats(),
      overlay: document.querySelector('.pointer-events-none.font-mono.text-white\\/90')?.innerText,
      adapter: adapter ? gl.getParameter(adapter.UNMASKED_RENDERER_WEBGL) : null,
      selectedSeat: walker.currentSeat,
      eye: pipe.camera.position.toArray(),
      target: walker.home.target.toArray(),
      fov: pipe.camera.fov, aspect: pipe.camera.aspect,
    };
  });

  await mkdir(output, { recursive: true });
  await page.waitForTimeout(2500);
  const idleStart = await snapshot();
  await page.waitForTimeout(5000);
  const idleEnd = await snapshot();
  await page.screenshot({ path: fileURLToPath(new URL('a25-row6-seat4.png', output)), timeout: 30_000 });

  const checkpoints = [];
  const walkStart = await snapshot();
  for (const key of route) {
    await page.keyboard.down(key);
    await page.waitForTimeout(legMs);
    await page.keyboard.up(key);
    checkpoints.push({ key, ...(await snapshot()) });
  }
  const walkEnd = checkpoints.at(-1);
  const fps = (start, end) => +((end.drawn - start.drawn) * 1000 / (end.time - start.time)).toFixed(2);
  const results = {
    browser: browser.version(), headed, viewport, enterToReadyMs, legMs,
    idleFps: fps(idleStart, idleEnd), walkFps: fps(walkStart, walkEnd),
    idle: idleEnd, walkStart, checkpoints, errors,
  };
  const json = `${JSON.stringify(results, null, 2)}\n`;
  await writeFile(new URL('results.json', output), json);
  console.log(json);
} catch (error) {
  if (errors.length) console.error(errors);
  if (page) {
    const state = await page.evaluate(() => ({
      stage: window.__stage?.stats(),
      pickerOptions: [...document.querySelectorAll('[role="option"]')].map((option) => option.innerText),
    })).catch(() => null);
    if (state) console.error(state);
  }
  throw error;
} finally {
  try {
    await browser?.close();
  } finally {
    await new Promise((resolve) => server.httpServer.close(resolve));
  }
}
