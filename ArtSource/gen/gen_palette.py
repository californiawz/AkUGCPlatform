"""Generate the shared painted-texture palette for the art kit.

Writes ArtSource/Kit/T_<material>.png for every entry in kitlib.PALETTE.
These files are referenced by the generated .mtl files (map_Kd), so they must
sit in the same folder as the .obj files.
"""

from __future__ import annotations

import os
import sys

import kitlib

OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Kit")


def main() -> int:
    out_dir = os.path.abspath(OUT_DIR)
    os.makedirs(out_dir, exist_ok=True)
    for name in sorted(kitlib.PALETTE):
        path = os.path.join(out_dir, f"T_{name}.png")
        kitlib.paint_texture(path, name)
        size = os.path.getsize(path)
        print(f"T_{name}.png {size} bytes")
    print(f"palette written: {len(kitlib.PALETTE)} textures -> {out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
