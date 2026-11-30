"""Tiny numpy z-buffer previewer for the generated OBJ kit.

No 3D library is available in this environment, so this rasterises the kit
meshes orthographically with flat shading + per-material base colour and writes
a contact sheet PNG.  It exists purely so the art can be eyeballed before the
much slower Unreal import/screenshot loop.

Run:  python ArtSource/gen/preview.py [name ...]
Out:  ArtSource/Kit/_preview_<name>.png  and  _preview_sheet.png
"""

from __future__ import annotations

import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

import kitlib

OUT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Kit"))
TILE = 300
YAW = math.radians(float(os.environ.get("PREVIEW_YAW", "-38")))
PITCH = math.radians(float(os.environ.get("PREVIEW_PITCH", "26")))
LIGHT = np.asarray([-0.42, -0.66, 0.62])
LIGHT = LIGHT / np.linalg.norm(LIGHT)


def load_obj(path: str):
    verts: list[tuple[float, float, float]] = []
    vnorm: list[tuple[float, float, float]] = []
    faces: list[list[tuple[int, int, int]]] = []
    face_mat: list[str] = []
    current = "default"
    with open(path, "r", encoding="utf-8") as handle:
        for line in handle:
            parts = line.split()
            if not parts:
                continue
            tag = parts[0]
            if tag == "v":
                verts.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif tag == "vn":
                vnorm.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif tag == "usemtl":
                current = parts[1]
            elif tag == "f":
                corners = []
                for token in parts[1:]:
                    fields = token.split("/")
                    vi = int(fields[0]) - 1
                    ni = int(fields[2]) - 1 if len(fields) > 2 and fields[2] else -1
                    corners.append((vi, ni))
                faces.append(corners)
                face_mat.append(current)
    return (np.asarray(verts, dtype=np.float64),
            np.asarray(vnorm, dtype=np.float64) if vnorm else None,
            faces, face_mat)


def camera(verts: np.ndarray):
    centre = (verts.min(axis=0) + verts.max(axis=0)) * 0.5
    span = float((verts.max(axis=0) - verts.min(axis=0)).max()) or 1.0
    cy, sy = math.cos(YAW), math.sin(YAW)
    cp, sp = math.cos(PITCH), math.sin(PITCH)
    # world -> view (yaw about Z then pitch about X)
    rz = np.asarray([[cy, -sy, 0.0], [sy, cy, 0.0], [0.0, 0.0, 1.0]])
    # Camera sits above / in front: +Z world -> +Y view, and -Z view (closer).
    rx = np.asarray([[-1.0, 0.0, 0.0], [0.0, cp, sp], [0.0, sp, -cp]])
    rot = rx @ rz
    view = (verts - centre) @ rot.T
    scale = (TILE * 0.78) / span
    return view, scale


def render(path: str) -> Image.Image:
    verts, vnorm, faces, face_mat = load_obj(path)
    view, scale = camera(verts)
    img = np.zeros((TILE, TILE, 3), dtype=np.float64)
    img[:] = np.asarray([26, 24, 22], dtype=np.float64)
    zbuf = np.full((TILE, TILE), 1e30, dtype=np.float64)

    # view-space normal per face, recomputed from winding (robust)
    for corners, mat in zip(faces, face_mat):
        idx = [c[0] for c in corners]
        tri = view[idx]
        base, _contrast = kitlib.PALETTE.get(mat, ((170, 170, 170), 0.2))
        for i in range(2, len(tri)):
            p0, p1, p2 = tri[0], tri[i - 1], tri[i]
            n = np.cross(p1 - p0, p2 - p0)
            length = float(np.linalg.norm(n))
            if length < 1e-9:
                continue
            n = n / length
            # view space -> world-ish light (camera looks down -Z after rot), use view n
            lam = max(0.0, float(np.dot(n, LIGHT)) * -1.0)
            lam = 0.30 + 0.70 * abs(float(np.dot(n, LIGHT)))
            shade = np.asarray(base, dtype=np.float64) * min(1.35, lam * 1.15)
            colour = np.clip(shade, 0, 255)

            pts = [(p[0] * scale + TILE * 0.5, TILE * 0.5 - p[1] * scale, p[2]) for p in (p0, p1, p2)]
            xs = [p[0] for p in pts]
            ys = [p[1] for p in pts]
            x0, x1 = max(0, int(math.floor(min(xs)))), min(TILE - 1, int(math.ceil(max(xs))))
            y0, y1 = max(0, int(math.floor(min(ys)))), min(TILE - 1, int(math.ceil(max(ys))))
            if x1 < x0 or y1 < y0:
                continue
            px = np.arange(x0, x1 + 1) + 0.5
            py = np.arange(y0, y1 + 1) + 0.5
            gx, gy = np.meshgrid(px, py)
            ax, ay = pts[0][0], pts[0][1]
            bx, by = pts[1][0], pts[1][1]
            cx, cy = pts[2][0], pts[2][1]
            den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(den) < 1e-9:
                continue
            w0 = ((by - cy) * (gx - cx) + (cx - bx) * (gy - cy)) / den
            w1 = ((cy - ay) * (gx - cx) + (ax - cx) * (gy - cy)) / den
            w2 = 1.0 - w0 - w1
            inside = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
            if not inside.any():
                continue
            depth = w0 * pts[0][2] + w1 * pts[1][2] + w2 * pts[2][2]
            sub_z = zbuf[y0:y1 + 1, x0:x1 + 1]
            sub_c = img[y0:y1 + 1, x0:x1 + 1]
            mask = inside & (depth < sub_z)
            sub_z[mask] = depth[mask]
            sub_c[mask] = colour
    return Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGB")


def main(argv: list[str]) -> int:
    names = argv[1:]
    if not names:
        names = sorted(f[:-4] for f in os.listdir(OUT)
                       if f.endswith(".obj") and not f.startswith("_"))
    images = []
    for name in names:
        path = os.path.join(OUT, f"{name}.obj")
        if not os.path.exists(path):
            print(f"missing {path}")
            continue
        im = render(path)
        ImageDraw.Draw(im).text((6, TILE - 16), name, fill=(255, 236, 180))
        im.save(os.path.join(OUT, f"_preview_{name}.png"))
        images.append(im)
        print(f"previewed {name}")

    if images:
        cols = 5
        rows = (len(images) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * TILE, rows * TILE), (18, 18, 18))
        for i, im in enumerate(images):
            sheet.paste(im, ((i % cols) * TILE, (i // cols) * TILE))
        sheet_path = os.path.join(OUT, "_preview_sheet.png")
        sheet.save(sheet_path)
        print(f"sheet -> {sheet_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
