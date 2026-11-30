"""Pack the sizes make_app_icon.mjs rendered into ue5/Build/Windows/Application.ico (the packaged exe's icon)."""
import os

from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, ".ue5-local", "icon")
DEST = os.path.join(ROOT, "ue5", "Build", "Windows", "Application.ico")
SIZES = [256, 128, 64, 48, 40, 32, 24, 20, 16]

images = [Image.open(os.path.join(SRC, "icon-%d.png" % s)).convert("RGBA") for s in SIZES]
os.makedirs(os.path.dirname(DEST), exist_ok=True)
# each size as rendered (not resampled from the largest): Pillow takes append_images whose sizes match
images[0].save(DEST, format="ICO", sizes=[(s, s) for s in SIZES], append_images=images[1:])
check = Image.open(DEST)
print(DEST, sorted(check.info.get("sizes", [])))
