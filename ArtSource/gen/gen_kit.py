"""Generate the low-poly Warcraft-III-Reforged-flavoured art kit.

Every asset is written to ArtSource/Kit/ as OBJ + MTL, multi-material, flat
shaded, Z-up, 1 unit == 1 uu, origin at the centre of the bottom face, so it
lands straight into the level with no vertex massaging.

Run:  python ArtSource/gen/gen_kit.py
Then import the whole folder with uw.agent.asset-import-ops.
"""

from __future__ import annotations

import math
import os
import sys

import numpy as np

import kitlib
from kitlib import Builder, blob, cylinder, pyramid, quad, rock

OUT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Kit"))
D = math.radians


# --------------------------------------------------------------------------- #
# Primitives local to the kit
# --------------------------------------------------------------------------- #

def box(w: float, d: float, h: float):
    """Axis-aligned box, centred in XY, sitting on z = 0."""
    hw, hd = w * 0.5, d * 0.5
    verts = np.asarray([
        (-hw, -hd, 0.0), (hw, -hd, 0.0), (hw, hd, 0.0), (-hw, hd, 0.0),
        (-hw, -hd, h), (hw, -hd, h), (hw, hd, h), (-hw, hd, h),
    ], dtype=np.float64)
    faces = [
        [0, 3, 2, 1], [4, 5, 6, 7],
        [0, 1, 5, 4], [1, 2, 6, 5], [2, 3, 7, 6], [3, 0, 4, 7],
    ]
    return verts, faces


def cone(r: float, h: float, segments: int = 12):
    return cylinder(r, 0.0, h, segments)


def slab(w: float, d: float, h: float):
    return box(w, d, h)


def tapered(w0: float, d0: float, w1: float, d1: float, h: float):
    """Frustum sitting on z = 0: w0 x d0 at the bottom, w1 x d1 on top."""
    hw0, hd0, hw1, hd1 = w0 * 0.5, d0 * 0.5, w1 * 0.5, d1 * 0.5
    verts = np.asarray([
        (-hw0, -hd0, 0.0), (hw0, -hd0, 0.0), (hw0, hd0, 0.0), (-hw0, hd0, 0.0),
        (-hw1, -hd1, h), (hw1, -hd1, h), (hw1, hd1, h), (-hw1, hd1, h),
    ], dtype=np.float64)
    faces = [[0, 3, 2, 1], [4, 5, 6, 7],
             [0, 1, 5, 4], [1, 2, 6, 5], [2, 3, 7, 6], [3, 0, 4, 7]]
    return verts, faces


def two_sided(b: Builder, prim, mat: str, offset, **kw) -> None:
    """Emit a flat primitive twice, back to back, so it survives backface culling."""
    b.add(prim, mat, offset=offset, **kw)
    mirror = dict(kw)
    mirror["scale"] = (-kw.get("scale", (1.0, 1.0, 1.0))[0],
                        kw.get("scale", (1.0, 1.0, 1.0))[1],
                        kw.get("scale", (1.0, 1.0, 1.0))[2])
    b.add(prim, mat, offset=(offset[0], offset[1] + 0.7, offset[2]), **mirror)


def save(b: Builder, name: str) -> None:
    b.seat()
    b.center_xy()
    path = os.path.join(OUT, f"{name}.obj")
    b.write(path, name)
    print(b.report(path))


# --------------------------------------------------------------------------- #
# Ground tiles.  SM_Ground_Plain is scaled 20x10 by the level, so its UVs are
# authored dense (uv_tile=5) to keep one texture repeat per ~100 uu on screen.
# --------------------------------------------------------------------------- #

def ground_plain() -> None:
    b = Builder(uv_tile=5.0)
    b.add(slab(100, 100, 4), "grass")
    save(b, "SM_Ground_Plain")


def tile_cobble() -> None:
    b = Builder(uv_tile=100.0)
    b.add(slab(100, 100, 6), "cobble")
    # A few raised stones break the silhouette at grazing angles.
    for i, (x, y) in enumerate([(-30, 26), (18, -32), (34, 30), (-24, -20)]):
        b.add(box(22 + i * 2, 18 + i, 7), "stone", offset=(x, y, 6), rot_z=D(10 * i))
    save(b, "SM_Tile_Cobble")


