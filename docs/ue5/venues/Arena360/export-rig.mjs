// Off-at-idle key and mover lights are also needed by the UE show director.
import { writeFile } from 'node:fs/promises';
import path from 'node:path';
import { openArena360, root } from './web-arena-360-session.mjs';

const { page, close } = await openArena360({ port: 5208, viewport: { width: 640, height: 360 } });
try {
  const lights = await page.evaluate(() => {
    const { venue } = window.__stage.debug;
    const lights = [];
    venue.root.updateWorldMatrix(true, true);
    venue.root.traverse((light) => {
      if (!light.isSpotLight) return;
      const role = light.userData.offWhenDark === 'show' ? 'show' : light.userData.fx ? 'mover' : null;
      if (!role) return;
      const point = light.position.clone();
      lights.push({
        role, fixture: light.userData.fx?.kind,
        position: light.getWorldPosition(point).toArray(),
        target: light.target.getWorldPosition(point).toArray(),
        distance: light.distance, angle: light.angle, penumbra: light.penumbra, color: light.color.toArray(),
      });
    });
    return lights;
  });
  if (!lights.some((light) => light.role === 'show')) throw new Error('No show key lights in web scene');
  await writeFile(path.join(root, '.ue5-local', 'export', 'arena-360', 'rig-lights.json'), JSON.stringify(lights) + '\n');
  console.log(JSON.stringify(lights));
} finally {
  await close();
}
