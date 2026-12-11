"""Render a quick shaded preview of OBJ files into one PNG contact sheet.

The point is eyes on the geometry before it goes into the engine: a z-sorted triangle fill plus a faint wireframe is
enough to tell a tree from a rock and to spot a model that came out inside-out. No dependencies beyond numpy/Pillow.

Usage:
    python Tools/War3/preview_obj.py --out Saved/AIAgent/war3_preview.png ArtSource/War3/obj/*.obj
"""

from __future__ import annotations

import argparse
import glob
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont


def load_obj(path: str) -> tuple[np.ndarray, list[tuple[int, int, int]]]:
    vertices: list[tuple[float, float, float]] = []
    faces: list[tuple[int, int, int]] = []
    with open(path, "r", encoding="utf-8", errors="ignore") as handle:
        for line in handle:
            if line.startswith("v "):
                parts = line.split()
                vertices.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif line.startswith("f "):
                indices = [int(token.split("/")[0]) - 1 for token in line.split()[1:]]
                for corner in range(1, len(indices) - 1):
                    faces.append((indices[0], indices[corner], indices[corner + 1]))
    return np.array(vertices, dtype=np.float64), faces


def render(path: str, size: int = 320, yaw: float = math.radians(35.0)) -> Image.Image:
    vertices, faces = load_obj(path)
    image = Image.new("RGB", (size, size), (24, 26, 32))
    if len(vertices) == 0 or not faces:
        return image

    cos_y, sin_y = math.cos(yaw), math.sin(yaw)
    rotation = np.array([[cos_y, 0, sin_y], [0, 1, 0], [-sin_y, 0, cos_y]])
    rotated = vertices @ rotation.T

    # Isometric tilt, then an orthographic fit into the tile.
    tilt = math.radians(20.0)
    screen_x = rotated[:, 0]
    screen_y = -(rotated[:, 2] * math.cos(tilt) - rotated[:, 1] * math.sin(tilt))
    depth = rotated[:, 1] * math.cos(tilt) + rotated[:, 2] * math.sin(tilt)

    span = max(screen_x.ptp(), screen_y.ptp(), 1e-6)
    scale = (size * 0.82) / span
    px = (screen_x - screen_x.mean()) * scale + size / 2
    py = (screen_y - screen_y.mean()) * scale + size / 2

    order = sorted(range(len(faces)), key=lambda index: np.mean([depth[vertex] for vertex in faces[index]]))
    draw = ImageDraw.Draw(image)
    light = np.array([0.4, 0.8, 0.45])
    light = light / np.linalg.norm(light)
    for index in order:
        a, b, c = faces[index]
        triangle = np.array(vertices[[a, b, c]])
        normal = np.cross(triangle[1] - triangle[0], triangle[2] - triangle[0])
        length = np.linalg.norm(normal)
        if length < 1e-9:
            continue
        shade = 0.35 + 0.65 * abs(float(np.dot(normal / length, light)))
        colour = (int(150 * shade + 30), int(158 * shade + 32), int(150 * shade + 40))
        points = [(float(px[vertex]), float(py[vertex])) for vertex in (a, b, c)]
        draw.polygon(points, fill=colour)
        draw.line(points + [points[0]], fill=(20, 22, 28), width=1)

    draw.text((8, 6), os.path.basename(path), fill=(230, 230, 230))
    draw.text((8, size - 18), f"{len(vertices)}v {len(faces)}t", fill=(150, 150, 160))
    return image


def main() -> int:
    parser = argparse.ArgumentParser(description="Contact sheet preview for OBJ files.")
    parser.add_argument("inputs", nargs="+")
    parser.add_argument("--out", default="Saved/AIAgent/war3_preview.png")
    parser.add_argument("--columns", type=int, default=4)
    args = parser.parse_args()

    paths: list[str] = []
    for pattern in args.inputs:
        paths.extend(glob.glob(pattern) or [pattern])
    paths = sorted(path for path in set(paths) if path.lower().endswith(".obj"))
    if not paths:
        print("no OBJ files found")
        return 1

    tiles = [render(path) for path in paths]
    size = tiles[0].width
    columns = min(args.columns, len(tiles))
    rows = (len(tiles) + columns - 1) // columns
    sheet = Image.new("RGB", (columns * size, rows * size), (16, 18, 22))
    for index, tile in enumerate(tiles):
        sheet.paste(tile, ((index % columns) * size, (index // columns) * size))

    os.makedirs(os.path.dirname(args.out) or ".", exist_ok=True)
    sheet.save(args.out)
    print(f"{len(tiles)} models -> {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