def tile_dirt() -> None:
    b = Builder(uv_tile=100.0)
    b.add(slab(100, 100, 6), "dirt")
    for i, (x, y) in enumerate([(-26, 22), (28, -18), (6, 34)]):
        b.add(rock(16 + i * 3, 9, seed=40 + i, noise=0.14, segments=8, rings=3),
              "stone_dark", offset=(x, y, 4))
    save(b, "SM_Tile_Dirt")


def tile_grass() -> None:
    b = Builder(uv_tile=100.0)
    b.add(slab(100, 100, 6), "grass")
    tufts = [(-34, -28, 1.0), (12, -34, 0.8), (38, 12, 1.1), (-18, 24, 0.9), (26, 38, 0.7)]
    for i, (x, y, s) in enumerate(tufts):
        for k in range(4):
            a = D(90 * k + 20 * i)
            b.add(cone(5.0 * s, 17.0 * s, 5), "grass_dark",
                  offset=(x + 3 * math.cos(a), y + 3 * math.sin(a), 6))
    save(b, "SM_Tile_Grass")


# --------------------------------------------------------------------------- #
# Props
# --------------------------------------------------------------------------- #

def prop_barrel() -> None:
    b = Builder()
    b.add(cylinder(29, 26, 58, 12), "wood")
    b.add(cylinder(30.5, 30.5, 6, 12), "metal", offset=(0, 0, 12))
    b.add(cylinder(29.5, 29.5, 6, 12), "metal", offset=(0, 0, 40))
    b.add(cylinder(26, 26, 5, 12), "wood_dark", offset=(0, 0, 58))
    save(b, "SM_Prop_Barrel")


def prop_crate() -> None:
    b = Builder()
    b.add(box(62, 62, 60), "wood")
    b.add(box(66, 66, 8), "wood_dark", offset=(0, 0, 0))
    b.add(box(66, 66, 8), "wood_dark", offset=(0, 0, 55))
    # Cross slats on the two visible faces.
    for sign in (1, -1):
        b.add(box(4, 58, 46), "wood_dark", offset=(sign * 31, 0, 9), rot_z=D(0))
    b.add(box(58, 4, 46), "wood_dark", offset=(0, 31, 9))
    b.add(box(58, 4, 46), "wood_dark", offset=(0, -31, 9))
    save(b, "SM_Prop_Crate")


def prop_torch() -> None:
    b = Builder()
    # Chunky brazier: this prop carries the scene's practical lights, so it has
    # to read as a light source at the strategy camera distance.
    b.add(box(28, 28, 14), "stone_dark")
    b.add(cylinder(12, 9, 126, 8), "wood_dark", offset=(0, 0, 14))
    b.add(cylinder(20, 20, 12, 10), "metal", offset=(0, 0, 138))
    b.add(cylinder(17, 30, 26, 10), "metal", offset=(0, 0, 150))
    b.add(pyramid(42, 42, 48), "fire", offset=(0, 0, 176), rot_z=D(45))
    save(b, "SM_Prop_Torch")


def prop_rock() -> None:
    b = Builder()
    b.add(rock(46, 60, seed=11, noise=0.24), "stone_dark")
    b.add(rock(28, 40, seed=12, noise=0.26), "stone", offset=(38, 16, 0))
    b.add(rock(21, 30, seed=13, noise=0.28), "stone_dark", offset=(-34, -22, 0))
    b.add(rock(14, 18, seed=14, noise=0.3), "moss_stone", offset=(10, -38, 0))
    save(b, "SM_Prop_Rock")


def prop_broken_pillar() -> None:
    b = Builder()
    # Small footing so the ruin does not dominate the prop cluster.
    b.add(box(62, 62, 16), "stone_dark")
    b.add(box(52, 52, 10), "stone", offset=(0, 0, 16))
    b.add(cylinder(21, 19, 146, 10), "stone", offset=(0, 0, 26))
    b.add(cylinder(19, 14, 16, 10), "moss_stone", offset=(0, 0, 170))
    # Toppled upper drum, resting on the ground beside the stump.
    b.add(cylinder(18, 18, 58, 10), "stone", offset=(46, 16, 18), rot_y=D(90))
    b.add(rock(15, 20, seed=21, noise=0.3), "moss_stone", offset=(-44, 24, 0))
    save(b, "SM_Prop_BrokenPillar")


