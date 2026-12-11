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


def load_obj(path: str) -> tuple[np.ndarray, list[tuple[int, int, int]], np.ndarray, dict[str, str]]:
    vertices: list[tuple[float, float, float]] = []
    uvs: list[tuple[float, float]] = []
    faces: list[tuple[int, int, int]] = []
    face_uvs: list[tuple[int, int, int]] = []
    material_order: list[str] = []
    face_material: list[str] = []
    textures: dict[str, str] = {}
    current = ""
    with open(path, "r", encoding="utf-8", errors="ignore") as handle:
        for line in handle:
            if line.startswith("v "):
                parts = line.split()
                vertices.append((float(parts[1]), float(parts[2]), float(parts[3])))
            elif line.startswith("vt "):
                parts = line.split()
                uvs.append((float(parts[1]), float(parts[2])))
            elif line.startswith("usemtl "):
                current = line.split(maxsplit=1)[1].strip()
                material_order.append(current)
            elif line.startswith("mtllib "):
                mtl_path = os.path.join(os.path.dirname(path), line.split(maxsplit=1)[1].strip())
                if os.path.exists(mtl_path):
                    name = ""
                    with open(mtl_path, "r", encoding="utf-8", errors="ignore") as mtl:
                        for mtl_line in mtl:
                            if mtl_line.startswith("newmtl "):
                                name = mtl_line.split(maxsplit=1)[1].strip()
                            elif mtl_line.startswith("map_Kd ") and name:
                                candidate = mtl_line.split(maxsplit=1)[1].strip()
                                full = os.path.join(os.path.dirname(mtl_path), candidate)
                                if os.path.exists(full):
                                    textures[name] = full
            elif line.startswith("f "):
                tokens = line.split()[1:]
                vertex_ids = [int(token.split("/")[0]) - 1 for token in tokens]
                uv_ids = []
                for token in tokens:
                    pieces = token.split("/")
                    uv_ids.append(int(pieces[1]) - 1 if len(pieces) > 1 and pieces[1] else -1)
                for corner in range(1, len(vertex_ids) - 1):
                    faces.append((vertex_ids[0], vertex_ids[corner], vertex_ids[corner + 1]))
                    face_uvs.append((uv_ids[0], uv_ids[corner], uv_ids[corner + 1]))
                    face_material.append(current)
    return np.array(vertices, dtype=np.float64), faces, np.array(uvs, dtype=np.float64), {
        "textures": textures,
        "uvs": np.array(face_uvs, dtype=np.int64).reshape(-1, 3),
        "materials": face_material,
    }


def load_texture(path: str) -> np.ndarray:
    image = Image.open(path).convert("RGBA")
    return np.array(image)


def render(path: str, size: int = 320, yaw: float = math.radians(35.0)) -> Image.Image:
    vertices, faces, uv_values, extra = load_obj(path)
    image = Image.new("RGB", (size, size), (24, 26, 32))
    if len(vertices) == 0 or not faces:
        return image

    textures = {name: load_texture(file) for name, file in extra["textures"].items()}
    face_uvs = extra["uvs"]
    face_material = extra["materials"]

    cos_y, sin_y = math.cos(yaw), math.sin(yaw)
    rotation = np.array([[cos_y, 0, sin_y], [0, 1, 0], [-sin_y, 0, cos_y]])
    rotated = vertices @ rotation.T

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
        triangle = vertices[[a, b, c]]
        normal = np.cross(triangle[1] - triangle[0], triangle[2] - triangle[0])
        length = np.linalg.norm(normal)
        if length < 1e-9:
            continue
        shade = 0.45 + 0.55 * abs(float(np.dot(normal / length, light)))
        points = [(float(px[vertex]), float(py[vertex])) for vertex in (a, b, c)]
        uv_index = face_uvs[index]
        texture = textures.get(face_material[index])
        if texture is not None and min(uv_index) >= 0 and max(uv_index) < len(uv_values):
            try:
                mask = Image.new("L", (size, size), 0)
                ImageDraw.Draw(mask).polygon(points, fill=255)
                box = (
                    int(min(point[0] for point in points)) - 1,
                    int(min(point[1] for point in points)) - 1,
                    int(max(point[0] for point in points)) + 2,
                    int(max(point[1] for point in points)) + 2,
                )
                if box[2] - box[0] < 2 or box[3] - box[1] < 2:
                    raise ValueError("tiny")
                coords = np.array([uv_values[uv] for uv in uv_index], dtype=np.float32)
                source = tuple(int(round(value * 2)) for value in coords.min(axis=0)) + tuple(
                    int(round(value * 2)) for value in coords.max(axis=0)
                )
                # Solve for UV as an affine function of screen position, i.e. the inverse of the projection.
                screen_matrix = np.array([[point[0], point[1], 1.0] for point in points], dtype=np.float64)
                coords = np.array([uv_values[uv] for uv in uv_index], dtype=np.float64)
                try:
                    coeffs = np.linalg.solve(screen_matrix, coords)
                except np.linalg.LinAlgError:
                    raise ValueError("degenerate triangle")
                height, width = texture.shape[:2]
                patch = []
                for x in range(box[0], box[2]):
                    row = []
                    for y in range(box[1], box[3]):
                        u = coeffs[0, 0] * x + coeffs[1, 0] * y + coeffs[2, 0]
                        v = coeffs[0, 1] * x + coeffs[1, 1] * y + coeffs[2, 1]
                        tx = int(u * width) % width
                        ty = int((1.0 - v) * height) % height
                        pixel = texture[ty, tx]
                        row.append((int(pixel[0] * shade), int(pixel[1] * shade), int(pixel[2] * shade)))
                    patch.append(row)
                patch_image = Image.new("RGB", (box[2] - box[0], box[3] - box[1]))
                patch_image.putdata([pixel for column in patch for pixel in column])
                image.paste(patch_image, (box[0], box[1]), mask.crop(box))
                continue
            except Exception:
                pass
        colour = (int(150 * shade + 30), int(158 * shade + 32), int(150 * shade + 40))
        draw.polygon(points, fill=colour)
        draw.line(points + [points[0]], fill=(20, 22, 28), width=1)

    draw.text((8, 6), os.path.basename(path), fill=(230, 230, 230))
    textured = sum(1 for name in face_material if name in textures)
    draw.text((8, size - 18), f"{len(vertices)}v {len(faces)}t tex={textured}", fill=(150, 150, 160))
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
