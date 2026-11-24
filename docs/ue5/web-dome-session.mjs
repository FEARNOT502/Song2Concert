// Open the built web app (dist/) in Chrome and enter Tokyo Dome GENERAL at A25 row 6 seat 4.
// Shared by the UE export/probe scripts in docs/ue5/.
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';
import { preview } from 'vite';

export const root = fileURLToPath(new URL('../../', import.meta.url));

export async function openDome({ headed = false, port = 5181, viewport = { width: 2560, height: 1440 } } = {}) {
  const base = '/Song2Concert/';
  const server = await preview({
    root, configFile: false, base, logLevel: 'error',
    preview: { host: '127.0.0.1', port, strictPort: true },
  });
  const browser = await chromium.launch({ channel: 'chrome', headless: !headed, args: ['--enable-gpu'] });
  const close = async () => {
    try { await browser.close(); } finally { await new Promise((resolve) => server.httpServer.close(resolve)); }
  };
  try {
    const page = await browser.newPage({ viewport, deviceScaleFactor: 1 });
    page.setDefaultTimeout(60_000);
    const errors = [];
    page.on('pageerror', (e) => errors.push(String(e)));
    await page.goto(`http://127.0.0.1:${port}${base}?debug`, { waitUntil: 'domcontentloaded' });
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
    return { page, errors, close };
  } catch (error) {
    await close();
    throw error;
  }
}