def prop_fence() -> None:
    b = Builder()
    for sign in (-1, 1):
        b.add(box(13, 13, 104), "wood_dark", offset=(sign * 100, 0, 0))
        b.add(pyramid(17, 17, 12), "wood_dark", offset=(sign * 100, 0, 104), rot_z=D(45))
    for z, h in ((34, 11), (64, 11), (90, 9)):
        b.add(box(206, 9, h), "wood", offset=(0, 0, z), rot_x=D(1.2))
    save(b, "SM_Prop_Fence")


def prop_banner() -> None:
    b = Builder()
    b.add(cylinder(6, 4, 210, 8), "wood_dark")
    b.add(cylinder(9, 9, 8, 8), "gold", offset=(0, 0, 204))
    b.add(pyramid(16, 16, 16), "gold", offset=(0, 0, 212), rot_z=D(45))
    b.add(quad(78, 96), "cloth_blue", offset=(0, 0, 96))
    b.add(quad(78, 96), "cloth_blue", offset=(0.8, 0, 96), scale=(-1, 1, 1))
    b.add(box(86, 8, 8), "wood", offset=(0, 0, 192))
    save(b, "SM_Prop_Banner")


def prop_wagon() -> None:
    b = Builder()
    # Open flat-bed cart: the plank bed stays visible, the wheels sit outside the
    # side rails instead of being buried under a lid.
    b.add(box(150, 78, 12), "wood", offset=(0, 0, 24))
    for sy in (-1, 1):
        b.add(box(150, 10, 34), "wood_dark", offset=(0, sy * 39, 26))
    for sx in (-1, 1):
        b.add(box(10, 78, 34), "wood_dark", offset=(sx * 70, 0, 26))
    b.add(box(150, 12, 10), "wood_dark", offset=(0, 0, 12))
    for sx in (-1, 1):
        for sy in (-1, 1):
            b.add(cylinder(30, 30, 8, 12), "wood_dark",
                  offset=(sx * 84, sy * 40, 30), rot_x=D(90))
            b.add(cylinder(30, 30, 4, 12), "metal",
                  offset=(sx * 88, sy * 40, 30), rot_x=D(90))
    save(b, "SM_Prop_Wagon")


# --------------------------------------------------------------------------- #
# Vegetation
# --------------------------------------------------------------------------- #

def tree_pine() -> None:
    b = Builder()
    b.add(cylinder(12, 9, 96, 8), "wood_dark")
    b.add(cone(56, 96, 9), "grass_dark", offset=(0, 0, 64))
    b.add(cone(43, 84, 9), "grass_dark", offset=(0, 0, 128), rot_z=D(20))
    b.add(cone(29, 72, 9), "grass_dark", offset=(0, 0, 188), rot_z=D(40))
    save(b, "SM_Tree_Pine")


def tree_round() -> None:
    b = Builder()
    b.add(cylinder(13, 10, 116, 8), "wood_dark")
    b.add(blob(64, seed=31, noise=0.18, squash=0.82), "grass", offset=(0, 0, 170))
    b.add(blob(40, seed=32, noise=0.2, squash=0.9), "grass_dark", offset=(34, 18, 200))
    b.add(blob(34, seed=33, noise=0.2, squash=0.9), "grass_dark", offset=(-30, -14, 186))
    save(b, "SM_Tree_Round")


def tree_dead() -> None:
    b = Builder()
    b.add(cylinder(14, 8, 140, 7), "wood_dark")
    b.add(cylinder(7, 3, 70, 6), "wood_dark", offset=(0, 0, 120), rot_y=D(38))
    b.add(cylinder(6, 3, 62, 6), "wood_dark", offset=(0, 0, 96), rot_y=D(-44), rot_z=D(90))
    b.add(cylinder(5, 2, 44, 6), "wood_dark", offset=(0, 0, 134), rot_x=D(36))
    save(b, "SM_Tree_Dead")


def bush() -> None:
    b = Builder()
    b.add(blob(34, seed=51, noise=0.2, squash=0.8), "grass_dark")
    b.add(blob(24, seed=52, noise=0.22, squash=0.9), "grass", offset=(26, 14, 8))
    b.add(blob(19, seed=53, noise=0.24, squash=0.95), "grass_dark", offset=(-22, -12, 6))
    save(b, "SM_Bush")


