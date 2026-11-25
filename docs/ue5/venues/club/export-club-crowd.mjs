// Export the Club crowd (~303 standing crowd3D people) and 16 3D people meshes.
//
//   node docs/ue5/venues/club/export-club-crowd.mjs [--headed]
//
// Writes to .ue5-local/export/club/crowd/:
//   people.glb     16 meshes P_h<hair>_<down|oneup|bothup|seated>
//   crowd.json     people3d, stage, camera (Club uses crowd3D instanced meshes)
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openVenue, root } from '../web-venue-session.mjs';

const outDir = path.join(root, '.ue5-local', 'export', 'club', 'crowd');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: {
    contents: `
      import * as THREE from 'three';
      import { GLTFExporter } from 'three/examples/jsm/exporters/GLTFExporter.js';
      import { humanGeometry, SHOULDER_X, SHOULDER_Y } from './src/three/people.js';
      window.S2CCrowd = { THREE, GLTFExporter, humanGeometry, SHOULDER_X, SHOULDER_Y };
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
  venueId: 'club',
  venueLabel: 'Club',
  mode: null,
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
    const { THREE, GLTFExporter, humanGeometry, SHOULDER_X, SHOULDER_Y } = window.S2CCrowd;
    const { pipe } = window.__stage.debug;
    const venue = window.__stage.debug.venue;
    venue.root.updateWorldMatrix(true, true);
    const r = (v, k = 1e4) => Math.round(v * k) / k;

    const crowdMeshes = [];
    venue.root.traverse((o) => {
      if (o.isMesh && o.geometry.attributes.iLook && o.geometry.attributes.aPart) {
        crowdMeshes.push(o);
      }
    });
    if (!crowdMeshes.length) throw new Error('no crowd3D meshes in the scene');

    const mw = new THREE.Matrix4();
    const p = new THREE.Vector3();
    const q = new THREE.Quaternion();
    const s = new THREE.Vector3();
    const fwd = new THREE.Vector3();
    const col = new THREE.Color();
    const people = [];
    crowdMeshes.forEach((mesh, variantIdx) => {
      const look = mesh.geometry.attributes.iLook;
      const hair = mesh.geometry.attributes.iHair;
      const cnt = mesh.count ?? mesh.geometry.instanceCount ?? 0;
      for (let i = 0; i < cnt; i++) {
        mesh.getMatrixAt(i, mw);
        mw.premultiply(mesh.matrixWorld).decompose(p, q, s);
        fwd.set(0, 0, 1).applyQuaternion(q);
        const turn = Math.atan2(fwd.x, fwd.z);
        const raise = look.getY(i);
        const arm = look.getZ(i);
        const skin = look.getW(i);
        if (mesh.instanceColor) mesh.getColorAt(i, col);
        else col.setRGB(0.2, 0.2, 0.2);
        const hr = hair ? [r(hair.getX(i)), r(hair.getY(i)), r(hair.getZ(i))] : [0.05, 0.04, 0.04];
        const pose = arm === 2 ? 'bothup' : raise > 0.35 ? 'oneup' : 'down';
        people.push({
          pos: [r(p.x), r(p.y), r(p.z)],
          h: r(s.y),
          turn: r(turn),
          hair: variantIdx % 4,
          pose,
          data: [r(col.r), r(col.g), r(col.b), r(skin), ...hr],
        });
      }
    });

    const stage = [0, 0.6, 1.6];

    const rotX = (a) => new THREE.Matrix3().set(1, 0, 0, 0, Math.cos(a), -Math.sin(a), 0, Math.sin(a), Math.cos(a));
    const rotZ = (a) => new THREE.Matrix3().set(Math.cos(a), -Math.sin(a), 0, Math.sin(a), Math.cos(a), 0, 0, 0, 1);
    const armRot = (side, ax, ay) => rotZ(-side * ax * 0.18 + ay).multiply(rotX(-ax));
    const DOWN = 0.08, UP = 2.35;
    const poses = { down: { '-1': DOWN, '1': DOWN }, oneup: { '-1': DOWN, '1': UP }, bothup: { '-1': UP, '1': UP }, seated: null };
    const group = new THREE.Group();
    for (let hair = 0; hair < 4; hair++) {
      for (const [pose, arms] of Object.entries(poses)) {
        const g = humanGeometry(arms ? 'stand' : 'seated', { hair, detail: 1, legs: true }).toNonIndexed();
        const pos = g.attributes.position, nor = g.attributes.normal, part = g.attributes.aPart, armAttr = g.attributes.aArm;
        const pv = new THREE.Vector3(), qv = new THREE.Vector3();
        for (let i = 0; i < pos.count; i++) {
          const side = armAttr.getX(i);
          if (side === 0 || !arms) continue;
          const m = armRot(side, arms[String(side)], 0);
          const sh = new THREE.Vector3(side * SHOULDER_X, SHOULDER_Y, 0);
          pv.fromBufferAttribute(pos, i).sub(sh).applyMatrix3(m).add(sh);
          pos.setXYZ(i, pv.x, pv.y, pv.z);
          qv.fromBufferAttribute(nor, i).applyMatrix3(m).normalize();
          nor.setXYZ(i, qv.x, qv.y, qv.z);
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
      }
    }
    const glb = await new GLTFExporter().parseAsync(group, { binary: true });
    const save = async (name, body) => {
      const res = await fetch(`/__s2c_save/${name}`, { method: 'POST', body });
      if (!res.ok) throw new Error(name);
    };
    await save('people.glb', glb);
    await save('crowd.json', JSON.stringify({ people3d: people, stage, camera: pipe.camera.position.toArray() }));
    const poseCounts = {};
    for (const x of people) poseCounts[x.pose] = (poseCounts[x.pose] || 0) + 1;
    return { people: people.length, poseCounts, stage, glbBytes: glb.byteLength };
  });
  console.log(JSON.stringify({ report, saved, errors }, null, 2));
} finally {
  await close();
}
