"""Large renders of the Hyperbelts and Hyperlifts for the banner and logo (docs/media), reusing scripts/make-icons.py's
renderer, models and cameras. Run: uv run --with numpy --with pillow python scripts/make-media.py"""
from pathlib import Path

import numpy as np
from PIL import Image

root = Path(__file__).resolve().parent.parent
g = {"__file__": str(root / "scripts/make-icons.py")}
exec((root / "scripts/make-icons.py").read_text().split("\nicons = assets")[0], g)
media = root / "docs/media"


def save(name, image):
    im = Image.fromarray((np.clip(image, 0, 1) * 255).astype(np.uint8), "RGBA")
    im.crop(im.getbbox()).save(media / name)


LIFT = ((1931.1, -1714.3, 1910.1), (-10.8, -23.7, 429.0), 19.43)  # make-icons.py's lift camera
for tier in (1, 2, 3):
    save("render-hyperlift-mk%d.png" % tier, g["render"]([(("lift", tier), g["FLAT"], (0, 0, 0), 1)], *LIFT, 1024, 1024, ss=2))
three = [(tier, g["FLAT"], (0, (2 - tier) * 215, 0), 1) for tier in (1, 2, 3)]
save("render-hyperbelts.png", g["render"](three, (100 - 700, -700, 560), (100, 0, -5), 33, 1024, 1024, paint=(0.5, 0.27, 0.13), ss=2))
print("renders written to", media)