# --------------------------------------------------------------------------- #
# Structures
# --------------------------------------------------------------------------- #

def wall_stone() -> None:
    b = Builder()
    b.add(box(212, 74, 18), "stone_dark")
    b.add(box(200, 60, 142), "stone", offset=(0, 0, 18))
    for i in range(5):
        x = -80 + i * 40
        b.add(box(26, 66, 26), "stone_dark", offset=(x, 0, 160))
    b.add(box(200, 16, 8), "moss_stone", offset=(0, 0, 160))
    save(b, "SM_Wall_Stone")


def tower_arrow() -> None:
    b = Builder()
    # Slim silhouette: a squat tower reads as a lump next to the town hall.
    b.add(box(150, 150, 34), "stone_dark")
    b.add(tapered(140, 140, 108, 108, 340), "stone", offset=(0, 0, 34))
    b.add(cylinder(120, 120, 14, 12), "stone_dark", offset=(0, 0, 368))
    b.add(cylinder(96, 96, 18, 12), "wood", offset=(0, 0, 382))
    for k in range(8):
        a = D(45 * k)
        b.add(box(20, 20, 34), "stone",
              offset=(84 * math.cos(a), 84 * math.sin(a), 400))
    b.add(cone(104, 120, 12), "cloth_blue", offset=(0, 0, 400))
    b.add(box(40, 16, 68), "wood_dark", offset=(0, -74, 34))
    b.add(cylinder(9, 9, 10, 8), "gold", offset=(0, 0, 518))
    save(b, "SM_Tower_Arrow")


def building_town_hall() -> None:
    b = Builder()
    b.add(box(340, 244, 26), "stone_dark")
    b.add(box(306, 214, 168), "wood", offset=(0, 0, 26))
    b.add(box(310, 218, 16), "wood_dark", offset=(0, 0, 26))
    # Plaster-ish upper band.
    b.add(box(312, 220, 44), "stone", offset=(0, 0, 150))
    b.add(pyramid(372, 268, 150, overhang=0), "cloth_red", offset=(0, 0, 194))
    b.add(box(380, 276, 12), "wood_dark", offset=(0, 0, 194))
    # Door + windows.
    b.add(box(74, 16, 104), "wood_dark", offset=(0, -110, 26))
    b.add(pyramid(96, 22, 26), "wood_dark", offset=(0, -110, 130))
    for sx in (-1, 1):
        b.add(box(34, 14, 40), "gold", offset=(sx * 96, -110, 60))
        b.add(box(34, 14, 40), "gold", offset=(sx * 96, 110, 60))
    # Flanking turrets.
    for sx in (-1, 1):
        b.add(cylinder(46, 42, 250, 10), "stone", offset=(sx * 168, 0, 26))
        b.add(cylinder(52, 52, 14, 10), "stone_dark", offset=(sx * 168, 0, 262))
        b.add(cone(60, 78, 10), "cloth_red", offset=(sx * 168, 0, 276))
        b.add(cylinder(5, 3, 40, 6), "gold", offset=(sx * 168, 0, 350))
    save(b, "SM_Building_TownHall")


# --------------------------------------------------------------------------- #
# Units (about 170-185 uu tall, feet on z = 0)
# --------------------------------------------------------------------------- #

