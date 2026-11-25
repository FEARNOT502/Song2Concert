// Open the built web app (dist/) in Chrome and enter a chosen venue, mode, and optional seat.
// Shared by all venue export/probe scripts under docs/ue5/venues/.
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';
import { preview } from 'vite';

export const root = fileURLToPath(new URL('../../../', import.meta.url));

const MODE_BUTTONS = {
  general: { theater: 'OPEN PIT', default: 'GENERAL' },
  360: { default: '360' },
  op: { theater: 'OP SEATING' },
};

export async function openVenue({
  venueId,
  venueLabel,
  mode = 'general',
  seat = null,
  headed = false,
  port = 5181,
  viewport = { width: 2560, height: 1440 },
} = {}) {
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
    page.setDefaultTimeout(180_000);
    const errors = [];
    page.on('pageerror', (e) => errors.push(String(e)));
    await page.goto(`http://127.0.0.1:${port}${base}?debug`, { waitUntil: 'domcontentloaded' });
    await page.waitForFunction(() => Boolean(window.__stage && document.querySelector('.s2c-load.is-done')), undefined, { timeout: 180_000, polling: 500 });

    const alreadyAtTarget = await page.evaluate(({ venueId, mode, seat }) => {
      const st = window.__stage.stats();
      const cur = window.__stage.debug.walker.currentSeat;
      if (st.venue !== venueId) return false;
      if (mode && st.mode != null && st.mode !== mode) return false;
      if (seat) return cur && cur.block === seat.block && Number(cur.row) === Number(seat.row) && Number(cur.num) === Number(seat.num);
      return venueId !== 'theater' && !cur;
    }, { venueId, mode, seat });

    if (!alreadyAtTarget) {
      const click = (locator) => locator.evaluate((button) => button.click());

      await click(page.getByRole('button', { name: /^Venue /i }));
      await click(page.getByRole('option').filter({ has: page.getByText(venueLabel, { exact: true }) }));

      const modeMap = MODE_BUTTONS[mode];
      const modeButtonText = modeMap?.[venueId] || modeMap?.default;
      if (modeButtonText) {
        const modeBtn = page.getByRole('button', { name: modeButtonText, exact: true });
        if (await modeBtn.count()) await click(modeBtn.first());
      }

      const blockSelect = page.getByLabel(venueId === 'theater' ? 'Floor' : 'Block', { exact: true });
      if (await blockSelect.count()) {
        if (seat) {
          await blockSelect.selectOption(String(seat.block));
          const rowSelect = page.getByLabel('Row', { exact: true });
          if (await rowSelect.count() && !(await rowSelect.isDisabled())) {
            await rowSelect.selectOption(String(seat.row));
          }
          const seatSelect = page.getByLabel('Seat', { exact: true });
          if (await seatSelect.count() && !(await seatSelect.isDisabled())) {
            await seatSelect.selectOption(String(seat.num));
          }
        } else if (venueId !== 'theater') {
          const hasFoh = await blockSelect.locator('option[value="FOH"]').count();
          if (hasFoh) await blockSelect.selectOption('FOH');
        }
      }

      await click(page.getByRole('button', { name: /^ENTER/ }));
      await page.waitForFunction(({ venueId, mode, seat }) => {
        const stage = window.__stage;
        if (!stage) return false;
        const st = stage.stats();
        if (st.venue !== venueId) return false;
        if (mode && st.mode != null && st.mode !== mode) return false;
        const cur = stage.debug.walker.currentSeat;
        if (seat) {
          if (!cur || cur.block !== seat.block || Number(cur.row) !== Number(seat.row) || Number(cur.num) !== Number(seat.num)) {
            return false;
          }
        } else if (venueId !== 'theater' && cur) {
          return false;
        }
        return Boolean(document.querySelector('.s2c-load.is-done') && stage.debug.venue?.root);
      }, { venueId, mode, seat }, { timeout: 180_000, polling: 500 });
    }
    await page.waitForTimeout(1500);
    return { page, errors, close };
  } catch (error) {
    await close();
    throw error;
  }
}
