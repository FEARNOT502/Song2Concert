// Export everything the web app draws for Club at the FOH standing position.
//
//   npm.cmd run build
//   node docs/ue5/venues/club/export-club-venue.mjs [--headed]
//
// Writes to .ue5-local/export/club/:
//   structure.glb   non-instanced meshes baked to world space (web metres, +Y up)
//   instanced.glb   one prototype mesh per InstancedMesh in local space
//   venue.json      transforms, materials, lights, camera, skipped objects
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { build } from 'esbuild';
import { openVenue, root } from '../web-venue-session.mjs';

const outDir = path.join(root, '.ue5-local', 'export', 'club');
await mkdir(outDir, { recursive: true });

const bundle = await build({
  stdin: {
    contents: "import { Float32BufferAttribute } from 'three'; import { GLTFExporter } from 'three/examples/jsm/exporters/GLTFExporter.js'; window.S2CFloat32BufferAttribute = Float32BufferAttribute; window.S2CGLTFExporter = GLTFExporter;",
    resolveDir: root,
    loader: 'js',
  },
  bundle: true,
  format: 'iife',
  write: false,
  logLevel: 'error',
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
  page.on('console', (m) => {
    if (m.type() === 'warning' || m.type() === 'error') errors.push(`${m.type()}: ${m.text()}`.slice(0, 300));
  });
  await page.addScriptTag({ content: bundle.outputFiles[0].text });

  const report = await page.evaluate(async () => {
    const { pipe, walker } = window.__stage.debug;
    const venue = window.__stage.debug.venue;
    window.__stage.debug.setPaused(true);
    const rootObj = venue.root;
    rootObj.updateWorldMatrix(true, true);

    let MeshC, StdMat;
    rootObj.traverse((o) => {
      if (o.isMesh && !o.isInstancedMesh && !MeshC) MeshC = o.constructor;
      if (o.material?.type === 'MeshStandardMaterial' && !StdMat) StdMat = o.material.constructor;
    });
    const Group = rootObj.constructor;
    const V = rootObj.position.constructor;
    const Q = rootObj.quaternion.constructor;
    const M4 = rootObj.matrixWorld.constructor;
    const structure = new Group();
    const proto = new Group();
    const meshes = {};
    const instances = [];
    const lights = [];
    const skipped = { hidden: 0, points: [], lines: 0, crowd: 0, shaderMaterials: [], strippedMaps: [] };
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
    const isDrawable = (img) => img instanceof HTMLImageElement || img instanceof HTMLCanvasElement || img instanceof ImageBitmap
      || (typeof OffscreenCanvas !== 'undefined' && img instanceof OffscreenCanvas);
    const texCache = new Map();
    const drawable = (t) => {
      if (isDrawable(t.image)) return t;
      if (texCache.has(t)) return texCache.get(t);
      const { data, width, height } = t.image;
      const canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      const px = new Uint8ClampedArray(width * height * 4);
      const ch = data.length / (width * height);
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
    const shaderKind = (o, m) => {
      if (m?.uniforms?.tArt) return 'ledScreen';
      return null;
    };
    const facts = (o, m) => ({
      type: m.type,
      shaderKind: shaderKind(o, m),
      vertexColors: !!m.vertexColors,
      color: m.color?.toArray().map((v) => r(v)),
      roughness: m.roughness,
      metalness: m.metalness,
      transparent: !!m.transparent,
      opacity: m.opacity,
      side: m.side,
      emissive: m.emissive?.toArray().map((v) => r(v)),
      emissiveIntensity: m.emissiveIntensity,
      hasMap: !!m.map,
      transmission: m.transmission,
      name: m.name,
    });
    const tri = (g) => (g.index ? g.index.count : g.attributes.position.count) / 3;
    const geomSize = (g) => {
      g.computeBoundingBox();
      const b = g.boundingBox;
      return b ? [r(b.min.x), r(b.min.y), r(b.min.z), r(b.max.x), r(b.max.y), r(b.max.z)] : null;
    };

    const visit = (o, force = false) => {
      if (!force && !o.visible) { skipped.hidden++; return; }
      if (o.isLOD) { visit(o.levels[0].object, true); return; }
      if (o.isLight) {
        o.updateWorldMatrix(true, false);
        const p = new V().setFromMatrixPosition(o.matrixWorld);
        const t = o.target ? new V().setFromMatrixPosition(o.target.matrixWorld) : null;
        lights.push({
          type: o.type,
          name: o.name,
          position: p.toArray().map((v) => r(v)),
          target: t?.toArray().map((v) => r(v)),
          color: o.color.toArray(),
          groundColor: o.groundColor ? o.groundColor.toArray() : null,
          intensity: o.intensity,
          distance: o.distance,
          angle: o.angle,
          penumbra: o.penumbra,
          decay: o.decay,
          castShadow: o.castShadow,
        });
      } else if (o.isPoints) {
        skipped.points.push({ name: label(o), count: o.geometry.attributes.position?.count ?? 0, attributes: Object.keys(o.geometry.attributes) });
      } else if (o.isLine) {
        skipped.lines++;
      } else if (o.isMesh) {
        if (o.geometry.attributes.iLook && (o.geometry.attributes.iPos || o.geometry.attributes.aPart)) {
          skipped.crowd += o.geometry.instanceCount ?? o.count ?? 0;
          return;
        }
        const where = label(o);
        const material = Array.isArray(o.material)
          ? o.material.map((m) => exportMaterial(m, where))
          : exportMaterial(o.material, where);
        const info = {
          label: where,
          objName: o.name || null,
          parentName: o.parent?.name || null,
          geoType: o.geometry?.type || null,
          tris: tri(o.geometry),
          materials: [].concat(o.material).map((m) => facts(o, m)),
          attributes: Object.keys(o.geometry.attributes),
        };
        if (o.isInstancedMesh) {
          let geo = o.geometry;
          let invNorm = null;
          geo.computeBoundingBox();
          if (geo.boundingBox) {
            const b = geo.boundingBox;
            const sz = b.getSize(new V());
            const maxDim = Math.max(sz.x, sz.y, sz.z);
            if (maxDim > 100) {
              const c = b.getCenter(new V());
              const k = 1 / maxDim;
              const g = geo.clone();
              const srcPos = g.attributes.position;
              if (srcPos && !(srcPos.array instanceof Float32Array)) {
                const fa = new Float32Array(srcPos.count * 3);
                for (let vi = 0; vi < srcPos.count; vi++) {
                  fa[vi * 3] = srcPos.getX(vi);
                  fa[vi * 3 + 1] = srcPos.getY(vi);
                  fa[vi * 3 + 2] = srcPos.getZ(vi);
                }
                g.setAttribute('position', new window.S2CFloat32BufferAttribute(fa, 3));
              }
              g.translate(-c.x, -c.y, -c.z);
              g.scale(k, k, k);
              geo = g;
              invNorm = new M4().makeTranslation(c.x, c.y, c.z).multiply(new M4().makeScale(maxDim, maxDim, maxDim));
            }
          }
          const m = new MeshC(geo, material);
          m.name = uname('I', where);
          proto.add(m);
          const mw = new M4(), p = new V(), q = new Q(), s = new V(), list = [];
          for (let i = 0; i < o.count; i++) {
            o.getMatrixAt(i, mw);
            mw.premultiply(o.matrixWorld);
            if (invNorm) mw.multiply(invNorm);
            mw.decompose(p, q, s);
            list.push([r(p.x, 1e5), r(p.y, 1e5), r(p.z, 1e5), r(q.x, 1e6), r(q.y, 1e6), r(q.z, 1e6), r(q.w, 1e6), r(s.x, 1e6), r(s.y, 1e6), r(s.z, 1e6)]);
          }
          const colors = o.instanceColor ? Array.from(o.instanceColor.array.slice(0, o.count * 3), (v) => r(v)) : null;
          info.bbox = geomSize(geo);
          info.count = o.count;
          instances.push({ name: m.name, count: o.count, transforms: list, instanceColors: colors });
          meshes[m.name] = info;
        } else {
          const g = o.geometry.clone();
          g.applyMatrix4(o.matrixWorld);
          if (o.matrixWorld.determinant() < 0) {
            if (!g.index) g.setIndex([...Array(g.attributes.position.count).keys()]);
            const idx = g.index.array;
            for (let i = 0; i + 2 < idx.length; i += 3) { const t = idx[i + 1]; idx[i + 1] = idx[i + 2]; idx[i + 2] = t; }
            g.index.needsUpdate = true;
            info.mirrored = true;
          }
          info.bbox = geomSize(g);
          const m = new MeshC(g, material);
          m.name = uname('S', where);
          structure.add(m);
          meshes[m.name] = info;
        }
      }
      for (const c of o.children) visit(c);
    };
    visit(rootObj);

    const cam = pipe.camera;
    const dir = cam.getWorldDirection(cam.position.clone());
    const camera = {
      eye: cam.position.toArray(),
      quaternion: cam.quaternion.toArray(),
      direction: dir.toArray(),
      up: cam.up.toArray(),
      fov: cam.fov,
      aspect: cam.aspect,
      near: cam.near,
      far: cam.far,
      target: walker.home.target.toArray(),
      canvas: [pipe.renderer.domElement.width, pipe.renderer.domElement.height],
    };

    const exporter = new window.S2CGLTFExporter();
    const save = async (name, obj) => {
      const buf = await exporter.parseAsync(obj, { binary: true, onlyVisible: false, maxTextureSize: 2048 });
      const res = await fetch(`/__s2c_save/${name}`, { method: 'POST', body: buf });
      if (!res.ok) throw new Error(`save ${name} failed`);
      return buf.byteLength;
    };
    const sizes = {
      'structure.glb': await save('structure.glb', structure),
      'instanced.glb': await save('instanced.glb', proto),
    };
    const stageTarget = (venue.stageTarget || walker.home.target).toArray().map((v) => r(v));
    const venueJson = {
      meshes,
      instances,
      lights,
      camera,
      seatCount: 0,
      stageTarget,
      skipped,
      sizes,
    };
    const res = await fetch('/__s2c_save/venue.json', { method: 'POST', body: JSON.stringify(venueJson) });
    if (!res.ok) throw new Error('save venue.json failed');

    return {
      structureMeshes: structure.children.length,
      structureTris: structure.children.reduce((a, m) => a + tri(m.geometry), 0),
      prototypes: proto.children.length,
      instances: instances.reduce((a, i) => a + i.count, 0),
      instancedTris: instances.reduce((a, i, k) => a + i.count * tri(proto.children[k].geometry), 0),
      lights: lights.length,
      seatCount: venueJson.seatCount,
      camera,
      sizes,
      skipped: { ...skipped, shaderMaterials: skipped.shaderMaterials.length, strippedMaps: skipped.strippedMaps },
    };
  });
  console.log(JSON.stringify({ report, saved, errors: errors.slice(0, 20), errorCount: errors.length }, null, 2));
} finally {
  await close();
}
