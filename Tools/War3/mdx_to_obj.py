"""Convert Warcraft III MDX models to Wavefront OBJ so Unreal can import them as static meshes.

MDX is tag+size framed, and both the top level (GEOS/MTLS/TEXS/BONE...) and the inside of a geoset (VRTX/NRMS/PTYP/PCNT/
PVTX/MTGS/UVAS/UVBS) use that framing. Inside a geoset the size field of a sub-chunk is an *element count*, not a byte
count, which is the one detail that trips up naive parsers.

Only the bind-pose geosets are read: bones, sequences and animation tracks are skipped, so the output is a still model -
right for doodads (trees, rocks, fences, huts) and usable as a placeholder for units.

Usage:
    python Tools/War3/mdx_to_obj.py ArtSource/War3/Doodads/Terrain/AshenTree/AshenTree0.mdx
    python Tools/War3/mdx_to_obj.py --out ArtSource/War3/obj ArtSource/War3/Units/**/*.mdx
"""

from __future__ import annotations

import argparse
import glob
import os
import struct
import sys

PRIMITIVE_VERTEX_COUNT = {0: 1, 1: 2, 2: 3, 3: 4, 4: 4}


def read_chunks(data: bytes) -> list[tuple[str, bytes]]:
    """Walks a tag+size framed byte range; the payload of each chunk is returned raw."""
    chunks: list[tuple[str, bytes]] = []
    offset = 0
    while offset + 8 <= len(data):
        tag = data[offset : offset + 4].decode("ascii", "ignore")
        size = struct.unpack_from("<I", data, offset + 4)[0]
        if not tag.strip("\x00"):
            break
        chunks.append((tag, data[offset + 8 : offset + 8 + size]))
        offset += 8 + size
    return chunks


def numbers(payload: bytes, fmt: str, components: int = 1) -> list:  # legacy helper
    """A geoset sub-chunk stores an element count, not a byte count; components is how many values per element."""
    if len(payload) < 4:
        return []
    count = struct.unpack_from("<I", payload, 0)[0]
    stride = struct.calcsize(fmt) * components
    available = (len(payload) - 4) // stride if stride else 0
    count = min(count * components, available * components)
    if count <= 0:
        return []
    return list(struct.unpack_from(f"<{count}{fmt}", payload, 4))


def read_textures(chunks: list[tuple[str, bytes]]) -> list[str]:
    """TEXS holds 268-byte entries (a 260-byte path, then replaceable id and flags) with no count prefix."""
    payload = next((body for tag, body in chunks if tag == "TEXS"), None)
    if not payload:
        return []
    textures = []
    for start in range(0, len(payload) - 267, 268):
        # Each entry starts with a 4-byte replaceable id, then the 260-byte path, then flags. Empty paths keep their
        # slot: material layers index into this list positionally.
        path = payload[start + 4 : start + 264].split(b"\x00", 1)[0].decode("utf-8", "ignore").strip()
        textures.append(path)
    return textures


def read_materials(chunks: list[tuple[str, bytes]]) -> list[list[dict]]:
    """One entry per material, each a list of layers carrying a texture index.

    The layer list is read by walking the layer records directly: the nested LAYS chunk's size field does not always match
    the enclosing material's size, so framing it as a chunk truncates the last layer.
    """
    payload = next((body for tag, body in chunks if tag == "MTLS"), None)
    if not payload:
        return []
    materials = []
    offset = 0
    while offset + 12 <= len(payload):
        size = struct.unpack_from("<I", payload, offset)[0]
        if size < 12 or offset + size > len(payload):
            break
        entry = payload[offset : offset + size]
        layers = []
        tag_at = entry.find(b"LAYS", 12)
        if tag_at >= 0 and tag_at + 8 <= len(entry):
            layer_count = struct.unpack_from("<I", entry, tag_at + 4)[0]
            cursor = tag_at + 8
            for _ in range(layer_count):
                if cursor + 28 > len(entry):
                    break
                layer_size = struct.unpack_from("<I", entry, cursor)[0]
                if layer_size < 28:
                    break
                texture_id = struct.unpack_from("<I", entry, cursor + 12)[0]
                alpha = struct.unpack_from("<f", entry, cursor + 24)[0]
                layers.append({"texture": texture_id, "alpha": alpha})
                cursor += layer_size
        materials.append(layers)
        offset += size
    return materials


