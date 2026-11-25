// Export the live Theater OP SEATING scene at 1F row 9 seat 23, including every rendered chair.
//
//   npm.cmd run build   (dist/ must match the source)
//   node docs/ue5/venues/TheaterOp/export-scene.mjs
//
// Writes to .ue5-local/export/theater/:
//   structure.glb   every visible non-instanced mesh, geometry baked to world space (web metres, +Y up)
//   instanced.glb   one prototype mesh per InstancedMesh, in its local space
//   venue.json      per-instance world transforms [px,py,pz, qx,qy,qz,qw, sx,sy,sz] (+ instance colours),
//                   per-mesh material facts (vertex colours, colour, roughness, ...), lights, skipped objects
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openTheater, root } from './web-theater-session.mjs';

const outDir = path.join(root, '.ue5-local', 'export', 'theater-op');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: {
    contents: [
      "import { GLTFExporter } from 'three/examples/jsm/exporters/GLTFExporter.js';",
      "import { Float32BufferAttribute } from 'three';",
      "window.S2CGLTFExporter = GLTFExporter; window.S2CFloat32Attribute = Float32BufferAttribute;",
    ].join('\n'),
    resolveDir: root, loader: 'js',
  },
  bundle: true, format: 'iife', write: false, logLevel: 'error',
});

