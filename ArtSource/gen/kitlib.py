"""Low-poly kit authoring lib for the Warcraft-III-Reforged-inspired art pass.

Built on top of objkit, adding:
  * hard-surface primitives (cylinder / cone / box / blobby rock / pyramid roof),
  * a MeshBuilder that merges primitives into ONE multi-material OBJ with
    flat-shaded, per-face box-projected UVs (crisp stylized look, no UV authoring),
  * automatic winding fix per primitive via signed volume so normals always
    point outward,
  * a painted-texture generator (PIL) for the shared palette.

Conventions: 1 unit == 1 uu, Z-up, origin at the centre of the bottom face.
"""

from __future__ import annotations

import math
import os
import zlib
from typing import Dict, List, Sequence, Tuple

import numpy as np
from PIL import Image, ImageDraw

import objkit

Vec3 = Tuple[float, float, float]


# --------------------------------------------------------------------------- #
# Palette
# --------------------------------------------------------------------------- #
# name -> (base rgb, contrast, roughness hint). Colours are warm and saturated
# to match the Reforged palette: dusty stone, ochre wood, deep greens.
PALETTE: Dict[str, Tuple[Tuple[int, int, int], float]] = {
    "stone":      ((146, 138, 122), 0.22),
    "stone_dark": ((96, 92, 82), 0.20),
    "moss_stone": ((112, 124, 88), 0.22),
    "cobble":     ((132, 126, 114), 0.20),
    "dirt":       ((122, 92, 62), 0.18),
    "grass":      ((94, 124, 58), 0.20),
    "grass_dark": ((62, 96, 44), 0.18),
    "wood":       ((124, 84, 48), 0.20),
    "wood_dark":  ((78, 52, 30), 0.18),
    "metal":      ((138, 137, 132), 0.26),
    "gold":       ((198, 158, 62), 0.26),
    "cloth_blue": ((52, 92, 148), 0.22),
    "cloth_red":  ((148, 54, 50), 0.22),
    "leather":    ((108, 74, 42), 0.18),
    "skin":       ((206, 156, 112), 0.14),
    "skin_green": ((110, 138, 82), 0.14),
    "fire":       ((240, 140, 50), 0.30),
    "bone":       ((216, 208, 186), 0.16),
}


