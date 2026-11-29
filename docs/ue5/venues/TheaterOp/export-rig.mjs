// Record the OP SEATING program from the web stage's actual light and beam objects.
import { mkdir, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { openTheater, root } from './web-theater-session.mjs';

const { page, close } = await openTheater({ port: 5258, pauseAfterLoad: true, viewport: { width: 640, height: 360 } });
try {
  const rig = await page.evaluate(() => {
    const stage = window.__stage;
    const { venue, pipe } = stage.debug;
    const snapshot = () => {
      venue.root.updateWorldMatrix(true, true);
      const lights = new Map();
      venue.root.traverse((light) => {
        if (!light.isLight) return;
        const point = light.position.clone();
        lights.set(light.uuid, {
          type: light.type, name: light.name, role: light.userData.offWhenDark,
          position: light.getWorldPosition(point).toArray(), target: light.target?.getWorldPosition(point).toArray(),
          normal: light.isRectAreaLight ? point.set(0, 0, -1).transformDirection(light.matrixWorld).toArray() : undefined,
          distance: light.distance, angle: light.angle, penumbra: light.penumbra, color: light.color.toArray(),
          width: light.width, height: light.height, intensity: light.intensity, visible: light.visible, shadow: light.castShadow,
        });
      });
      return lights;
    };
    const idle = snapshot();
    stage.setPlaying(true);
    stage.setHouseLights(0, true);
    stage.debug.drawFrame(0.1);
    const playing = snapshot();
    const lights = [...idle].map(([id, light]) => ({ ...light, playback: playing.get(id) }));
    const beams = pipe.beams.items.map((beam) => ({
      position: beam.pos.toArray(), direction: beam.dir.toArray(), angle: beam.angle, length: beam.length,
      intensity: beam.intensity, color: beam.color.toArray(), softness: beam.soft, aperture: beam.lens,
    }));
    return { lights, beams, stageTarget: venue.stageTarget.toArray() };
  });
  if (!rig.beams.length) throw new Error('No theater beams');
  const dir = path.join(root, '.ue5-local', 'export', 'theater-op');
  await mkdir(dir, { recursive: true });
  await writeFile(path.join(dir, 'rig.json'), JSON.stringify(rig) + '\n');
  console.log(JSON.stringify({ lights: rig.lights.length, beams: rig.beams.length }));
} finally {
  await close();
}