const { page, errors, close } = await openTheater({ pauseAfterLoad: true });
try {
  const saved = {};
  await page.route('**/__s2c_save/**', async (route) => {
    const name = path.basename(new URL(route.request().url()).pathname);
    const body = route.request().postDataBuffer();
    await writeFile(path.join(outDir, name), body);
    saved[name] = body.length;
    await route.fulfill({ status: 200, body: 'ok' });
  });
  page.on('console', (m) => { if (m.type() === 'warning' || m.type() === 'error') errors.push(`${m.type()}: ${m.text()}`.slice(0, 300)); });
  await page.addScriptTag({ content: bundle.outputFiles[0].text });

  const file = path.join(root, 'ue5', 'Content', 'NonAssets', 'Venues', 'theater-op-seats.json');
  const catalog = JSON.parse(await readFile(file, 'utf8'));
  const positions = Object.values(catalog.seats).flatMap((rows) =>
    Object.values(rows).flatMap((seats) => seats.map((entry) => entry.slice(1, 4))));
  const report = await page.evaluate(async (positions) => {
    const { pipe } = window.__stage.debug;
    const venue = window.__stage.debug.venue;
    window.__stage.debug.setPaused(true);
    const rootObj = venue.root;
    rootObj.updateWorldMatrix(true, true);
    window.__stage.debug.drawFrame(0.016);
    pipe.scene.updateMatrixWorld(true);
    const seatPosition = (x, y, z) => [x, y, z].map((v) => Math.round(v * 1e3)).join(',');
    const stands = new Set(positions.map((position) => seatPosition(...position)));
    const lightsByRole = [];
    const screenMeshes = [];
    const seatMeshes = [];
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

    const floatGeometry = (object) => {
      const geometry = object.geometry.clone();
      for (const name of ['position', 'normal', 'tangent']) {
        const attribute = geometry.getAttribute(name);
        if (!attribute || attribute.array instanceof Float32Array) continue;
        // GLTF-loaded quantized attributes can overflow when the world transform is applied in place.
        const values = new Float32Array(attribute.count * attribute.itemSize);
        for (let i = 0; i < attribute.count; i++) {
          for (let j = 0; j < attribute.itemSize; j++) values[i * attribute.itemSize + j] = attribute.getComponent(i, j);
        }
        geometry.setAttribute(name, new window.S2CFloat32Attribute(values, attribute.itemSize));
      }
      return geometry;
    };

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
        if (o.geometry.attributes.iLook && (o.geometry.attributes.iPos || o.geometry.attributes.iHair)) {
          uname('S', label(o)); // reserve the name from the GENERAL traversal
          return;
        }
        const where = label(o);
        if (where === 'Equipment contact shadows') return; // replaced by UE shadows
        const material = Array.isArray(o.material) ? o.material.map((m) => exportMaterial(m, where)) : exportMaterial(o.material, where);
        const info = { label: where, role: 'building', materials: [].concat(o.material).map(facts), attributes: Object.keys(o.geometry.attributes) };
        if (o.isInstancedMesh) {
          // A quantized prototype can use 0..65535 coordinates and a compensating tiny instance scale.
          // Scale both together before import so the prototype and the instance stay in useful ranges.
          let geometry = o.geometry;
          let scaleFactor = 1;
          if (!(geometry.getAttribute('position').array instanceof Float32Array)) {
            geometry = floatGeometry(o);
            geometry.computeBoundingBox();
            const { min, max } = geometry.boundingBox;
            scaleFactor = Math.max(1, ...min.toArray().map(Math.abs), ...max.toArray().map(Math.abs));
            const inv = 1 / scaleFactor;
            geometry.scale(inv, inv, inv);
          }
          const m = new MeshC(geometry, material);
          m.name = uname('I', where);
          proto.add(m);
          const mw = new M4(), p = new V(), q = new Q(), s = new V(), list = [];
          for (let i = 0; i < o.count; i++) {
            o.getMatrixAt(i, mw);
            mw.premultiply(o.matrixWorld).decompose(p, q, s);
            list.push([r(p.x), r(p.y), r(p.z), r(q.x, 1e6), r(q.y, 1e6), r(q.z, 1e6), r(q.w, 1e6), s.x * scaleFactor, s.y * scaleFactor, s.z * scaleFactor]);
          }
          const colors = o.instanceColor ? Array.from(o.instanceColor.array.slice(0, o.count * 3), (v) => r(v)) : null;
          if (info.role === 'building' && list.length && list.filter((t) => stands.has(seatPosition(...t.slice(0, 3)))).length > list.length / 2) {
            info.role = 'seats';
            seatMeshes.push(m.name);
          }
          instances.push({ name: m.name, count: o.count, transforms: list, instanceColors: colors });
          meshes[m.name] = info;
        } else {
          const g = floatGeometry(o).applyMatrix4(o.matrixWorld);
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
          structure.add(m);
          meshes[m.name] = info;
        }
      }
      for (const c of o.children) visit(c);
    };
    visit(rootObj);

    const standParts = Object.fromEntries(instances.filter((i) => seatMeshes.includes(i.name)).map((item) => [item.name, item.count]));
    if (!seatMeshes.length) throw new Error('No seat mesh positions matched the theater catalog');
    const exporter = new window.S2CGLTFExporter();
    const save = async (name, obj) => {
      const buf = await exporter.parseAsync(obj, { binary: true, onlyVisible: false, maxTextureSize: 2048 });
      const res = await fetch(`/__s2c_save/${name}`, { method: 'POST', body: buf });
      if (!res.ok) throw new Error(`save ${name} failed`);
      return buf.byteLength;
    };
    const sizes = { 'structure.glb': await save('structure.glb', structure), 'instanced.glb': await save('instanced.glb', proto) };
    const venueJson = { meshes, instances, lights, standParts, seatMeshes: [...new Set(seatMeshes)], screenMeshes, skipped, sizes };
    const res = await fetch('/__s2c_save/venue.json', { method: 'POST', body: JSON.stringify(venueJson) });
    if (!res.ok) throw new Error('save venue.json failed');
    const tri = (g) => (g.index ? g.index.count : g.attributes.position.count) / 3;
    return {
      structureMeshes: structure.children.length, structureTris: structure.children.reduce((a, m) => a + tri(m.geometry), 0),
      prototypes: proto.children.length, instances: instances.reduce((a, i) => a + i.count, 0),
      standParts,
      lights: lights.length, lightsByRole, seatMeshes: new Set(seatMeshes).size, screenMeshes, sizes,
      skipped: { ...skipped, shaderMaterials: skipped.shaderMaterials.length, strippedMaps: skipped.strippedMaps },
    };
  }, positions);
  console.log(JSON.stringify({ report, saved, errors: errors.slice(0, 20), errorCount: errors.length }, null, 2));
} finally {
  await close();
}