def _value_noise(size: int, cells: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    grid = rng.random((cells + 1, cells + 1))
    grid[-1, :] = grid[0, :]
    grid[:, -1] = grid[:, 0]
    xs = np.linspace(0, cells, size, endpoint=False)
    ys = np.linspace(0, cells, size, endpoint=False)
    x0 = np.floor(xs).astype(int)
    y0 = np.floor(ys).astype(int)
    fx = xs - x0
    fy = ys - y0
    fx = fx * fx * (3 - 2 * fx)
    fy = fy * fy * (3 - 2 * fy)
    a = grid[np.ix_(y0, x0)]
    b = grid[np.ix_(y0, x0 + 1)]
    c = grid[np.ix_(y0 + 1, x0)]
    d = grid[np.ix_(y0 + 1, x0 + 1)]
    top = a + (b - a) * fx[None, :]
    bot = c + (d - c) * fx[None, :]
    return top + (bot - top) * fy[:, None]


def _overlay_pattern(image: "Image.Image", name: str, base, seed: int, size: int) -> None:
    """Hand-drawn motif for materials whose look is defined by structure, not noise."""
    rng = np.random.default_rng(seed + 101)
    draw = ImageDraw.Draw(image)

    def tint(factor: float):
        return tuple(int(max(0, min(255, c * factor))) for c in base)

    if name == "cobble":
        cell = max(8, size // 8)
        for gy in range(size // cell):
            for gx in range(size // cell):
                # Rows are offset by half a stone so the pattern reads as paving.
                dx = (cell // 2) if (gy % 2) else 0
                x0 = gx * cell + dx + int(rng.integers(-3, 4)) + 2
                y0 = gy * cell + int(rng.integers(-3, 4)) + 2
                x1 = x0 + cell - 6
                y1 = y0 + cell - 6
                if y1 >= size:
                    y1 = size - 3
                shade = float(rng.uniform(0.86, 1.14))
                box = (x0, y0, x1, y1)
                draw.ellipse(box, fill=tint(shade))
                draw.arc(box, 195, 345, fill=tint(shade * 1.28), width=2)
                draw.arc(box, 15, 165, fill=tint(shade * 0.70), width=2)
    elif name == "grass":
        for _ in range(420):
            x = int(rng.integers(0, size))
            y = int(rng.integers(0, size))
            length = int(rng.integers(5, 14))
            lean = int(rng.integers(-4, 5))
            draw.line((x, y, x + lean, y - length), fill=tint(float(rng.uniform(0.70, 1.30))), width=1)
    elif name in ("wood", "wood_dark"):
        for _ in range(26):
            y = int(rng.integers(0, size))
            tone = tint(float(rng.uniform(0.78, 1.18)))
            draw.line((0, y, size, y + int(rng.integers(-6, 7))), fill=tone, width=int(rng.integers(1, 3)))
        for _ in range(5):
            cx = int(rng.integers(0, size))
            cy = int(rng.integers(0, size))
            r = int(rng.integers(4, 9))
            draw.ellipse((cx - r, cy - r * 2, cx + r, cy + r * 2), outline=tint(0.62), width=2)
    elif name == "dirt":
        for _ in range(260):
            x = int(rng.integers(0, size))
            y = int(rng.integers(0, size))
            r = int(rng.integers(2, 7))
            draw.ellipse((x - r, y - r, x + r, y + r), fill=tint(float(rng.uniform(0.80, 1.16))))
    elif name in ("cloth_blue", "cloth_red"):
        step = max(4, size // 32)
        for i in range(0, size, step):
            draw.line((0, i, size, i), fill=tint(1.18), width=1)
            draw.line((i, 0, i, size), fill=tint(0.84), width=1)
        for i in range(0, size, step * 4):
            draw.line((0, i, size, i), fill=tint(0.74), width=2)
    elif name in ("metal", "gold"):
        for _ in range(120):
            x = int(rng.integers(0, size))
            y = int(rng.integers(0, size))
            length = int(rng.integers(8, 30))
            draw.line((x, y, x + length, y - length // 3),
                      fill=tint(float(rng.uniform(0.72, 1.34))), width=1)


def paint_texture(path: str, name: str, size: int = 256) -> str:
    """Hand-painted-looking tileable texture for one palette entry."""
    base, contrast = PALETTE[name]
    # Deterministic across runs; builtin hash() is salted per process.
    seed = int(zlib.crc32(name.encode("utf-8"))) % 100000
    n = (
        _value_noise(size, 4, seed) * 0.5
        + _value_noise(size, 8, seed + 1) * 0.28
        + _value_noise(size, 16, seed + 2) * 0.14
        + _value_noise(size, 32, seed + 3) * 0.08
    )
    n = (n - n.mean()) / (n.std() + 1e-6)
    # Brush strokes: streaks along X so stone/wood read as hand-brushed.
    stroke = _value_noise(size, 3, seed + 11)
    stroke = np.repeat(stroke[size // 2: size // 2 + 1, :], size, axis=0)
    stroke = (stroke - stroke.mean()) / (stroke.std() + 1e-6)
    value = n * 0.75 + stroke * 0.35

    rgb = np.asarray(base, dtype=np.float64)[None, None, :]
    shade = 1.0 + value[..., None] * contrast
    img = np.clip(rgb * shade, 0, 255).astype(np.uint8)

    # Painted edge highlights: thin bright rim on the strongest noise cells.
    edge = np.abs(np.gradient(n)[0]) + np.abs(np.gradient(n)[1])
    edge = np.clip((edge - edge.mean()) / (edge.std() + 1e-6), 0, 1) ** 3
    img = np.clip(img.astype(np.float64) + edge[..., None] * 34.0, 0, 255).astype(np.uint8)

    image = Image.fromarray(img, "RGB")
    draw = ImageDraw.Draw(image)
    _overlay_pattern(image, name, base, seed, size)
    if name not in ("cobble", "grass", "dirt", "cloth_blue", "cloth_red"):
        # Scribbled highlight strokes give the flat-colour areas some paint energy.
        rng = np.random.default_rng(seed + 7)
        for _ in range(26):
            x = int(rng.integers(0, size))
            y = int(rng.integers(0, size))
            length = int(rng.integers(10, 42))
            tilt = int(rng.integers(-5, 6))
            draw.line((x, y, x + length, y + tilt), fill=tuple(int(min(255, c * 1.16)) for c in base), width=1)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    image.save(path)
    return path


# --------------------------------------------------------------------------- #
# Primitives (all sit on z = 0, centred in XY, CCW-outward winding)
# --------------------------------------------------------------------------- #

def cylinder(r_bottom: float, r_top: float, height: float,
             segments: int = 12, caps: bool = True) -> Tuple[np.ndarray, List[List[int]]]:
    verts: List[Vec3] = []
    faces: List[List[int]] = []
    for s in range(segments):
        theta = 2.0 * math.pi * s / segments
        verts.append((r_bottom * math.cos(theta), r_bottom * math.sin(theta), 0.0))
    for s in range(segments):
        theta = 2.0 * math.pi * s / segments
        verts.append((r_top * math.cos(theta), r_top * math.sin(theta), height))
    for s in range(segments):
        s2 = (s + 1) % segments
        faces.append([s, s2, segments + s2, segments + s])
    if caps:
        bottom_start = len(verts)
        verts.append((0.0, 0.0, 0.0))
        top_start = len(verts)
        verts.append((0.0, 0.0, height))
        for s in range(segments):
            s2 = (s + 1) % segments
            faces.append([bottom_start, s2, s])
            faces.append([top_start, segments + s, segments + s2])
    return np.asarray(verts, dtype=np.float64), faces


def pyramid(width: float, depth: float, height: float,
            overhang: float = 0.0) -> Tuple[np.ndarray, List[List[int]]]:
    hw, hd = width * 0.5 + overhang, depth * 0.5 + overhang
    verts = np.asarray([
        (-hw, -hd, 0.0), (hw, -hd, 0.0), (hw, hd, 0.0), (-hw, hd, 0.0),
        (0.0, 0.0, height),
    ], dtype=np.float64)
    faces = [
        [0, 1, 2, 3],
        [0, 4, 1],
        [1, 4, 2],
        [2, 4, 3],
        [3, 4, 0],
    ]
    return verts, faces


def rock(radius: float, height: float, seed: int, noise: float = 0.22,
         segments: int = 9, rings: int = 5) -> Tuple[np.ndarray, List[List[int]]]:
    verts, faces, _ = objkit.blobby_capsule(
        half_height=height * 0.5,
        radius_xy=(radius, radius * 0.85),
        segments=segments,
        rings=rings,
        seed=seed,
        noise=noise,
        noise_freq=2,
        taper_top=0.72,
        taper_bottom=0.92,
    )
    return verts, faces


def blob(radius: float, seed: int, noise: float = 0.16, squash: float = 0.85,
         segments: int = 10, rings: int = 6) -> Tuple[np.ndarray, List[List[int]]]:
    verts, faces, _ = objkit.blobby_capsule(
        half_height=radius * squash,
        radius_xy=(radius, radius),
        segments=segments,
        rings=rings,
        seed=seed,
        noise=noise,
        noise_freq=2,
        taper_top=0.95,
        taper_bottom=0.95,
    )
    return verts, faces


def quad(w: float, h: float) -> Tuple[np.ndarray, List[List[int]]]:
    verts = np.asarray([(-w * 0.5, 0.0, 0.0), (w * 0.5, 0.0, 0.0),
                        (w * 0.5, 0.0, h), (-w * 0.5, 0.0, h)], dtype=np.float64)
    return verts, [[0, 1, 2, 3]]


# --------------------------------------------------------------------------- #
# Builder
# --------------------------------------------------------------------------- #

def _signed_volume(verts: np.ndarray, faces: Sequence[Sequence[int]]) -> float:
    total = 0.0
    for face in faces:
        for i in range(2, len(face)):
            a, b, c = verts[face[0]], verts[face[i - 1]], verts[face[i]]
            total += float(np.dot(a, np.cross(b, c))) / 6.0
    return total


def _rot_z(verts: np.ndarray, angle: float) -> np.ndarray:
    c, s = math.cos(angle), math.sin(angle)
    m = np.asarray([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
    return verts @ m.T


def _rot_x(verts: np.ndarray, angle: float) -> np.ndarray:
    c, s = math.cos(angle), math.sin(angle)
    m = np.asarray([[1.0, 0.0, 0.0], [0.0, c, -s], [0.0, s, c]])
    return verts @ m.T


def _rot_y(verts: np.ndarray, angle: float) -> np.ndarray:
    c, s = math.cos(angle), math.sin(angle)
    m = np.asarray([[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]])
    return verts @ m.T


class Builder:
    """Merges primitives into a single flat-shaded multi-material OBJ."""

    def __init__(self, uv_tile: float = 180.0) -> None:
        self.verts: List[Vec3] = []
        self.uvs: List[Tuple[float, float]] = []
        self.normals: List[Vec3] = []
        self.corners: List[List[Tuple[int, int, int]]] = []  # (v, vt, vn) 0-based
        self.face_mat: List[str] = []
        self.uv_tile = uv_tile

    def add(self, prim: Tuple[np.ndarray, List[List[int]]], mat: str,
            offset: Sequence[float] = (0.0, 0.0, 0.0),
            rot_z: float = 0.0, rot_x: float = 0.0, rot_y: float = 0.0,
            scale: Sequence[float] = (1.0, 1.0, 1.0)) -> None:
        verts = np.asarray(prim[0], dtype=np.float64).copy()
        faces = [list(f) for f in prim[1]]
        verts = verts * np.asarray(scale, dtype=np.float64)
        if rot_z:
            verts = _rot_z(verts, rot_z)
        if rot_x:
            verts = _rot_x(verts, rot_x)
        if rot_y:
            verts = _rot_y(verts, rot_y)
        verts = verts + np.asarray(offset, dtype=np.float64)

        if _signed_volume(verts, faces) < 0.0:
            faces = [list(reversed(f)) for f in faces]

        self._append(verts, faces, mat)

    def _append(self, verts: np.ndarray, faces: Sequence[Sequence[int]], mat: str) -> None:
        for face in faces:
            idx = list(face)
            n = np.zeros(3)
            for i in range(len(idx)):
                a = verts[idx[i]]
                b = verts[idx[(i + 1) % len(idx)]]
                n[0] += (a[1] - b[1]) * (a[2] + b[2])
                n[1] += (a[2] - b[2]) * (a[0] + b[0])
                n[2] += (a[0] - b[0]) * (a[1] + b[1])
            length = float(np.linalg.norm(n))
            if length < 1e-12:
                continue
            n = n / length
            axis = int(np.argmax(np.abs(n)))
            corners: List[Tuple[int, int, int]] = []
            for vi in idx:
                p = verts[vi]
                if axis == 0:
                    u, v = p[1], p[2]
                elif axis == 1:
                    u, v = p[0], p[2]
                else:
                    u, v = p[0], p[1]
                self.verts.append((float(p[0]), float(p[1]), float(p[2])))
                self.uvs.append((u / self.uv_tile, v / self.uv_tile))
                self.normals.append((float(n[0]), float(n[1]), float(n[2])))
                corners.append((len(self.verts) - 1, len(self.uvs) - 1, len(self.normals) - 1))
            self.corners.append(corners)
            self.face_mat.append(mat)

    def seat(self) -> None:
        zmin = min(v[2] for v in self.verts)
        self.verts = [(v[0], v[1], v[2] - zmin) for v in self.verts]

    def center_xy(self) -> None:
        xs = [v[0] for v in self.verts]
        ys = [v[1] for v in self.verts]
        dx = -(min(xs) + max(xs)) * 0.5
        dy = -(min(ys) + max(ys)) * 0.5
        self.verts = [(v[0] + dx, v[1] + dy, v[2]) for v in self.verts]

    def write(self, obj_path: str, name: str) -> str:
        mtl_file = os.path.splitext(os.path.basename(obj_path))[0] + ".mtl"
        materials = sorted(set(self.face_mat))
        mtl_path = os.path.join(os.path.dirname(os.path.abspath(obj_path)), mtl_file)
        mtl_lines = ["# generated by ArtSource/gen/kitlib.py"]
        for mat in materials:
            mtl_lines += [
                f"newmtl {mat}",
                "Ka 1.000 1.000 1.000",
                "Kd 0.800 0.800 0.800",
                "Ks 0.000 0.000 0.000",
                "d 1.0",
                "illum 1",
                f"map_Kd T_{mat}.png",
            ]
        os.makedirs(os.path.dirname(os.path.abspath(obj_path)), exist_ok=True)
        with open(mtl_path, "w", encoding="utf-8", newline="\n") as handle:
            handle.write("\n".join(mtl_lines) + "\n")

        lines = ["# generated by ArtSource/gen/kitlib.py", f"o {name}", f"mtllib {mtl_file}"]
        for v in self.verts:
            lines.append(f"v {v[0]:.5f} {v[1]:.5f} {v[2]:.5f}")
        for t in self.uvs:
            lines.append(f"vt {t[0]:.5f} {t[1]:.5f}")
        for n in self.normals:
            lines.append(f"vn {n[0]:.5f} {n[1]:.5f} {n[2]:.5f}")
        current = None
        for corners, mat in zip(self.corners, self.face_mat):
            if mat != current:
                lines.append(f"usemtl {mat}")
                current = mat
            lines.append("f " + " ".join(
                f"{v + 1}/{t + 1}/{n + 1}" for (v, t, n) in corners))
        with open(obj_path, "w", encoding="utf-8", newline="\n") as handle:
            handle.write("\n".join(lines) + "\n")
        return obj_path

    def report(self, obj_path: str) -> str:
        arr = np.asarray(self.verts)
        ext = arr.max(axis=0) - arr.min(axis=0)
        tris = sum(len(c) - 2 for c in self.corners)
        mats = len(set(self.face_mat))
        return (f"{os.path.basename(obj_path)}: {tris} tris, {mats} mats, "
                f"extent=({ext[0]:.0f},{ext[1]:.0f},{ext[2]:.0f}), zmin={arr[:, 2].min():.1f}")
