import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';
import { preview } from 'vite';

export const root = fileURLToPath(new URL('../../../../', import.meta.url));

export async function openDome360({ port = 5186, viewport = { width: 1280, height: 720 } } = {}) {
  const base = '/Song2Concert/';
  const server = await preview({
    root, configFile: false, base, logLevel: 'error',
    preview: { host: '127.0.0.1', port, strictPort: true },
  });
  const browser = await chromium.launch({ channel: 'chrome', headless: true, args: ['--enable-gpu', '--autoplay-policy=no-user-gesture-required'] });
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
    const picker = page.getByRole('button', { name: /^Venue /i });
    const dome = page.getByRole('option').filter({ has: page.getByText('Dome', { exact: true }) });
    // The top bar can become visible before its click handler is ready.
    for (let attempt = 0; attempt < 4 && !await dome.isVisible(); attempt++) {
      await click(picker);
      await page.waitForTimeout(750);
    }
    await click(dome);
    await click(page.getByRole('button', { name: '360', exact: true }));
    const block = await page.getByLabel('Block', { exact: true }).inputValue();
    if (block !== 'FOH') throw new Error('Expected the web picker to default to FOH, got ' + block);
    await click(page.getByRole('button', { name: /^ENTER/ }));
    await page.waitForFunction(() => {
      const stage = window.__stage;
      return stage?.stats().venue === 'dome' && stage.stats().mode === '360'
        && !stage.debug.walker.currentSeat && document.querySelector('.s2c-load.is-done')
        && stage.debug.pipe.scene.getObjectByName('Tokyo Dome GLB seating');
    }, undefined, { timeout: 120_000, polling: 500 });
    await page.waitForTimeout(1500);
    return { page, errors, close };
  } catch (error) {
    await close();
    throw error;
  }
}