# Inside a geoset the size field of a sub-chunk counts elements, not bytes; this is the element layout per tag.
GEOSET_ELEMENTS = {
    "VRTX": ("f", 3),
    "NRMS": ("f", 3),
    "PTYP": ("I", 1),
    "PCNT": ("I", 1),
    "PVTX": ("H", 1),
    "GNDX": ("B", 1),
    "MTGS": ("H", 1),
    "UVAS": ("B", 1),
    "UVBS": ("f", 2),
}


def read_geosets_in(payload: bytes) -> list[dict]:
    """Finds every geoset in a GEOS payload.

    Chunk order differs between builds (some store MTGS and put UVAS/UVBS before the material, others use MTGC and put
    them after), so rather than trusting one fixed layout this anchors on the VRTX/NRMS pair and then looks for the UV
    and material tags in the surrounding bytes.
    """
    geosets: list[dict] = []
    position = 0
    while position < len(payload) - 8:
        start = payload.find(b"VRTX", position)
        if start < 0:
            break
        position = start + 4
        if start + 8 > len(payload):
            break
        vertex_count = struct.unpack_from("<I", payload, start + 4)[0]
        if vertex_count <= 0 or vertex_count > 200000:
            continue
        vertices_end = start + 8 + vertex_count * 12
        if payload[vertices_end : vertices_end + 4] != b"NRMS":
            continue
        if vertices_end + 8 + vertex_count * 12 > len(payload):
            continue

        vertices = list(struct.unpack_from(f"<{vertex_count * 3}f", payload, start + 8))
        cursor = vertices_end
        primitive_types: list[int] = []
        primitive_counts: list[int] = []
        indices: list[int] = []
        material_id = 0
        while cursor + 8 <= len(payload):
            tag = payload[cursor : cursor + 4]
            count = struct.unpack_from("<I", payload, cursor + 4)[0]
            if tag == b"NRMS":
                cursor += 8 + count * 12
            elif tag in (b"PTYP", b"PCNT"):
                values = list(struct.unpack_from(f"<{count}I", payload, cursor + 8))
                (primitive_types if tag == b"PTYP" else primitive_counts).extend(values)
                cursor += 8 + count * 4
            elif tag == b"PVTX":
                indices.extend(struct.unpack_from(f"<{count}H", payload, cursor + 8))
                cursor += 8 + count * 2
            elif tag == b"GNDX":
                cursor += 8 + count
            elif tag in (b"MTGC", b"MTGS"):
                cursor += 8 + count * (4 if tag == b"MTGC" else 2)
            elif tag == b"MATS":
                material_id = struct.unpack_from("<I", payload, cursor + 8)[0]
                cursor += 12
            else:
                break

        window = payload[cursor : cursor + 4096]
        uvs: list[float] = []
        uv_start = window.find(b"UVBS")
        if uv_start >= 0 and uv_start + 8 <= len(window):
            uv_count = struct.unpack_from("<I", window, uv_start + 4)[0]
            uv_count = min(uv_count, vertex_count)
            if uv_count > 0 and uv_start + 8 + uv_count * 8 <= len(window):
                uvs = list(struct.unpack_from(f"<{uv_count * 2}f", window, uv_start + 8))

        material_id = material_id  # already read while walking MATS in the chunk sequence

        triangles: list[tuple[int, int, int]] = []
        index_cursor = 0
        for type_index, count in enumerate(primitive_counts):
            kind = primitive_types[type_index] if type_index < len(primitive_types) else 2
            group = indices[index_cursor : index_cursor + count]
            index_cursor += count
            if len(group) < 3:
                continue
            if kind == 1:  # lines: no surface
                continue
            if kind == 3:  # triangle strip
                for corner in range(len(group) - 2):
                    a, b, c = group[corner], group[corner + 1], group[corner + 2]
                    triangles.append((a, b, c) if corner % 2 == 0 else (b, a, c))
            elif kind == 4:  # this build tags plain triangle lists as 4; grouping by three is what fits the indices
                for base in range(0, len(group) - 2, 3):
                    triangles.append((group[base], group[base + 1], group[base + 2]))
            else:  # 2 (triangles) and anything unexpected: fixed groups of three
                for base in range(0, len(group) - 2, 3):
                    triangles.append((group[base], group[base + 1], group[base + 2]))

        geosets.append(
            {
                "vertices": vertices,
                "uvs": uvs,
                "triangles": triangles,
                "material": material_id,
            }
        )
    return geosets


