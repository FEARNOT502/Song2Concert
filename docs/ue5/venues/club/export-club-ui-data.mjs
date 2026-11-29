// Export Club UE metadata (no seats or block map) from the live web scene.
//
//   node docs/ue5/venues/club/export-club-ui-data.mjs
//
// Writes ue5/Content/NonAssets/Venues/club.ue.json
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { openVenue, root } from '../web-venue-session.mjs';

const outDir = path.join(root, 'ue5', 'Content', 'NonAssets', 'Venues');
await mkdir(outDir, { recursive: true });

const { page, close } = await openVenue({
  venueId: 'club',
  venueLabel: 'Club',
  mode: null,
  seat: null,
});
try {
  const ueMeta = await page.evaluate(() => {
    const { pipe, walker, venue } = window.__stage.debug;
    const cam = pipe.camera;
    const r4 = (x) => Math.round(x * 1e4) / 1e4;
    const fohEye = cam.position.toArray().map(r4);
    const stageTarget = (venue.stageTarget || walker.home.target).toArray().map(r4);
    return {
      map: '/Game/Maps/Club',
      fohEye,
      stageTarget,
      defaultSeat: null,
      camera: {
        pos: fohEye,
        target: stageTarget,
        fov: cam.fov,
        near: cam.near,
        far: cam.far,
      },
      hazeDensity: venue.hazeDensity ?? 0.0022,
      beamGain: venue.beamGain ?? 0.45,
    };
  });
  await writeFile(path.join(outDir, 'club.ue.json'), JSON.stringify(ueMeta, null, 2));
  console.log(JSON.stringify(ueMeta, null, 2));
} finally {
  await close();
}
