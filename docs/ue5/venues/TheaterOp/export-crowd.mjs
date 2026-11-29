// Export theater audience transforms and colors for the four seated Tokyo Dome meshes.
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { openTheater, root } from './web-theater-session.mjs';

const outDir = path.join(root, '.ue5-local', 'export', 'theater-op', 'crowd');
await mkdir(outDir, { recursive: true });
const { page, close } = await openTheater({ port: 5269, pauseAfterLoad: true });
try {
  const crowd = await page.evaluate(() => {
    const { venue } = window.__stage.debug;
    window.__stage.debug.setPaused(true);
    venue.root.updateWorldMatrix(true, true);
    const banks = {};
    const p = venue.root.position.clone(), q = venue.root.quaternion.clone();
    const m = venue.root.matrixWorld.clone(), s = venue.root.scale.clone();
    const dots = [];
    venue.root.traverse((object) => {
      const attrs = object.geometry?.attributes;
      if (object.isPoints && attrs?.aLook) {
        for (let i = 0; i < attrs.position.count; i++) {
          p.fromBufferAttribute(attrs.position, i).applyMatrix4(object.matrixWorld);
          dots.push([...p.toArray(), attrs.aLook.getX(i), attrs.aLook.getZ(i), attrs.aLook.getW(i)]);
        }
      }
      if (!object.isInstancedMesh || !attrs?.iLook || !attrs.iHair || !attrs.aPart) return;
      const name = 'P_h' + Object.keys(banks).length + '_seated';
      banks[name] = [];
      for (let i = 0; i < object.count; i++) {
        object.getMatrixAt(i, m);
        m.premultiply(object.matrixWorld).decompose(p, q, s);
        const color = object.instanceColor;
        const hair = attrs.iHair;
        banks[name].push({
          transform: [...p.toArray(), ...q.toArray(), ...s.toArray()],
          color: [color.getX(i), color.getY(i), color.getZ(i), attrs.iLook.getW(i), hair.getX(i), hair.getY(i), hair.getZ(i)],
        });
      }
    });
    if (Object.keys(banks).length !== 4) throw new Error('Expected four theater hair variants');
    return { banks, dots };
  });
  await writeFile(path.join(outDir, 'crowd.json'), JSON.stringify(crowd) + '\n');
  const banks = Object.values(crowd.banks);
  console.log(JSON.stringify({ people: banks.reduce((total, bank) => total + bank.length, 0), banks: banks.length, dots: crowd.dots.length }));
} finally {
  await close();
}