def write_obj(mdx_path: str, out_path: str, texture_dir: str) -> tuple[int, int]:
    with open(mdx_path, "rb") as handle:
        data = handle.read()
    if data[:4] != b"MDLX":
        raise ValueError("not an MDX file (missing MDLX magic)")
    chunks = read_chunks(data[4:])
    textures = read_textures(chunks)
    materials = read_materials(chunks)
    geosets = []
    for tag, body in chunks:
        if tag == "GEOS":
            geosets.extend(read_geosets_in(body))
    if not geosets:
        raise ValueError("no GEOS chunk")

    stem = os.path.splitext(os.path.basename(mdx_path))[0]
    lines = [
        f"# converted from {os.path.basename(mdx_path)}",
        f"mtllib {stem}.mtl",
        f"o {stem}",
    ]
    vertex_base = 1
    uv_base = 1
    material_entries: list[tuple[str, str]] = []

    for geoset_index, geoset in enumerate(geosets):
        layers = materials[geoset["material"]] if geoset["material"] < len(materials) else []
        texture_path = ""
        if layers:
            texture_id = layers[0]["texture"]
            if 0 <= texture_id < len(textures):
                texture_path = textures[texture_id].replace("\\", "/")
        material_name = f"{stem}_g{geoset_index}"
        # One object per model: separate `g` groups make some importers emit a mesh asset per geoset.
        if geoset_index == 0:
            lines.append(f"g {stem}")
        lines.append(f"usemtl {material_name}")
        material_entries.append((material_name, texture_path))

        vertex_count = len(geoset["vertices"]) // 3
        for index in range(vertex_count):
            x, y, z = geoset["vertices"][index * 3 : index * 3 + 3]
            # MDX is Z-up; OBJ is Y-up. Swap so the model stands upright after import.
            lines.append(f"v {x:.5f} {z:.5f} {y:.5f}")
        uv_values = geoset["uvs"]
        uv_count = len(uv_values) // 2
        for index in range(uv_count):
            u, v = uv_values[index * 2 : index * 2 + 2]
            lines.append(f"vt {u:.5f} {1.0 - v:.5f}")
        has_uvs = uv_count >= vertex_count
        for a, b, c in geoset["triangles"]:
            if max(a, b, c) >= vertex_count:
                continue
            # MDX winding is clockwise seen from outside; OBJ wants counter-clockwise.
            if has_uvs:
                lines.append(
                    f"f {a + vertex_base}/{a + uv_base} {c + vertex_base}/{c + uv_base} {b + vertex_base}/{b + uv_base}"
                )
            else:
                lines.append(f"f {a + vertex_base} {c + vertex_base} {b + vertex_base}")
        vertex_base += vertex_count
        uv_base += uv_count

    os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")

    mtl_path = os.path.splitext(out_path)[0] + ".mtl"
    mtl_lines = []
    for material_name, texture_path in material_entries:
        png = os.path.join(texture_dir, os.path.splitext(texture_path)[0] + ".png") if texture_path else ""
        mtl_lines.append(f"newmtl {material_name}")
        mtl_lines.append("Kd 0.800 0.800 0.800")
        if png and os.path.exists(png):
            relative = os.path.relpath(png, os.path.dirname(out_path) or ".").replace(os.sep, "/")
            mtl_lines.append(f"map_Kd {relative}")
        mtl_lines.append("")
    with open(mtl_path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(mtl_lines) + "\n")

    return sum(len(geoset["vertices"]) // 3 for geoset in geosets), sum(len(geoset["triangles"]) for geoset in geosets)


def main() -> int:
    parser = argparse.ArgumentParser(description="Convert MDX models to OBJ (bind pose, static).")
    parser.add_argument("inputs", nargs="+", help="MDX files or glob patterns")
    parser.add_argument("--out", default="", help="output directory (defaults to beside the source)")
    parser.add_argument("--textures", default="", help="directory holding converted PNG textures for the MTL")
    args = parser.parse_args()

    paths: list[str] = []
    for pattern in args.inputs:
        matches = glob.glob(pattern, recursive=True)
        paths.extend(matches or [pattern])

    failures = 0
    for path in sorted(set(paths)):
        if not path.lower().endswith(".mdx"):
            continue
        out_dir = args.out or os.path.dirname(path)
        out_path = os.path.join(out_dir, os.path.splitext(os.path.basename(path))[0] + ".obj")
        try:
            vertices, triangles = write_obj(path, out_path, args.textures or os.path.dirname(path))
            print(f"{os.path.basename(path)}: {vertices} verts, {triangles} tris -> {out_path}")
        except Exception as error:  # one broken model should not stop a batch
            print(f"{os.path.basename(path)}: FAILED {error}")
            failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
