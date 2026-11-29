// Export the live KSPO DOME 360 scene at the picker FOH, including every rendered chair.
//
//   npm.cmd run build   (dist/ must match the source)
//   node docs/ue5/venues/KspoDome360/export-scene.mjs
//
// Writes to .ue5-local/export/kspo-360/:
//   structure.glb   every visible non-instanced mesh, geometry baked to world space (web metres, +Y up)
//   instanced.glb   one prototype mesh per InstancedMesh, in its local space
//   venue.json      per-instance world transforms [px,py,pz, qx,qy,qz,qw, sx,sy,sz] (+ instance colours),
//                   per-mesh material facts (vertex colours, colour, roughness, ...), lights, skipped objects
import { appendFile, mkdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openKspo360, root } from './web-kspo-360-session.mjs';

const outDir = path.join(root, '.ue5-local', 'export', 'kspo-360');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: {
    contents: "import { GLTFExporter } from 'three/examples/jsm/exporters/GLTFExporter.js'; window.S2CGLTFExporter = GLTFExporter;",
    resolveDir: root, loader: 'js',
  },
  bundle: true, format: 'iife', write: false, logLevel: 'error',
});

const { page, errors, close } = await openKspo360();
try {
  const saved = {};
  await page.route('**/__s2c_save/**', async (route) => {
    // large files come in parts (?part=i): Playwright hands a request body over as one string
    const url = new URL(route.request().url());
    const name = path.basename(url.pathname), part = Number(url.searchParams.get('part') ?? 0);
    const body = route.request().postDataBuffer();
    await (part ? appendFile : writeFile)(path.join(outDir, name), body);
    saved[name] = (part ? saved[name] : 0) + body.length;
    await route.fulfill({ status: 200, body: 'ok' });
  });
  page.on('console', (m) => { if (m.type() === 'warning' || m.type() === 'error') errors.push(`${m.type()}: ${m.text()}`.slice(0, 300)); });
  await page.addScriptTag({ content: bundle.outputFiles[0].text });

  // meshes the same as GENERAL's (name and facts) are not exported again: the map uses /Game/Porting/KspoDome's
  const referencePath = path.join(root, '.ue5-local', 'export', 'kspo', 'venue.json');
  const reference = JSON.parse(await readFile(referencePath, 'utf8')).meshes;
  const report = await page.evaluate(async (reference) => {
    const { pipe } = window.__stage.debug;
    const venue = window.__stage.debug.venue;
    window.__stage.debug.setPaused(true);
    const rootObj = venue.root;
    rootObj.updateWorldMatrix(true, true);
    window.__stage.debug.drawFrame(0.016);
    pipe.scene.updateMatrixWorld(true);
    const seatPosition = (x, y, z) => [x, y, z].map((v) => Math.round(v * 1e4)).join(',');
    const stands = new Set(venue.seats.map(({ x, y, z }) => seatPosition(x, y, z)));
    const lightsByRole = [];
    const screenMeshes = [];
    const seatMeshes = [];
    const floorSeatMeshes = [];
    const fixtureMeshes = {};
    const flashMeshes = {};
    const lensKinds = new Map([[.084, 'beam'], [.108, 'spot'], [.041, 'wash'], [.112, 'par']]);
    const reused = {};
    const sameAsGeneral = (name, info) => info.role !== 'production'
      && reference[name] && JSON.stringify(reference[name]) === JSON.stringify(info);
    const reuse = (name, part) => {
      reused[name] = '/Game/Porting/KspoDome/Venue/' + part + '/StaticMeshes/' + name;
    };
    const production = rootObj.children.findIndex((child) => child.name === 'KR1');
    if (production < 0) throw new Error('Missing KR1 production group');
    const special = (o) => {
      let branch = o;
      while (branch.parent && branch.parent !== rootObj) branch = branch.parent;
      return rootObj.children.indexOf(branch) < production ? 'building' : 'production';
    };

    let MeshC, StdMat;
    rootObj.traverse((o) => {
      if (o.isMesh && !o.isInstancedMesh && !MeshC) MeshC = o.constructor;
      if (o.material?.type === 'MeshStandardMaterial' && !StdMat) StdMat = o.material.constructor;
    });
    const Group = rootObj.constructor;
    const V = rootObj.position.constructor, Q = rootObj.quaternion.constructor, M4 = rootObj.matrixWorld.constructor;
    const structure = new Group(), proto = new Group();
    const meshes = {}, instances = [], lights = [];
    const skipped = { hidden: 0, points: [], lines: 0, shaderMaterials: [], strippedMaps: [] };
    const fallback = new StdMat({ color: 0x808080, roughness: 0.8 });
    const used = new Map();
    const uname = (prefix, base) => {
      const b = (base || 'mesh').replace(/[^A-Za-z0-9]+/g, '_').replace(/^_|_$/g, '').slice(0, 40) || 'mesh';
      const n = (used.get(b) || 0) + 1;
      used.set(b, n);
      return `${prefix}_${b}_${n}`;
    };
    const label = (o) => {
      for (let p = o; p && p !== rootObj; p = p.parent) if (p.name) return p.name;
      return o.type;
    };
    const r = (v, k = 1e4) => Math.round(v * k) / k;

    const okImage = (t) => {
      if (!t || t.isCompressedTexture || t.isVideoTexture || t.isRenderTargetTexture || t.isCubeTexture) return false;
      const img = t.image;
      if (!img) return false;
      if (img instanceof HTMLImageElement || img instanceof HTMLCanvasElement || img instanceof ImageBitmap
        || (typeof OffscreenCanvas !== 'undefined' && img instanceof OffscreenCanvas)) return img.width > 0 && img.height > 0;
      return !!(img.data && (img.data instanceof Uint8Array || img.data instanceof Uint8ClampedArray) && img.width && img.height);
    };
    const MAPS = ['map', 'normalMap', 'roughnessMap', 'metalnessMap', 'aoMap', 'emissiveMap', 'alphaMap', 'bumpMap',
      'clearcoatMap', 'clearcoatNormalMap', 'clearcoatRoughnessMap', 'sheenColorMap', 'sheenRoughnessMap',
      'transmissionMap', 'thicknessMap', 'specularIntensityMap', 'specularColorMap', 'iridescenceMap', 'anisotropyMap'];
    // GLTFExporter draws maps with drawImage (e.g. when merging roughness+metalness), which a DataTexture's
    // {data,width,height} is not: copy those pixels into a canvas, same rows, same flipY.
    const isDrawable = (img) => img instanceof HTMLImageElement || img instanceof HTMLCanvasElement || img instanceof ImageBitmap
      || (typeof OffscreenCanvas !== 'undefined' && img instanceof OffscreenCanvas);
    const texCache = new Map();
    const drawable = (t) => {
      if (isDrawable(t.image)) return t;
      if (texCache.has(t)) return texCache.get(t);
      const { data, width, height } = t.image;
      const canvas = document.createElement('canvas');
      canvas.width = width; canvas.height = height;
      const px = new Uint8ClampedArray(width * height * 4);
      const ch = data.length / (width * height);   // RGBA, RGB, RG or R
      for (let i = 0; i < width * height; i++) {
        px[i * 4] = data[i * ch];
        px[i * 4 + 1] = data[i * ch + (ch > 1 ? 1 : 0)];
        px[i * 4 + 2] = data[i * ch + (ch > 2 ? 2 : 0)];
        px[i * 4 + 3] = ch > 3 ? data[i * ch + 3] : 255;
      }
      canvas.getContext('2d').putImageData(new ImageData(px, width, height), 0, 0);
      const copy = t.clone();
      copy.image = canvas;
      texCache.set(t, copy);
      return copy;
    };
    const matCache = new Map();
    const exportMaterial = (m, where) => {
      if (matCache.has(m)) return matCache.get(m);
      let out = m;
      if (m.isShaderMaterial || m.isRawShaderMaterial) {
        skipped.shaderMaterials.push(where);
        out = fallback;
      } else {
        const bad = MAPS.filter((k) => m[k] && !okImage(m[k]));
        const data = MAPS.filter((k) => m[k] && okImage(m[k]) && !isDrawable(m[k].image));
        if (bad.length || data.length) {
          out = m.clone();
          for (const k of bad) out[k] = null;
          for (const k of data) out[k] = drawable(m[k]);
          if (bad.length) skipped.strippedMaps.push(`${where}: ${bad.join(',')}`);
        }
      }
      matCache.set(m, out);
      return out;
    };
    const facts = (m) => ({
      type: m.type, vertexColors: !!m.vertexColors, color: m.color?.toArray().map((v) => r(v)),
      roughness: m.roughness, metalness: m.metalness, transparent: !!m.transparent, opacity: m.opacity,
      side: m.side, emissive: m.emissive?.toArray().map((v) => r(v)), emissiveIntensity: m.emissiveIntensity,
      hasMap: !!m.map, transmission: m.transmission, name: m.name,
    });

    const visit = (o, force = false) => {
      if (!force && !o.visible) { skipped.hidden++; return; }
      if (o.isLOD) { visit(o.levels[0].object, true); return; }   // nearest level, whatever the camera picked
      if (o.isLight) {
        o.updateWorldMatrix(true, false);
        const p = new V().setFromMatrixPosition(o.matrixWorld);
        const t = o.target ? new V().setFromMatrixPosition(o.target.matrixWorld) : null;
        lights.push({ type: o.type, name: o.name, position: p.toArray().map((v) => r(v)), target: t?.toArray().map((v) => r(v)),
          color: o.color.toArray(), intensity: o.intensity, distance: o.distance, angle: o.angle, penumbra: o.penumbra,
          decay: o.decay, castShadow: o.castShadow, role: o.userData.offWhenDark,
          fixture: o.userData.fx?.kind });
        if (o.isSpotLight) lightsByRole.push(o.userData.offWhenDark ?? o.userData.fx?.kind ?? 'other');
      } else if (o.isPoints) {
        skipped.points.push({ name: label(o), count: o.geometry.attributes.position?.count ?? 0, attributes: Object.keys(o.geometry.attributes) });
      } else if (o.isLine) {
        skipped.lines++;
      } else if (o.isMesh) {
        if (o.geometry.attributes.iPos && o.geometry.attributes.iLook) {
          uname('S', label(o)); // reserve the name from the GENERAL traversal
          return;
        }
        const where = label(o);
        if (where === 'Equipment contact shadows') return; // replaced by UE shadows
        const material = Array.isArray(o.material) ? o.material.map((m) => exportMaterial(m, where)) : exportMaterial(o.material, where);
        const info = { label: where, role: special(o), materials: [].concat(o.material).map(facts), attributes: Object.keys(o.geometry.attributes) };
        if (o.isInstancedMesh) {
          const m = new MeshC(o.geometry, material);
          m.name = uname('I', where);
          if (sameAsGeneral(m.name, info)) reuse(m.name, 'Instanced/instanced'); else proto.add(m);
          if (info.role === 'production' && o.parent.parent === rootObj && o.parent.children.length === 2
            && o.parent.children.every((child) => child.isInstancedMesh && child.count === o.count)
            && o.count > 1 && [0x1a1c22, 0x3a3c40].includes(o.material.color?.getHex())) {
            floorSeatMeshes.push(m.name);
          }
          const lensKind = lensKinds.get(o.geometry.parameters?.radius);
          if (o.instanceColor && o.geometry.type === 'CircleGeometry' && lensKind) {
            if (fixtureMeshes[lensKind]) throw new Error('Duplicate ' + lensKind + ' lens bank');
            fixtureMeshes[lensKind] = m.name;
          }
          const dotCount = o.geometry.attributes.position.count;
          if (o.instanceColor && o.material.type === 'MeshBasicMaterial' && info.role === 'production') {
            if (dotCount === 128 || dotCount === 64) flashMeshes[m.name] = 'blinder';
            if (dotCount === 4) flashMeshes[m.name] = 'strobe';
          }
          const mw = new M4(), p = new V(), q = new Q(), s = new V(), list = [];
          for (let i = 0; i < o.count; i++) {
            o.getMatrixAt(i, mw);
            mw.premultiply(o.matrixWorld).decompose(p, q, s);
            list.push([r(p.x), r(p.y), r(p.z), r(q.x, 1e6), r(q.y, 1e6), r(q.z, 1e6), r(q.w, 1e6), r(s.x), r(s.y), r(s.z)]);
          }
          const colors = o.instanceColor ? Array.from(o.instanceColor.array.slice(0, o.count * 3), (v) => r(v)) : null;
          if (info.role === 'building' && list.length && list.filter((t) => stands.has(seatPosition(...t.slice(0, 3)))).length > list.length / 2) {
            info.role = 'seats';
            seatMeshes.push(m.name);
          }
          instances.push({ name: m.name, count: o.count, transforms: list, instanceColors: colors });
          meshes[m.name] = info;
        } else {
          const g = o.geometry.clone();
          g.applyMatrix4(o.matrixWorld);
          if (o.matrixWorld.determinant() < 0) {   // mirrored: keep the faces pointing out
            if (!g.index) g.setIndex([...Array(g.attributes.position.count).keys()]);
            const idx = g.index.array;
            for (let i = 0; i + 2 < idx.length; i += 3) { const t = idx[i + 1]; idx[i + 1] = idx[i + 2]; idx[i + 2] = t; }
            g.index.needsUpdate = true;
            info.mirrored = true;
          }
          const m = new MeshC(g, material);
          m.name = uname('S', where);
          if (o.material.uniforms?.tArt) {
            const { width: w, height: h } = o.geometry.parameters;
            const centre = o.getWorldPosition(new V()).toArray();
            const normal = new V(0, 0, 1).transformDirection(o.matrixWorld).toArray();
            screenMeshes.push({ mesh: m.name, w, h, aspect: w / h, centre, normal,
              light: !!o.parent?.userData.rect, bright: o.material.uniforms.uBright.value });
          }
          if (sameAsGeneral(m.name, info)) reuse(m.name, 'Structure/structure'); else structure.add(m);
          meshes[m.name] = info;
        }
      }
      for (const c of o.children) visit(c);
    };
    visit(rootObj);

    // KSPO's venue.seats holds the floor chairs too (one floor chair = a seat + a frame instance)
    const standsCount = instances.filter((i) => seatMeshes.includes(i.name)).reduce((total, i) => total + i.count, 0);
    const floorCount = instances.find((i) => i.name === floorSeatMeshes[0])?.count ?? 0;
    // 360's floor is standing: venue.seats carries one point per standing zone (S1..S6), no chair there
    const chairsWanted = venue.seats.filter((s) => !/^S\d+$/.test(s.block)).length;
    if (standsCount + floorCount !== chairsWanted || ![0, 2].includes(floorSeatMeshes.length)) {
      throw new Error('Chair export mismatch: ' + JSON.stringify({ standsCount, floorCount, expected: chairsWanted, floorSeatMeshes }));
    }
    const exporter = new window.S2CGLTFExporter();
    const save = async (name, obj) => {
      const buf = await exporter.parseAsync(obj, { binary: true, onlyVisible: false, maxTextureSize: 2048 });
      const PART = 64 << 20;
      for (let at = 0, part = 0; at < buf.byteLength || part === 0; at += PART, part++) {
        const res = await fetch(`/__s2c_save/${name}?part=${part}`, { method: 'POST', body: buf.slice(at, at + PART) });
        if (!res.ok) throw new Error(`save ${name} part ${part} failed`);
      }
      return buf.byteLength;
    };
    const sizes = { 'structure.glb': await save('structure.glb', structure), 'instanced.glb': await save('instanced.glb', proto) };
    const venueJson = { meshes, instances, reused, lights, fixtureMeshes, flashMeshes, floorSeatMeshes, seatMeshes: [...new Set(seatMeshes)], screenMeshes, skipped, sizes };
    const res = await fetch('/__s2c_save/venue.json', { method: 'POST', body: JSON.stringify(venueJson) });
    if (!res.ok) throw new Error('save venue.json failed');
    const tri = (g) => (g.index ? g.index.count : g.attributes.position.count) / 3;
    return {
      structureMeshes: structure.children.length, structureTris: structure.children.reduce((a, m) => a + tri(m.geometry), 0),
      prototypes: proto.children.length, instances: instances.reduce((a, i) => a + i.count, 0),
      standsCount, floorCount, reusedMeshes: Object.keys(reused).length,
      lights: lights.length, lightsByRole, seatMeshes: new Set(seatMeshes).size, screenMeshes, fixtureMeshes, flashMeshes, sizes,
      skipped: { ...skipped, shaderMaterials: skipped.shaderMaterials.length, strippedMaps: skipped.strippedMaps },
    };
  }, reference);
  console.log(JSON.stringify({ report, saved, errors: errors.slice(0, 20), errorCount: errors.length }, null, 2));
} finally {
  await close();
}
