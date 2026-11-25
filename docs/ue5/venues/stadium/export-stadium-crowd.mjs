// Export the Stadium crowd, aisle markers (filtering out 850 m sky stars), fanlights, and 16 3D people meshes.
//
//   node docs/ue5/venues/stadium/export-stadium-crowd.mjs [--mode general|360] [--headed]
//
// Writes to .ue5-local/export/<stadium|stadium-360>/crowd/:
//   people.glb     16 meshes P_h<hair>_<down|oneup|bothup|seated>
//   crowd.json     people, aisleLights, tops, hairs, stage, camera
//   fanlights.json points + round/turn for M_S2C_Stick
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openVenue, root } from '../web-venue-session.mjs';

const modeArgIdx = process.argv.indexOf('--mode');
const mode = modeArgIdx > 0 && process.argv[modeArgIdx + 1] === '360' ? '360' : 'general';
const key = mode === '360' ? 'stadium-360' : 'stadium';
const outDir = path.join(root, '.ue5-local', 'export', key, 'crowd');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: {
    contents: `
      import * as THREE from 'three';
      import { GLTFExporter } from 'three/examples/jsm/exporters/GLTFExporter.js';
      import { humanGeometry, SHOULDER_X, SHOULDER_Y, TOPS, HAIR } from './src/three/people.js';
      window.S2CCrowd = { THREE, GLTFExporter, humanGeometry, SHOULDER_X, SHOULDER_Y, TOPS, HAIR };
    `,
    resolveDir: root,
    loader: 'js',
  },
  bundle: true,
  format: 'iife',
  write: false,
  logLevel: 'error',
  loader: { '.png': 'dataurl', '.jpg': 'dataurl', '.glsl': 'text' },
});

