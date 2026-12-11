"""Extract Warcraft III assets (MDX models, BLP textures) from the local MPQ archives.

The archives are read in patch order, so a patched file wins over the original. Textures are decoded to PNG: BLP1 with a
JPEG payload goes through Pillow, paletted BLPs are decoded by hand, and BLP2 DXT payloads through a small block decoder.
Nothing here writes into Content/ - the output is source material under ArtSource/War3.

Usage:
    python Tools/War3/extract_war3_assets.py --list <substring>
    python Tools/War3/extract_war3_assets.py --out ArtSource/War3 "Doodads/Terrain/AshenTree/AshenTree0.mdx"
"""

from __future__ import annotations

import argparse
import io
import os
import struct
import sys

import mpyq
import numpy as np
from PIL import Image

WAR3_ROOT = os.environ.get("WAR3_ROOT", r"C:/Warcraft3/Warcraft3")
# Patch order: later archives override earlier ones.
ARCHIVES = ["war3.mpq", "War3x.mpq", "War3Patch.mpq"]


def open_archives():
    archives = []
    for name in ARCHIVES:
        path = os.path.join(WAR3_ROOT, name)
        if os.path.exists(path):
            archives.append(mpyq.MPQArchive(path))
    if not archives:
        raise SystemExit(f"no MPQ archives found under {WAR3_ROOT}")
    return archives


def read_file(archives, internal: str) -> bytes | None:
    """Reads a file through the archive chain; the last archive that has it wins."""
    payload = None
    for archive in archives:
        try:
            data = archive.read_file(internal)
        except Exception:
            data = None
        if data:
            payload = data
    return payload


def list_entries(archives, needle: str) -> list[str]:
    found: dict[str, None] = {}
    for archive in archives:
        for raw in archive.files:
            name = raw.decode("utf-8", "ignore")
            if needle.lower() in name.lower():
                found[name] = None
    return sorted(found)


