// Export the Tokyo Dome 360 crowd for the UE port.
//
//   node docs/ue5/venues/TokyoDome360/export-crowd.mjs
//
// The web draws the dome crowd as camera-facing cut-outs (people.js silhouettes(): iPos = x,y,z,height,
// iLook = atlas cell, top colour index, skin, random) and the lightsticks / phone torches as Points
// (lightPoints(): position, aLook = phase, palette index, size, phone flag). UE stands real 3D people in the
// same places instead, built from the web's own humanGeometry(): 4 hair styles x 3 arm poses, the arms
// turned with the same rotation the web's person shader uses (people.js armRot / armAngle).
//
// Writes .ue5-local/export/dome-360/crowd/:
//   people.glb   16 meshes P_h<hair>_<down|oneup|bothup|seated>, metres, +Y up, front +Z, floor at y=0 (seated: hips over the origin); TEXCOORD_0.x = body part
//                (0 top, 1 skin, 2 hair, 3 pants, 4 shoes), as people.js personMaterial colours them
//   crowd.json   people [x,y,z,h,cell,top,skin,rnd], lights [x,y,z,phase,palette,size,phone], tops, hairs, stage
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openDome360, root } from './web-dome-360-session.mjs';

const outDir = path.join(root, '.ue5-local', 'export', 'dome-360', 'crowd');
await mkdir(outDir, { recursive: true });
const bundle = await build({
  stdin: {
    contents: `
      import * as THREE from 'three';
      import { GLTFExporter } from 'three/examples/jsm/exporters/GLTFExporter.js';
      import { humanGeometry, SHOULDER_X, SHOULDER_Y, TOPS, HAIR } from './src/three/people.js';
      window.S2CCrowd = { THREE, GLTFExporter, humanGeometry, SHOULDER_X, SHOULDER_Y, TOPS, HAIR };`,
    resolveDir: root, loader: 'js',
  },
  bundle: true, format: 'iife', write: false, logLevel: 'error',
  loader: { '.png': 'dataurl', '.jpg': 'dataurl', '.glsl': 'text' },
});

const { page, errors, close } = await openDome360();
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

    // the crowd and the lights, as the scene holds them
    let crowd = null;
    const lights = [];
    venue.root.traverse((o) => {
      if (o.isMesh && o.geometry.attributes.iPos && o.geometry.attributes.iLook) crowd = o;
      if (o.isPoints && o.geometry.attributes.aLook) lights.push(o);
    });
    if (!crowd) throw new Error('no silhouette crowd in the scene');
    const P = crowd.geometry.attributes.iPos, L = crowd.geometry.attributes.iLook;
    const n = crowd.geometry.instanceCount;
    const mw = crowd.matrixWorld, v = new THREE.Vector3();
    const people = [];
    for (let i = 0; i < n; i++) {
      v.set(P.getX(i), P.getY(i), P.getZ(i)).applyMatrix4(mw);
      people.push([r(v.x), r(v.y), r(v.z), r(P.getW(i)), L.getX(i), L.getY(i), r(L.getZ(i)), r(L.getW(i))]);
    }
    const sticks = [];
    for (const pts of lights) {
      const pos = pts.geometry.attributes.position, look = pts.geometry.attributes.aLook;
      for (let i = 0; i < pos.count; i++) {
        v.fromBufferAttribute(pos, i).applyMatrix4(pts.matrixWorld);
        sticks.push([r(v.x), r(v.y), r(v.z), r(look.getX(i)), r(look.getY(i)), r(look.getZ(i)), r(look.getW(i))]);
      }
    }
    const fanPoints = [];
    for (const pts of lights) {
      if (!pts.userData.crowdLights) continue;
      const { position, aLook, aZone, aPlace } = pts.geometry.attributes;
      for (let i = 0; i < position.count; i++) {
        v.fromBufferAttribute(position, i).applyMatrix4(pts.matrixWorld);
        fanPoints.push([...v.toArray(), aLook.getX(i), aLook.getZ(i), aLook.getW(i),
          aZone.getX(i), aZone.getY(i), aZone.getZ(i), aZone.getW(i), aPlace.getX(i), aPlace.getY(i)]);
      }
    }
    if (!fanPoints.length) throw new Error('No programmed fanlights');
    const stage = venue.stageTarget ? venue.stageTarget.toArray().map((x) => r(x)) : null;

    // 12 people: hair 0..3 x arms down / right up / both up, arms turned as people.js armRot does
    const rotX = (a) => new THREE.Matrix3().set(1, 0, 0, 0, Math.cos(a), -Math.sin(a), 0, Math.sin(a), Math.cos(a));
    const rotZ = (a) => new THREE.Matrix3().set(Math.cos(a), -Math.sin(a), 0, Math.sin(a), Math.cos(a), 0, 0, 0, 1);
    const armRot = (side, ax, ay) => rotZ(-side * ax * 0.18 + ay).multiply(rotX(-ax));
    const DOWN = 0.08, UP = 2.35;   // people.js armAngle: low 0.08, high 2.2 + 0.35 * own(8)
    // standing (the field, cell 5) with three arm poses; seated (the stands, cell 4: the web's waist-up cut-outs, head ~1.1 m)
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
    const save = async (name, body) => { const res = await fetch(`/__s2c_save/${name}`, { method: 'POST', body }); if (!res.ok) throw new Error(name); };
    await save('people.glb', glb);
    const tops = TOPS.map((h) => new THREE.Color(h).toArray().map((x) => r(x)));
    const hairs = HAIR.map((h) => new THREE.Color(h).toArray().map((x) => r(x)));
    await save('crowd.json', JSON.stringify({ people, lights: sticks, tops, hairs, stage, camera: pipe.camera.position.toArray() }));
    await save('fanlights.json', JSON.stringify({ points: fanPoints, round: Number(venue.round), turn: venue.splitTurn ?? 0 }));
    const cells = {};
    for (const p of people) cells[p[4]] = (cells[p[4]] || 0) + 1;
    return { people: people.length, cells, lightsticks: sticks.length, lightGroups: lights.map((l) => l.geometry.attributes.position.count),
      stage, meshes: stats, glbBytes: glb.byteLength };
  });
  console.log(JSON.stringify({ report, saved, errors }, null, 1));
} finally {
  await close();
}
