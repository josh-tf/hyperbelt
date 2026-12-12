"""Large renders of the Hyperbelts and Hyperlifts for the banner, logo and lineups (docs/media), cropped to their edges;
scripts/make-banner.mjs composes them. Run: uv run --with pillow python scripts/make-media.py"""
import subprocess
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parent.parent
media = root / "docs/media"
subprocess.run(["blender", "-b", "--factory-startup", "--python", str(root / "scripts/render-icons-blender.py"), "--", str(media), "--media",
                "--samples=384"], check=True, stdout=subprocess.DEVNULL)
for png in media.glob("render-*.png"):
    im = Image.open(png)
    im.crop(im.getbbox()).save(png)
print("renders written to", media)