def _decode_paletted(payload: bytes, width: int, height: int, alpha_bits: int, offset: int) -> Image.Image:
    """BLP1/BLP2 paletted payload: 256 BGRA palette entries, then one index per pixel plus a separate alpha block."""
    palette = np.frombuffer(payload, dtype=np.uint8, count=256 * 4, offset=offset).reshape(256, 4)
    palette_rgb = palette[:, [2, 1, 0]]
    index_offset = offset + 256 * 4
    indices = np.frombuffer(payload, dtype=np.uint8, count=width * height, offset=index_offset).reshape(height, width)
    rgb = palette_rgb[indices]
    alpha = np.full((height, width), 255, dtype=np.uint8)
    if alpha_bits in (1, 4, 8):
        alpha_offset = index_offset + width * height
        if alpha_bits == 8:
            block = np.frombuffer(payload, dtype=np.uint8, count=width * height, offset=alpha_offset)
            alpha = block.reshape(height, width).copy()
        elif alpha_bits == 4:
            packed = np.frombuffer(payload, dtype=np.uint8, count=width * height // 2, offset=alpha_offset)
            unpacked = np.empty(packed.size * 2, dtype=np.uint8)
            unpacked[0::2] = (packed & 0x0F) * 17
            unpacked[1::2] = (packed >> 4) * 17
            alpha = unpacked.reshape(height, width).copy()
        else:
            packed = np.frombuffer(payload, dtype=np.uint8, count=(width * height + 7) // 8, offset=alpha_offset)
            bits = np.unpackbits(packed)[: width * height] * 255
            alpha = bits.reshape(height, width)
    rgba = np.dstack([rgb, alpha])
    return Image.fromarray(rgba, "RGBA")


def _dxt_color_block(block: np.ndarray, force_four_color: bool) -> np.ndarray:
    """BC1 colour block (8 bytes) -> 4x4 RGB, decoded exactly as the hardware does."""
    c0, c1 = struct.unpack("<HH", block[0:4].tobytes())
    bits = struct.unpack("<I", block[4:8].tobytes())[0]

    def unpack565(value: int) -> np.ndarray:
        r = (value >> 11) & 0x1F
        g = (value >> 5) & 0x3F
        b = value & 0x1F
        return np.array([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], dtype=np.float32)

    a = unpack565(c0)
    b = unpack565(c1)
    if c0 > c1 or force_four_color:
        colors = [a, b, (2 * a + b) / 3.0, (a + 2 * b) / 3.0]
    else:
        colors = [a, b, (a + b) / 2.0, np.zeros(3, dtype=np.float32)]
    out = np.zeros((16, 3), dtype=np.float32)
    for index in range(16):
        code = (bits >> (2 * index)) & 0x3
        out[index] = colors[code]
    return out.reshape(4, 4, 3)


def _decode_dxt(payload: bytes, width: int, height: int, four_cc: str) -> Image.Image:
    """BC1/BC2/BC3 payload -> RGBA image (BLP2 mip 0)."""
    block_bytes = 8 if four_cc == "DXT1" else 16
    blocks_x = (width + 3) // 4
    blocks_y = (height + 3) // 4
    rgb = np.zeros((blocks_y * 4, blocks_x * 4, 3), dtype=np.float32)
    alpha = np.full((blocks_y * 4, blocks_x * 4), 255, dtype=np.float32)
    offset = 0
    for by in range(blocks_y):
        for bx in range(blocks_x):
            block = np.frombuffer(payload, dtype=np.uint8, count=block_bytes, offset=offset)
            offset += block_bytes
            if four_cc == "DXT3":
                alphas = np.frombuffer(payload, dtype=np.uint64, count=1, offset=offset - block_bytes)
                nibbles = np.frombuffer(payload, dtype=np.uint8, count=8, offset=offset - block_bytes)
                values = np.empty(16, dtype=np.float32)
                for i, byte in enumerate(nibbles):
                    values[i * 2] = (byte & 0x0F) * 17
                    values[i * 2 + 1] = (byte >> 4) * 17
                alpha[by * 4 : by * 4 + 4, bx * 4 : bx * 4 + 4] = values.reshape(4, 4)
                colour = _dxt_color_block(block[8:16], True)
            elif four_cc == "DXT5":
                alphas = np.frombuffer(payload, dtype=np.uint8, count=8, offset=offset - block_bytes)
                a0, a1 = int(alphas[0]), int(alphas[1])
                table = [a0, a1]
                if a0 > a1:
                    table += [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
                else:
                    table += [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [0, 255]
                bits = int.from_bytes(alphas[2:8].tobytes(), "little")
                values = np.array([table[(bits >> (3 * i)) & 0x7] for i in range(16)], dtype=np.float32)
                alpha[by * 4 : by * 4 + 4, bx * 4 : bx * 4 + 4] = values.reshape(4, 4)
                colour = _dxt_color_block(block[8:16], True)
            else:
                colour = _dxt_color_block(block[0:8], False)
            rgb[by * 4 : by * 4 + 4, bx * 4 : bx * 4 + 4] = colour
    rgba = np.dstack([np.clip(rgb, 0, 255), alpha]).astype(np.uint8)[:height, :width]
    return Image.fromarray(rgba, "RGBA")


def blp_to_png(payload: bytes) -> Image.Image:
    magic = payload[:4]
    if magic == b"BLP1":
        content, alpha_bits, width, height = struct.unpack("<IIII", payload[4:20])
        if content == 0:
            # JPEG payload, prefixed by its own length.
            jpeg_size = struct.unpack("<I", payload[20:24])[0]
            jpeg = payload[24 : 24 + jpeg_size]
            return Image.open(io.BytesIO(jpeg)).convert("RGBA")
        return _decode_paletted(payload, width, height, alpha_bits, 20 + 4 * 256 - 4 * 256 + 0)
    if magic == b"BLP2":
        kind, compression, alpha_bits, alpha_type, has_mips = struct.unpack("<BBBB I", payload[4:12])
        width, height = struct.unpack("<II", payload[12:20])
        offsets = struct.unpack("<16I", payload[20:84])
        sizes = struct.unpack("<16I", payload[84:148])
        data = payload[offsets[0] : offsets[0] + sizes[0]]
        if kind == 0:
            return Image.open(io.BytesIO(data)).convert("RGBA")
        if kind == 1:
            return _decode_paletted(payload, width, height, alpha_bits, offsets[0])
        four_cc = {1: "DXT1", 2: "DXT3", 3: "DXT5"}.get(compression, "DXT1")
        return _decode_dxt(data, width, height, four_cc)
    raise ValueError(f"unknown texture magic {magic!r}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Extract Warcraft III assets from the local MPQs.")
    parser.add_argument("paths", nargs="*", help="internal archive paths, e.g. Doodads/Terrain/AshenTree/AshenTree0.mdx")
    parser.add_argument("--list", default="", help="list archive entries containing this substring")
    parser.add_argument("--out", default="ArtSource/War3", help="output directory")
    args = parser.parse_args()

    archives = open_archives()

    if args.list:
        for name in list_entries(archives, args.list):
            print(name)
        return 0

    if not args.paths:
        parser.error("nothing to extract: pass archive paths or --list")

    failures = 0
    for wanted in args.paths:
        internal = wanted.replace("/", "\\")
        payload = read_file(archives, internal)
        if not payload:
            print(f"missing: {wanted}")
            failures += 1
            continue
        target = os.path.join(args.out, *wanted.replace("\\", "/").split("/"))
        os.makedirs(os.path.dirname(target) or ".", exist_ok=True)
        lower = wanted.lower()
        if lower.endswith(".blp"):
            image = blp_to_png(payload)
            target = os.path.splitext(target)[0] + ".png"
            image.save(target)
            print(f"texture {wanted} -> {target} ({image.width}x{image.height})")
        else:
            with open(target, "wb") as handle:
                handle.write(payload)
            print(f"file    {wanted} -> {target} ({len(payload)} bytes)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
