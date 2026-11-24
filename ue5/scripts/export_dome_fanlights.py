"""Export the original Tokyo Dome crowd-light attributes without editing the web app."""
import subprocess
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
EXPORT = r"""
import { mkdir, writeFile } from 'node:fs/promises';
import { openDome } from './docs/ue5/web-dome-session.mjs';
const { page, close } = await openDome({ port: 5191 });
try {
    const arrays = await page.evaluate(() => {
        const result = [];
        const venue = window.__stage.debug.venue;
        venue.root.traverse((points) => {
            if (!points.userData.crowdLights) return;
            const { position, aLook, aZone, aPlace } = points.geometry.attributes;
            const world = points.position.clone();
            points.updateWorldMatrix(true, false);
            for (let i = 0; i < position.count; ++i) {
                world.fromBufferAttribute(position, i).applyMatrix4(points.matrixWorld);
                result.push([world.x, world.y, world.z, aLook.getX(i), aLook.getZ(i), aLook.getW(i),
                    aZone.getX(i), aZone.getY(i), aZone.getZ(i), aZone.getW(i), aPlace.getX(i), aPlace.getY(i)]);
            }
        });
        return { points: result, round: Number(!!venue.round), turn: venue.splitTurn ?? 0 };
    });
    if (!arrays.points.length) throw new Error('The web build has no crowdLight attributes');
    await mkdir('.ue5-local/export/crowd', { recursive: true });
    await writeFile('.ue5-local/export/crowd/fanlights.json', JSON.stringify(arrays));
    console.log('Tokyo Dome fan lights: ' + arrays.points.length);
} finally {
    await close();
}
"""


if __name__ == "__main__":
    subprocess.run(["node", "--input-type=module", "-"], input=EXPORT, text=True, cwd=REPO, check=True)
