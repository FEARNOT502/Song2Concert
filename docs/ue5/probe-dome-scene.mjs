// List what the web Tokyo Dome GENERAL scene is made of, to plan the UE export.
//   node docs/ue5/probe-dome-scene.mjs [--headed]
// Writes .ue5-local/export/dome-scene-probe.json.
import { mkdir, writeFile } from 'node:fs/promises';
import { openDome } from './web-dome-session.mjs';

const { page, errors, close } = await openDome({ headed: process.argv.includes('--headed') });
try {
  const probe = await page.evaluate(() => {
    const { pipe } = window.__stage.debug;
    const venue = window.__stage.debug.venue;
    const tri = (g) => (g?.index ? g.index.count : g?.attributes?.position?.count ?? 0) / 3;
    const summarize = (obj) => {
      const s = { meshes: 0, instanced: 0, instances: 0, tris: 0, points: 0, lines: 0, lights: 0, hidden: 0, mats: {}, attrs: {} };
      obj.traverse((o) => {
        if (!o.visible) { s.hidden++; return; }
        if (o.isLight) s.lights++;
        if (o.isPoints) s.points++;
        if (o.isLine || o.isLineSegments) s.lines++;
        if (o.isMesh) {
          const n = o.isInstancedMesh ? o.count : 1;
          s.meshes++; if (o.isInstancedMesh) { s.instanced++; s.instances += n; }
          s.tris += tri(o.geometry) * n;
          for (const m of [].concat(o.material)) s.mats[m.type] = (s.mats[m.type] || 0) + 1;
          for (const a of Object.keys(o.geometry.attributes)) s.attrs[a] = (s.attrs[a] || 0) + 1;
        }
      });
      s.tris = Math.round(s.tris);
      return s;
    };
    const children = (obj, depth) => obj.children.map((c) => ({
      name: c.name, type: c.type, visible: c.visible, ...summarize(c),
      ...(depth > 0 && c.children.length && c.children.length < 60 ? { children: children(c, depth - 1) } : { childCount: c.children.length }),
    }));
    return {
      sceneChildren: pipe.scene.children.map((c) => ({ name: c.name, type: c.type, isVenueRoot: c === venue?.root })),
      venueKeys: venue ? Object.keys(venue) : null,
      total: summarize(venue.root),
      tree: children(venue.root, 2),
    };
  });
  await mkdir(new URL('../../.ue5-local/export/', import.meta.url), { recursive: true });
  await writeFile(new URL('../../.ue5-local/export/dome-scene-probe.json', import.meta.url), JSON.stringify({ ...probe, errors }, null, 2));
  console.log(JSON.stringify({ total: probe.total, venueKeys: probe.venueKeys, sceneChildren: probe.sceneChildren, top: probe.tree.map(({ children: _c, ...r }) => r), errors }, null, 1));
} finally {
  await close();
}
