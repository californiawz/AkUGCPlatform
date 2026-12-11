"""Turn extracted MDX models into OBJ + MTL + PNG textures ready for the engine.

For every model it reads the texture list from the MDX itself, pulls those BLPs out of the archives, writes the PNGs
beside the OBJ (so the MTL can reference them by a short relative path), and then converts the geometry.

Usage:
    python Tools/War3/build_war3_assets.py "ArtSource/War3/**/*.mdx"
"""

from __future__ import annotations

import argparse
import glob
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import extract_war3_assets as extract  # noqa: E402
import mdx_to_obj  # noqa: E402


def build(mdx_path: str, out_dir: str, texture_root: str) -> str:
    with open(mdx_path, "rb") as handle:
        chunks = mdx_to_obj.read_chunks(handle.read()[4:])
    wanted = mdx_to_obj.read_textures(chunks)

    archives = extract.open_archives()
    fetched = []
    for texture in wanted:
        png_relative = os.path.splitext(texture.replace("\\", "/"))[0] + ".png"
        png_path = os.path.join(texture_root, *png_relative.split("/"))
        if not os.path.exists(png_path):
            payload = extract.read_file(archives, texture)
            if not payload:
                print(f"  texture missing in archives: {texture}")
                continue
            try:
                image = extract.blp_to_png(payload)
            except Exception as error:
                print(f"  texture failed: {texture} ({error})")
                continue
            os.makedirs(os.path.dirname(png_path), exist_ok=True)
            image.save(png_path)
        fetched.append(png_path)

    stem = os.path.splitext(os.path.basename(mdx_path))[0]
    obj_path = os.path.join(out_dir, stem + ".obj")
    vertices, triangles = mdx_to_obj.write_obj(mdx_path, obj_path, texture_root)

    # Rewrite the MTL so every map_Kd is a flat file copied beside the OBJ: engine importers resolve plain relative
    # names reliably, and `..` escapes out of the imported folder.
    mtl_path = os.path.splitext(obj_path)[0] + ".mtl"
    texture_dir = os.path.join(out_dir, "tex")
    os.makedirs(texture_dir, exist_ok=True)
    lines = []
    with open(mtl_path, "r", encoding="utf-8") as handle:
        for line in handle:
            if line.startswith("map_Kd "):
                absolute = os.path.join(texture_root, line.split(maxsplit=1)[1].strip())
                flat = os.path.basename(absolute)
                target = os.path.join(texture_dir, flat)
                if os.path.exists(absolute) and not os.path.exists(target):
                    shutil.copyfile(absolute, target)
                lines.append("map_Kd tex/" + flat)
            else:
                lines.append(line.rstrip("\n"))
    with open(mtl_path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")

    return f"{stem}: {vertices} verts, {triangles} tris, {len(fetched)} textures"


def main() -> int:
    parser = argparse.ArgumentParser(description="Build OBJ+MTL+PNG from extracted MDX models.")
    parser.add_argument("inputs", nargs="+", help="MDX files or glob patterns")
    parser.add_argument("--out", default="ArtSource/War3/obj", help="OBJ output directory")
    parser.add_argument("--textures", default="ArtSource/War3/textures", help="PNG texture directory")
    args = parser.parse_args()

    paths: list[str] = []
    for pattern in args.inputs:
        paths.extend(glob.glob(pattern, recursive=True) or [pattern])
    paths = sorted(path for path in set(paths) if path.lower().endswith(".mdx"))
    if not paths:
        print("no MDX files found")
        return 1

    os.makedirs(args.out, exist_ok=True)
    failures = 0
    for path in paths:
        try:
            print(build(path, args.out, args.textures))
        except Exception as error:
            print(f"{os.path.basename(path)}: FAILED {error}")
            failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
