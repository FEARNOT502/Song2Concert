// Render the Tokyo Dome general seat the way the web app does (three.js GLTFLoader material,
// seat yaw about +Y) from the same camera as ue5/scripts/create_seat_test_map.py.
//
//   node docs/ue5/render-seat-reference.mjs [--headed]
//
// Writes .ue5-local/captures/seat-compare/web-lit.png and web-basecolor.png (1280x720).
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { chromium } from 'playwright';

const root = fileURLToPath(new URL('../../', import.meta.url));
const outDir = path.join(root, '.ue5-local', 'captures', 'seat-compare');
const origin = 'http://seat-reference.local';
// Served paths -> repo paths (prefix match), so loader-relative imports resolve.
const mounts = [
  ['/build/', 'node_modules/three/build/'],
  ['/addons/', 'node_modules/three/examples/jsm/'],
  ['/seat.glb', 'public/assets/tokyo-dome-general-seat.glb'],
];

// Keep in sync with ue5/scripts/create_seat_test_map.py.
const scene = {
  seats: [[-0.7, 0, 0, 0], [0, 0, 0, Math.PI / 2], [0.7, 0, 0, Math.PI]],
  camera: [1.2, 1.4, 2.6], target: [0, 0.4, 0], vfov: 59,
  markers: [[[1, 0.05, 0], 0xff0000], [[0, 0.05, 1], 0x0000ff]],
};

const page = `<!doctype html><html><body style="margin:0;background:#000">
<script type="importmap">{"imports":{"three":"/build/three.module.js","three/addons/":"/addons/"}}</script>
<script type="module">
import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
const S = ${JSON.stringify(scene)};
const gltf = await new GLTFLoader().loadAsync('/seat.glb');
const seat = gltf.scene.getObjectByName('stand-seat');
seat.updateMatrixWorld(true);
const geometry = seat.geometry.clone().applyMatrix4(seat.matrixWorld);  // as concert-models.js
const renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(1);
renderer.setSize(1280, 720);
renderer.outputColorSpace = THREE.SRGBColorSpace;
document.body.appendChild(renderer.domElement);
const camera = new THREE.PerspectiveCamera(S.vfov, 1280 / 720, 0.05, 200);
camera.position.set(...S.camera);
camera.lookAt(new THREE.Vector3(...S.target));

function build(lit) {
  const root = new THREE.Scene();
  root.background = new THREE.Color(lit ? 0x9fc4e0 : 0x000000);
  const seatMat = lit ? seat.material : new THREE.MeshBasicMaterial({ vertexColors: true, side: THREE.DoubleSide });
  for (const [x, y, z, yaw] of S.seats) {
    const m = new THREE.Mesh(geometry, seatMat);
    m.position.set(x, y, z);
    m.quaternion.setFromAxisAngle(new THREE.Vector3(0, 1, 0), yaw);  // as dome-seats.js batch()
    root.add(m);
  }
  const floor = new THREE.Mesh(new THREE.PlaneGeometry(20, 20).rotateX(-Math.PI / 2),
    lit ? new THREE.MeshStandardMaterial({ color: 0x808080, roughness: 0.9 }) : new THREE.MeshBasicMaterial({ color: 0x5a5a5a }));
  root.add(floor);
  for (const [p, c] of S.markers) {
    const cube = new THREE.Mesh(new THREE.BoxGeometry(0.1, 0.1, 0.1),
      lit ? new THREE.MeshStandardMaterial({ color: c }) : new THREE.MeshBasicMaterial({ color: c }));
    cube.position.set(...p);
    root.add(cube);
  }
  if (lit) {
    root.add(new THREE.HemisphereLight(0xcfe3ff, 0x6b6b6b, 1.2));
    const sun = new THREE.DirectionalLight(0xffffff, 2.5);
    sun.position.set(-1.6, 3.0, -2.8);  // roughly the UE test-map sun (pitch -50, yaw -120)
    root.add(sun);
    renderer.toneMapping = THREE.ACESFilmicToneMapping;
  } else {
    renderer.toneMapping = THREE.NoToneMapping;
  }
  return root;
}
window.renderShot = (lit) => { renderer.render(build(lit), camera); return renderer.domElement.toDataURL('image/png'); };
window.seatMaterial = { type: seat.material.type, vertexColors: seat.material.vertexColors,
  roughness: seat.material.roughness, metalness: seat.material.metalness, side: seat.material.side,
  color: seat.material.color.toArray() };
window.ready = true;
</script></body></html>`;

await mkdir(outDir, { recursive: true });
const browser = await chromium.launch({ channel: 'chrome', headless: !process.argv.includes('--headed'), args: ['--enable-gpu'] });
try {
  const tab = await browser.newPage({ viewport: { width: 1280, height: 720 }, deviceScaleFactor: 1 });
  const errors = [];
  tab.on('pageerror', (e) => errors.push(String(e)));
  await tab.route(`${origin}/**`, async (route) => {
    const p = new URL(route.request().url()).pathname;
    if (p === '/') return route.fulfill({ contentType: 'text/html', body: page });
    const mount = mounts.find(([from]) => p.startsWith(from) && !p.includes('..'));
    if (!mount) { errors.push(`404 ${p}`); return route.fulfill({ status: 404, body: p }); }
    const file = mount[1] + p.slice(mount[0].length);
    const type = p.endsWith('.js') ? 'text/javascript' : 'model/gltf-binary';
    return route.fulfill({ contentType: type, body: await readFile(path.join(root, file)) });
  });
  await tab.goto(`${origin}/`);
  await tab.waitForFunction(() => window.ready === true, null, { timeout: 30_000 })
    .catch((e) => { throw new Error(`\n${errors.join('\n')}`); });
  for (const [name, lit] of [['web-lit', true], ['web-basecolor', false]]) {
    const url = await tab.evaluate((l) => window.renderShot(l), lit);
    await writeFile(path.join(outDir, `${name}.png`), Buffer.from(url.split(',')[1], 'base64'));
  }
  console.log(JSON.stringify({ material: await tab.evaluate(() => window.seatMaterial), errors, outDir }, null, 2));
  if (errors.length) process.exitCode = 1;
} finally {
  await browser.close();
}