const { page, errors, close } = await openVenue({
  venueId: 'stadium',
  venueLabel: 'Stadium',
  mode,
  seat: null,
  headed: process.argv.includes('--headed'),
});
try {
  const saved = {};
  await page.route('**/__s2c_save/**', async (route) => {
    const name = path.basename(new URL(route.request().url()).pathname);
    const body = route.request().postDataBuffer();
    await writeFile(path.join(outDir, name), body);
    saved[name] = body.length;
    await route.fulfill({ status: 200, body: 'ok' });
  });
  await page.addScriptTag({ content: bundle.outputFiles[0].text });

  const report = await page.evaluate(async () => {
    const { THREE, GLTFExporter, humanGeometry, SHOULDER_X, SHOULDER_Y, TOPS, HAIR } = window.S2CCrowd;
    const { pipe } = window.__stage.debug;
    const venue = window.__stage.debug.venue;
    venue.root.updateWorldMatrix(true, true);
    const r = (v, k = 1e4) => Math.round(v * k) / k;

    let crowd = null;
    const pointGroups = [];
    const fanPoints = [];
    venue.root.traverse((o) => {
      if (o.isMesh && o.geometry.attributes.iPos && o.geometry.attributes.iLook) crowd = o;
      if (o.isPoints && o.geometry.attributes.aLook) pointGroups.push(o);
      if (o.isPoints && o.userData.crowdLights) {
        const { position, aLook, aZone, aPlace } = o.geometry.attributes;
        const w = new THREE.Vector3();
        o.updateWorldMatrix(true, false);
        for (let i = 0; i < position.count; ++i) {
          w.fromBufferAttribute(position, i).applyMatrix4(o.matrixWorld);
          fanPoints.push([
            r(w.x), r(w.y), r(w.z),
            aLook.getX(i), aLook.getZ(i), aLook.getW(i),
            aZone.getX(i), aZone.getY(i), aZone.getZ(i), aZone.getW(i),
            aPlace.getX(i), aPlace.getY(i),
          ]);
        }
      }
    });
    if (!crowd) throw new Error('no silhouette crowd in the scene');
    if (!fanPoints.length) throw new Error('no crowdLights Points in the scene');

    const P = crowd.geometry.attributes.iPos;
    const L = crowd.geometry.attributes.iLook;
    const n = crowd.geometry.instanceCount;
    const mw = crowd.matrixWorld;
    const v = new THREE.Vector3();
    const people = [];
    for (let i = 0; i < n; i++) {
      v.set(P.getX(i), P.getY(i), P.getZ(i)).applyMatrix4(mw);
      people.push([r(v.x), r(v.y), r(v.z), r(P.getW(i)), L.getX(i), L.getY(i), r(L.getZ(i)), r(L.getW(i))]);
    }

    const aisleLights = [];
    let skippedStars = 0;
    for (const pts of pointGroups) {
      if (pts.userData.crowdLights) continue;
      const pos = pts.geometry.attributes.position;
      const look = pts.geometry.attributes.aLook;
      for (let i = 0; i < pos.count; i++) {
        v.fromBufferAttribute(pos, i).applyMatrix4(pts.matrixWorld);
        const size = look.getZ(i);
        const phoneFlag = look.getW(i);
        // Stadium sky has 700 stars at radius 850 m (y up to ~850 m, r ~850 m); filter to actual aisle markers.
        if (v.y > 80 || Math.hypot(v.x, v.z - 64) > 300) {
          skippedStars++;
          continue;
        }
        if (Math.abs(size - 0.04) < 1e-4 && phoneFlag === 1) {
          aisleLights.push([r(v.x), r(v.y), r(v.z), look.getX(i), look.getY(i), size, phoneFlag]);
        }
      }
    }
    const stage = venue.stageTarget ? venue.stageTarget.toArray().map((x) => r(x)) : null;

    const rotX = (a) => new THREE.Matrix3().set(1, 0, 0, 0, Math.cos(a), -Math.sin(a), 0, Math.sin(a), Math.cos(a));
    const rotZ = (a) => new THREE.Matrix3().set(Math.cos(a), -Math.sin(a), 0, Math.sin(a), Math.cos(a), 0, 0, 0, 1);
    const armRot = (side, ax, ay) => rotZ(-side * ax * 0.18 + ay).multiply(rotX(-ax));
    const DOWN = 0.08, UP = 2.35;
    const poses = { down: { '-1': DOWN, '1': DOWN }, oneup: { '-1': DOWN, '1': UP }, bothup: { '-1': UP, '1': UP }, seated: null };
    const group = new THREE.Group();
    const stats = {};
    for (let hair = 0; hair < 4; hair++) {
      for (const [pose, arms] of Object.entries(poses)) {
        const g = humanGeometry(arms ? 'stand' : 'seated', { hair, detail: 1, legs: true }).toNonIndexed();
        const pos = g.attributes.position, nor = g.attributes.normal, part = g.attributes.aPart, arm = g.attributes.aArm;
        const p = new THREE.Vector3(), q = new THREE.Vector3();
        for (let i = 0; i < pos.count; i++) {
          const side = arm.getX(i);
          if (side === 0 || !arms) continue;
          const m = armRot(side, arms[String(side)], 0);
          const sh = new THREE.Vector3(side * SHOULDER_X, SHOULDER_Y, 0);
          p.fromBufferAttribute(pos, i).sub(sh).applyMatrix3(m).add(sh);
          pos.setXYZ(i, p.x, p.y, p.z);
          q.fromBufferAttribute(nor, i).applyMatrix3(m).normalize();
          nor.setXYZ(i, q.x, q.y, q.z);
        }
        const uv = new Float32Array(pos.count * 2);
        for (let i = 0; i < pos.count; i++) uv[i * 2] = part.getX(i);
        const out = new THREE.BufferGeometry();
        out.setAttribute('position', pos);
        out.setAttribute('normal', nor);
        out.setAttribute('uv', new THREE.BufferAttribute(uv, 2));
        out.computeBoundingBox();
        const mesh = new THREE.Mesh(out, new THREE.MeshStandardMaterial({ color: 0xffffff, roughness: 0.85, name: 'person' }));
        mesh.name = `P_h${hair}_${pose}`;
        group.add(mesh);
        stats[mesh.name] = { tris: pos.count / 3, minY: r(out.boundingBox.min.y), maxY: r(out.boundingBox.max.y) };
      }
    }
    const glb = await new GLTFExporter().parseAsync(group, { binary: true });
    const save = async (name, body) => {
      const res = await fetch(`/__s2c_save/${name}`, { method: 'POST', body });
      if (!res.ok) throw new Error(name);
    };
    await save('people.glb', glb);
    const tops = TOPS.map((h) => new THREE.Color(h).toArray().map((x) => r(x)));
    const hairs = HAIR.map((h) => new THREE.Color(h).toArray().map((x) => r(x)));
    await save('crowd.json', JSON.stringify({ people, lights: aisleLights, tops, hairs, stage, camera: pipe.camera.position.toArray() }));
    await save('fanlights.json', JSON.stringify({ points: fanPoints, round: Number(!!venue.round), turn: venue.splitTurn ?? 0 }));
    const cells = {};
    for (const p of people) cells[p[4]] = (cells[p[4]] || 0) + 1;
    return {
      people: people.length,
      cells,
      fanlights: fanPoints.length,
      aisleLights: aisleLights.length,
      skippedStars,
      round: Number(!!venue.round),
      turn: venue.splitTurn ?? 0,
      stage,
      glbBytes: glb.byteLength,
    };
  });
  console.log(JSON.stringify({ mode, key, report, saved, errors }, null, 2));
} finally {
  await close();
}
