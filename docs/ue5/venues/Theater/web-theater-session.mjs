import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';
import { preview } from 'vite';

export const root = fileURLToPath(new URL('../../../../', import.meta.url));

export async function openTheater({ port = 5216, withMap = false, viewport = { width: 640, height: 360 }, pauseAfterLoad = false } = {}) {
  const base = '/Song2Concert/';
  const server = await preview({
    root, configFile: false, base, logLevel: 'error',
    preview: { host: '127.0.0.1', port, strictPort: true },
  });
  const browser = await chromium.launch({ channel: 'chrome', headless: true, args: ['--enable-gpu', '--autoplay-policy=no-user-gesture-required'] });
  const close = async () => {
    try { await browser.close(); } finally { await new Promise((resolve) => server.httpServer.close(resolve)); }
  };
  const page = await browser.newPage({ viewport, deviceScaleFactor: 1 });
  const errors = [];
  try {
    page.setDefaultTimeout(120_000);
    page.on('pageerror', (e) => errors.push(String(e)));
    await page.goto(`http://127.0.0.1:${port}${base}?debug`, { waitUntil: 'domcontentloaded' });
    await page.waitForFunction(() => Boolean(window.__stage?.debug), undefined, { polling: 500 });
    await page.evaluate(() => window.__stage.debug.setPaused(true));
    const click = (locator) => locator.evaluate((button) => button.click());
    const picker = page.getByRole('button', { name: /^Venue /i });
    const theater = page.getByRole('option').filter({ has: page.getByText('Theater', { exact: true }) });
    // The top bar can become visible before its click handler is ready.
    for (let attempt = 0; attempt < 4 && !await theater.isVisible(); attempt++) {
      await click(picker);
      await page.waitForTimeout(750);
    }
    await click(theater);
    await click(page.getByRole('button', { name: 'OPEN PIT', exact: true }));
    const floorTabs = page.getByRole('group', { name: 'Floor tabs' });
    const floors = {};
    if (withMap) {
      for (const floor of ['1F', '2F', '3F']) {
        await click(floorTabs.getByRole('button', { name: floor, exact: true }));
        const svg = page.getByLabel(floor + ' seat map', { exact: true });
        floors[floor] = await svg.evaluate((map) => {
          const nums = (value) => value.match(/-?\d+(?:\.\d+)?/g).map(Number);
          const outline = nums(map.querySelector('path').getAttribute('d'));
          const [left, front, right, rear, cornerX, back] = outline;
          const stage = map.querySelector('rect');
          const x = Number(stage.getAttribute('x')), y = Number(stage.getAttribute('y'));
          const w = Number(stage.getAttribute('width')), h = Number(stage.getAttribute('height'));
          return {
            viewBox: nums(map.getAttribute('viewBox')),
            outline: [[left, front], [right, front], [right, rear], [cornerX, back], [-cornerX, back], [left, rear]],
            stage: [[x, y], [x + w, y], [x + w, y + h], [x, y + h]],
            tiles: [...map.querySelectorAll('[data-seat]')].map((node) => {
              const [x, z, yaw] = nums(node.getAttribute('transform'));
              return { row: node.dataset.row, num: Number(node.dataset.seat), x, z, yaw, label: node.getAttribute('aria-label') };
            }),
          };
        });
      }
      await click(floorTabs.getByRole('button', { name: '1F', exact: true }));
    }
    await page.getByRole('button', { name: /^1F Row 9 Seat 23$/ }).evaluate((seat) => seat.dispatchEvent(new MouseEvent('click', { bubbles: true })));
    await click(page.getByRole('button', { name: /^ENTER/ }));
    let state;
    const deadline = Date.now() + 180_000;
    do {
      state = await page.evaluate(() => {
        const stage = window.__stage;
        const { venue, mode } = stage.stats();
        const seat = stage.debug.walker.currentSeat;
        return { venue, mode, seat, built: !!stage.debug.venue?.root, loaded: !!document.querySelector('.s2c-load.is-done') };
      });
      if (state.venue === 'theater' && state.mode === 'general' && state.built && state.loaded
          && state.seat?.block === '1F' && Number(state.seat.row) === 9 && Number(state.seat.num) === 23) break;
      if (Date.now() >= deadline) throw new Error('Theater 1F row 9 seat 23 did not load: ' + JSON.stringify(state));
      await page.waitForTimeout(700);
    } while (true);
    await page.evaluate((paused) => {
      window.__stage.debug.drawFrame(0.1);
      window.__stage.debug.setPaused(paused);
    }, pauseAfterLoad);
    return { page, errors, close, floors };
  } catch (error) {
    const state = await page.evaluate(() => ({ stats: window.__stage?.stats(), seat: window.__stage?.debug.walker.currentSeat, cover: document.querySelector('.s2c-load')?.className })).catch(() => null);
    console.error(JSON.stringify({ state, errors }));
    await close();
    throw error;
  }
}
