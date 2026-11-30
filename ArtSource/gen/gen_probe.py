"""Axis + pipeline probe: one deliberately asymmetric mesh and one texture.

Purpose is not art. It exists to answer three questions with hardware evidence
before any real asset work is done:

  1. Does an OBJ file import through ``uw.agent.asset-import-ops`` at all?
  2. Which axis becomes "up" in Unreal, and does the mesh get scaled?
  3. Does a hand-written PNG land in a usable texture asset?

The mesh extents are X=120, Y=60, Z=200. If the imported bounding box reports
Z as the largest axis, OBJ Z maps to Unreal Z and authoring can stay Z-up.
If X or Y reports 200 instead, the importer rotated the mesh and every
generator needs a compensating transform.

Run:
    python ArtSource/gen/gen_probe.py
"""

from __future__ import annotations

import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import objkit

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Probes")


def make_texture(path: str, size: int = 256) -> None:
    """Slightly mottled grey stone so UV stretching is visible."""
    rng = np.random.default_rng(7)
    base = np.full((size, size, 3), 150.0, dtype=np.float64)
    # Layered value noise.
    for scale, amp in ((4, 26.0), (8, 16.0), (16, 10.0), (32, 6.0)):
        grid = rng.normal(size=(scale + 1, scale + 1))
        ys = np.linspace(0, scale, size, endpoint=False)
        xs = np.linspace(0, scale, size, endpoint=False)
        y0 = ys.astype(int)
        x0 = xs.astype(int)
        fy = (ys - y0)[:, None]
        fx = (xs - x0)[None, :]
        fy = fy * fy * (3 - 2 * fy)
        fx = fx * fx * (3 - 2 * fx)
        g00 = grid[np.ix_(y0, x0)]
        g10 = grid[np.ix_(y0, x0 + 1)]
        g01 = grid[np.ix_(y0 + 1, x0)]
        g11 = grid[np.ix_(y0 + 1, x0 + 1)]
        base += amp * (g00 * (1 - fx) * (1 - fy) + g10 * fx * (1 - fy)
                       + g01 * (1 - fx) * fy + g11 * fx * fy)[..., None]
    img = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8))
    # A bright arrow head pointing right: makes U direction readable in-editor.
    draw = ImageDraw.Draw(img)
    draw.polygon([(size * 0.70, size * 0.30), (size * 0.90, size * 0.50),
                  (size * 0.70, size * 0.70)], fill=(255, 214, 92))
    draw.rectangle([0, 0, size - 1, size - 1], outline=(20, 20, 20))
    img = img.filter(ImageFilter.SMOOTH)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    img.save(path)
    print(f"wrote {path}")


def make_pillar() -> str:
    verts, faces, uvs = objkit.blobby_capsule(
        half_height=100.0,
        radius_xy=(60.0, 30.0),
        segments=20,
        rings=12,
        seed=11,
        noise=0.14,
        noise_freq=2,
        taper_top=0.55,
        taper_bottom=1.0,
    )
    verts = objkit.seat_on_ground(verts)
    normals = objkit.smooth_normals(verts, faces)
    face_normals = [list(f) for f in faces]

    obj_path = os.path.join(OUT, "Probe_Pillar.obj")
    mtl_path = os.path.join(OUT, "Probe_Pillar.mtl")
    tex_path = os.path.join(OUT, "T_ProbeStone.png")
    make_texture(tex_path)
    objkit.write_mtl(mtl_path, "probe_stone", "T_ProbeStone.png")
    objkit.write_obj(
        obj_path,
        verts,
        faces,
        uvs=uvs,
        face_uvs=[list(f) for f in faces],
        normals=normals,
        face_normals=face_normals,
        name="Probe_Pillar",
        mtl="Probe_Pillar.mtl",
        mtl_name="probe_stone",
    )
    print(objkit.report(obj_path, verts, faces))
    print(f"wrote {obj_path}")
    return obj_path


if __name__ == "__main__":
    make_pillar()