def _humanoid(b: Builder, *, plate: str, inner: str, cloth: str, skin: str,
              boot: str, trim: str, seed: int = 61,
              bulk: float = 1.0, helm: bool = True, tabard: bool = True) -> None:
    """Layered humanoid, front facing -Y, crown of the helm at about z = 200.

    The silhouette is stacked in real anatomical layers (boot / greave / knee /
    thigh / skirt / belt / torso / breastplate / pauldron / neck / head / helm)
    so the outline reads at RTS camera distance instead of being one trunk box.
    """
    k = bulk
    # --- legs ------------------------------------------------------------- #
    for sx in (-1, 1):
        b.add(box(27 * k, 34 * k, 18), boot, offset=(sx * 16, -5, 0))
        b.add(tapered(19 * k, 22 * k, 17 * k, 20 * k, 36), plate, offset=(sx * 16, 0, 16))
        b.add(box(22 * k, 24 * k, 9), plate, offset=(sx * 16, 0, 50))
        b.add(tapered(23 * k, 27 * k, 19 * k, 22 * k, 32), plate, offset=(sx * 16, 0, 57))
    # --- pelvis / waist ---------------------------------------------------- #
    b.add(tapered(56 * k, 34 * k, 52 * k, 32 * k, 18), cloth, offset=(0, 0, 86))
    if tabard:
        # Outer cloth hanging from the belt over the thighs.
        b.add(tapered(64 * k, 42 * k, 54 * k, 34 * k, 28), cloth, offset=(0, 0, 74))
    b.add(box(52 * k, 33 * k, 11), trim, offset=(0, 0, 100))
    # --- torso ------------------------------------------------------------- #
    b.add(tapered(50 * k, 30 * k, 64 * k, 37 * k, 52), inner, offset=(0, 0, 106))
    b.add(tapered(54 * k, 34 * k, 66 * k, 39 * k, 26), plate, offset=(0, 0, 130))
    b.add(box(16, 7, 14), trim, offset=(0, -19 * k, 128))
    # --- arms -------------------------------------------------------------- #
    for sx in (-1, 1):
        ax = sx * 36 * k
        b.add(tapered(19 * k, 20 * k, 16 * k, 17 * k, 30), inner, offset=(ax, 0, 120))
        b.add(tapered(17 * k, 18 * k, 15 * k, 16 * k, 24), plate, offset=(ax, 0, 98))
        b.add(box(17 * k, 19 * k, 12), skin, offset=(ax, 0, 88))
        b.add(blob(23 * k, seed=seed + sx, noise=0.10, squash=0.62), plate, offset=(ax, 0, 146))
        b.add(pyramid(20 * k, 20 * k, 14), plate, offset=(ax, 0, 158), rot_z=D(45))
    # --- head -------------------------------------------------------------- #
    b.add(tapered(20 * k, 22 * k, 18 * k, 20 * k, 16), skin, offset=(0, 0, 154))
    b.add(tapered(25 * k, 27 * k, 23 * k, 25 * k, 26), skin, offset=(0, -1, 168))
    b.add(box(24 * k, 4, 9), "wood_dark", offset=(0, -13 * k, 175))
    if helm:
        b.add(tapered(32 * k, 34 * k, 28 * k, 30 * k, 8), plate, offset=(0, 0, 184))
        b.add(tapered(29 * k, 31 * k, 25 * k, 27 * k, 16), plate, offset=(0, 0, 186))
        b.add(box(7, 10, 22), plate, offset=(0, -14 * k, 177))


def unit_footman() -> None:
    b = Builder()
    _humanoid(b, plate="metal", inner="leather", cloth="cloth_blue", skin="skin",
              boot="wood_dark", trim="gold", seed=61)
    # Round shield on the left arm, face turned to the front (-Y).
    b.add(cylinder(27, 27, 9, 12), "wood_dark", offset=(-40, -4, 104), rot_x=D(90))
    b.add(cylinder(29, 29, 5, 12), "metal", offset=(-40, -9, 104), rot_x=D(90))
    b.add(cylinder(11, 11, 8, 8), "gold", offset=(-40, -13, 104), rot_x=D(90))
    # Broadsword carried beside the arm, held clear of the shoulder plate so
    # the blade still reads against the body silhouette.
    b.add(box(10, 13, 30), "leather", offset=(56, -14, 70))
    b.add(box(32, 10, 10), "gold", offset=(56, -14, 90))
    b.add(tapered(20, 6, 8, 3, 100), "metal", offset=(56, -14, 100))
    save(b, "SM_Unit_Footman")


def unit_grunt() -> None:
    b = Builder()
    _humanoid(b, plate="wood_dark", inner="leather", cloth="cloth_red",
              skin="skin_green", boot="leather", trim="bone", seed=67, bulk=1.1,
              helm=False, tabard=False)
    # Bone spurs on the pauldrons and tusks jutting from the jaw.
    for sx in (-1, 1):
        b.add(pyramid(20, 20, 30), "bone", offset=(sx * 38, -2, 154), rot_z=D(sx * 18))
        b.add(cone(5, 18, 6), "bone", offset=(sx * 10, -16, 172), rot_x=D(196))
    # Two-handed axe: socket block plus a wedge blade pointing away from the
    # body, with a short poll on the back so the head never reads as a cone.
    b.add(cylinder(8, 7, 160, 8), "wood", offset=(56, -12, 18))
    b.add(box(22, 16, 30), "metal", offset=(66, -12, 148))
    b.add(pyramid(44, 16, 26), "metal", offset=(66, -12, 148), rot_y=D(90))
    b.add(box(14, 14, 14), "metal", offset=(44, -12, 148))
    save(b, "SM_Unit_Grunt")


def unit_knight() -> None:
    b = Builder()
    _humanoid(b, plate="metal", inner="metal", cloth="cloth_blue", skin="skin",
              boot="metal", trim="gold", seed=71, bulk=1.06)
    # Cape hanging from the shoulders down the back (+Y).
    two_sided(b, quad(54, 90), "cloth_blue", offset=(0, 15, 50), rot_x=D(-4))
    # Helm crest.
    b.add(pyramid(10, 40, 22), "cloth_red", offset=(0, -2, 202), rot_z=D(90))
    # Greatsword carried beside the arm, blade upright and clear of the pauldron.
    b.add(box(11, 14, 30), "leather", offset=(58, -14, 70))
    b.add(box(38, 11, 12), "gold", offset=(58, -14, 90))
    b.add(tapered(22, 7, 9, 4, 110), "metal", offset=(58, -14, 100))
    save(b, "SM_Unit_Knight")


# --------------------------------------------------------------------------- #
# Buildings / objective markers
# --------------------------------------------------------------------------- #

def objective_base() -> None:
    b = Builder()
    b.add(box(220, 220, 18), "stone_dark")
    b.add(box(190, 190, 26), "stone", offset=(0, 0, 18))
    for k in range(4):
        a = D(90 * k + 45)
        b.add(cylinder(15, 13, 96, 8), "stone", offset=(78 * math.cos(a), 78 * math.sin(a), 44))
        b.add(cylinder(19, 19, 10, 8), "gold", offset=(78 * math.cos(a), 78 * math.sin(a), 140))
    b.add(cylinder(46, 38, 40, 10), "gold", offset=(0, 0, 44))
    b.add(blob(30, seed=71, noise=0.1, squash=0.9), "fire", offset=(0, 0, 108))
    save(b, "SM_Objective_Base")


def objective_goal() -> None:
    b = Builder()
    b.add(box(200, 200, 16), "stone_dark")
    b.add(cylinder(76, 68, 30, 12), "stone", offset=(0, 0, 16))
    b.add(cylinder(60, 50, 150, 12), "cloth_blue", offset=(0, 0, 46))
    b.add(cylinder(66, 66, 12, 12), "gold", offset=(0, 0, 46))
    b.add(cylinder(56, 56, 10, 12), "gold", offset=(0, 0, 186))
    b.add(cone(68, 86, 12), "gold", offset=(0, 0, 196))
    for k in range(4):
        a = D(90 * k + 45)
        b.add(box(14, 14, 92), "wood_dark", offset=(88 * math.cos(a), 88 * math.sin(a), 16))
    save(b, "SM_Objective_Goal")


def lane_marker() -> None:
    b = Builder()
    b.add(cylinder(34, 30, 10, 8), "stone_dark")
    b.add(box(11, 11, 74), "wood_dark", offset=(0, 0, 10))
    b.add(cone(15, 26, 8), "gold", offset=(0, 0, 84))
    save(b, "SM_Lane_Marker")


# --------------------------------------------------------------------------- #

ASSETS = [
    ground_plain, tile_cobble, tile_dirt, tile_grass,
    prop_barrel, prop_crate, prop_torch, prop_rock, prop_broken_pillar,
    prop_fence, prop_banner, prop_wagon,
    tree_pine, tree_round, tree_dead, bush,
    wall_stone, tower_arrow, building_town_hall,
    unit_footman, unit_grunt, unit_knight,
    objective_base, objective_goal, lane_marker,
]


def main() -> int:
    os.makedirs(OUT, exist_ok=True)
    for fn in ASSETS:
        try:
            fn()
        except Exception as exc:  # noqa: BLE001 - report and keep going
            print(f"FAILED {fn.__name__}: {exc!r}")
            raise
    print(f"kit written: {len(ASSETS)} meshes -> {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
