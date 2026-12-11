"""Convert a Warcraft III MDL (text) model into an ASCII FBX with a skeleton and skinned animations.

Unreal has no glTF importer in this engine build, but it does import FBX natively, so MDL -> FBX ASCII 7.4 is the shortest
honest path from Retera's text export to a SkeletalMesh with animation clips.

What is preserved: the node hierarchy (bones), bind pose, per-vertex weights (MDX v800 has one bone per vertex, carried by
the geoset's matrix groups), UVs, triangles, and every animation track on the requested sequences. Keyframe tangents are
dropped and interpolation becomes linear - good enough to see a unit walk, not a bit-exact reproduction of the game.

Usage:
    python Tools/War3/mdl_to_gltf.py Saved/AIAgent/rms_out/grunt.mdl --out ArtSource/War3/fbx --clips walk "Stand - 1" "Attack - 1"
"""

from __future__ import annotations

import argparse
import math
import os
import re
import sys

TIME_TICKS_PER_SECOND = 46186158000


class Node:
    """A bone or helper node: MDL keeps the hierarchy in `ObjectId`/`Parent` and the rest pose in `PivotPoints`."""

    def __init__(self, name: str, object_id: int):
        self.name = name
        self.object_id = object_id
        self.parent: int | None = None
        self.translation: list[tuple[int, tuple[float, float, float]]] = []
        self.rotation: list[tuple[int, tuple[float, float, float, float]]] = []
        self.scaling: list[tuple[int, tuple[float, float, float]]] = []


class Geoset:
    def __init__(self) -> None:
        self.vertices: list[tuple[float, float, float]] = []
        self.uvs: list[tuple[float, float]] = []
        self.triangles: list[tuple[int, int, int]] = []
        self.groups: list[int] = []            # vertex -> matrix group index
        self.matrix_groups: list[list[int]] = []  # matrix group -> object ids (bones)
        self.material = 0


class Model:
    def __init__(self) -> None:
        self.nodes: dict[int, Node] = {}
        self.node_order: list[int] = []
        self.pivots: list[tuple[float, float, float]] = []
        self.geosets: list[Geoset] = []
        self.sequences: list[tuple[str, int, int]] = []
        self.textures: list[str] = []
        self.materials: list[int] = []  # material index -> texture index


TRACK_RE = re.compile(r"^\s*(Translation|Rotation|Scaling)\s+(\d+)\s*\{")
KEY_RE = re.compile(r"^\s*(-?\d+):\s*\{([^}]*)\}")
VEC_RE = re.compile(r"^\s*\{([^}]*)\}")


def _floats(text: str) -> list[float]:
    values = []
    for piece in text.replace(",", " ").replace("{", " ").replace("}", " ").split():
        try:
            values.append(float(piece))
        except ValueError:
            continue
    return values


def _collect(lines: list[str], start: int) -> tuple[list[str], int]:
    """Returns the body lines of the block that opens at `start` and the index just past its closing brace."""
    depth = 0
    body: list[str] = []
    index = start
    while index < len(lines):
        line = lines[index]
        opens = line.count("{")
        closes = line.count("}")
        if index > start or "{":
            pass
        depth += opens - closes
        if index != start:
            body.append(line)
        if depth <= 0 and (opens or closes):
            return body, index + 1
        index += 1
    return body, index


def _parse_track(lines: list[str]) -> list[tuple[int, tuple[float, ...]]]:
    keys: list[tuple[int, tuple[float, ...]]] = []
    for line in lines:
        match = KEY_RE.match(line)
        if not match:
            continue
        values = _floats(match.group(2))
        if len(values) in (3, 4):
            keys.append((int(match.group(1)), tuple(values)))
    return keys


def parse_mdl(text: str) -> Model:
    model = Model()
    lines = text.splitlines()
    index = 0
    while index < len(lines):
        line = lines[index]
        stripped = line.strip()

        bone_match = re.match(r'^\s*(?:Bone|Helper)\s+"([^"]*)"\s*\{', line)
        if bone_match:
            body, index = _collect(lines, index)
            node = Node(bone_match.group(1), -1)
            for offset, entry in enumerate(body):
                object_id = re.match(r"^\s*ObjectId\s+(-?\d+)", entry)
                if object_id:
                    node.object_id = int(object_id.group(1))
                parent = re.match(r"^\s*Parent\s+(-?\d+)", entry)
                if parent:
                    node.parent = int(parent.group(1))
                track = TRACK_RE.match(entry)
                if track:
                    track_body, _ = _collect(body, offset)
                    keys = _parse_track(track_body)
                    if track.group(1) == "Translation":
                        node.translation = keys
                    elif track.group(1) == "Rotation":
                        node.rotation = keys
                    else:
                        node.scaling = keys
            if node.object_id >= 0:
                model.nodes[node.object_id] = node
                model.node_order.append(node.object_id)
            continue

        if re.match(r"^\s*PivotPoints\s+\d+\s*\{", line):
            body, index = _collect(lines, index)
            for entry in body:
                values = _floats(entry)
                if len(values) == 3:
                    model.pivots.append((values[0], values[1], values[2]))
            continue

        if re.match(r"^\s*Geoset\s*\{", line):
            body, index = _collect(lines, index)
            geoset = Geoset()
            for offset, entry in enumerate(body):
                if re.match(r"^\s*Vertices\s+\d+\s*\{", entry):
                    inner, _ = _collect(body, offset)
                    for vertex_line in inner:
                        values = _floats(vertex_line)
                        if len(values) == 3:
                            geoset.vertices.append((values[0], values[1], values[2]))
                elif re.match(r"^\s*TVertices\s+\d+\s*\{", entry):
                    inner, _ = _collect(body, offset)
                    for uv_line in inner:
                        values = _floats(uv_line)
                        if len(values) == 2:
                            geoset.uvs.append((values[0], values[1]))
                elif re.match(r"^\s*Triangles\s*\{", entry) or re.match(r"^\s*TriangleIndices\s+\d+\s*\{", entry):
                    inner, _ = _collect(body, offset)
                    values: list[int] = []
                    for tri_line in inner:
                        for piece in tri_line.replace(",", " ").replace("{", " ").replace("}", " ").split():
                            try:
                                values.append(int(piece))
                            except ValueError:
                                continue
                    geoset.triangles = [
                        (values[i], values[i + 1], values[i + 2]) for i in range(0, len(values) - 2, 3)
                    ]
                elif re.match(r"^\s*Groups\s+\d+\s+\d+\s*\{", entry):
                    inner, _ = _collect(body, offset)
                    vertex_ids_started = False
                    for group_line in inner:
                        if group_line.strip().startswith("Matrices"):
                            ids = [int(piece) for piece in re.findall(r"-?\d+", group_line)]
                            geoset.matrix_groups.append(ids)
                        else:
                            for piece in re.findall(r"-?\d+", group_line):
                                geoset.groups.append(int(piece))
                elif re.match(r"(?i)^\s*MaterialID\s+(\d+)", entry):
                    geoset.material = int(re.match(r"(?i)^\s*MaterialID\s+(\d+)", entry).group(1))
            model.geosets.append(geoset)
            continue

        if re.match(r'^\s*Anim\s+"([^"]*)"\s*\{', line):
            name = re.match(r'^\s*Anim\s+"([^"]*)"\s*\{', line).group(1)
            body, index = _collect(lines, index)
            start = end = 0
            for entry in body:
                interval = re.match(r"^\s*Interval\s*\{\s*(-?\d+)\s*,\s*(-?\d+)\s*\}", entry)
                if interval:
                    start, end = int(interval.group(1)), int(interval.group(2))
            model.sequences.append((name, start, end))
            continue

        if re.match(r"^\s*Bitmap\s*\{", line):
            body, index = _collect(lines, index)
            for entry in body:
                image = re.match(r'^\s*Image\s+"([^"]*)"', entry)
                if image:
                    model.textures.append(image.group(1))
            continue

        if re.match(r"^\s*Material\s*\{", line):
            body, index = _collect(lines, index)
            texture_index = -1
            for entry in body:
                image = re.match(r'^\s*Image\s+"([^"]*)"', entry)
                if image:
                    path = image.group(1)
                    if path not in model.textures:
                        model.textures.append(path)
                    texture_index = model.textures.index(path)
            model.materials.append(texture_index)
            continue

        index += 1

    return model



def read_mdx_skinning(path: str) -> list[dict]:
    """Reads vertex -> bone groups straight from the MDX.

    Retera's MDL writer keeps the matrix groups but drops the per-vertex group list, so the text alone cannot say which
    vertex belongs to which bone. The binary still has it (`GNDX` per vertex, `MTGC` counts, `MTGS` bone ids), and both
    parsers agree on vertex order, so the two files are combined.
    """
    import struct

    data = open(path, 'rb').read()
    if data[:4] != b"MDLX":
        raise ValueError("not an MDX file")
    offset = 4
    geosets: list[dict] = []
    while offset + 8 <= len(data):
        tag = data[offset:offset + 4].decode("ascii", "ignore")
        size = struct.unpack_from("<I", data, offset + 4)[0]
        body = data[offset + 8:offset + 8 + size]
        offset += 8 + size
        if tag != "GEOS":
            continue
        # Walk the geoset sub-chunks; the size field there counts elements, not bytes.
        cursor = 4
        gndx: list[int] = []
        mtgc: list[int] = []
        mtgs: list[int] = []
        while cursor + 8 <= len(body):
            sub = body[cursor:cursor + 4].decode("ascii", "ignore")
            count = struct.unpack_from("<I", body, cursor + 4)[0]
            if sub == "VRTX":
                cursor += 8 + count * 12
            elif sub == "NRMS":
                cursor += 8 + count * 12
            elif sub in ("PTYP", "PCNT"):
                cursor += 8 + count * 4
            elif sub == "PVTX":
                cursor += 8 + count * 2
            elif sub == "GNDX":
                gndx = list(body[cursor + 8:cursor + 8 + count])
                cursor += 8 + count
            elif sub == "MTGC":
                mtgc = list(struct.unpack_from(f"<{count}I", body, cursor + 8))
                cursor += 8 + count * 4
            elif sub == "MTGS":
                mtgs = list(struct.unpack_from(f"<{count}H", body, cursor + 8))
                cursor += 8 + count * 2
            elif sub == "MATS":
                cursor += 12
            else:
                break
        geosets.append({"gndx": gndx, "mtgc": mtgc, "mtgs": mtgs})
    return geosets


def group_bones(skin: dict, group: int) -> list[int]:
    start = sum(skin["mtgc"][:group])
    count = skin["mtgc"][group] if group < len(skin["mtgc"]) else 0
    return skin["mtgs"][start:start + count]


def to_yup(vector: tuple[float, float, float]) -> tuple[float, float, float]:
    """MDL is Z-up, FBX here is Y-up: rotate -90 degrees about X."""
    return (vector[0], vector[2], -vector[1])


def quaternion_to_yup(quaternion: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    """Rotates a (x,y,z,w) quaternion by the same axis change, so bone rotations land in the FBX frame."""
    x, y, z, w = quaternion
    # q' = q * conj(r) where r = rotation from Z-up to Y-up (about X by -90).
    half = math.radians(-90.0) / 2.0
    rx, rw = math.sin(half), math.cos(half)
    # quaternion multiply (x,y,z,w)
    nx = w * rx + x * rw + y * 0 - z * 0
    ny = w * 0 - x * 0 + y * rw + z * rx
    nz = w * 0 + x * 0 - y * rx + z * rw
    nw = w * rw - x * rx - y * 0 - z * 0
    return (nx, ny, nz, nw)


def quaternion_to_euler(quaternion: tuple[float, float, float, float]) -> tuple[float, float, float]:
    """FBX curves carry Euler angles in degrees, so the quaternion has to be decomposed (ZYX order)."""
    x, y, z, w = quaternion
    t0 = 2.0 * (w * x + y * z)
    t1 = 1.0 - 2.0 * (x * x + y * y)
    roll = math.atan2(t0, t1)
    t2 = max(-1.0, min(1.0, 2.0 * (w * y - z * x)))
    pitch = math.asin(t2)
    t3 = 2.0 * (w * z + x * y)
    t4 = 1.0 - 2.0 * (y * y + z * z)
    yaw = math.atan2(t3, t4)
    return (math.degrees(roll), math.degrees(pitch), math.degrees(yaw))


class Fbx:
    def __init__(self) -> None:
        self.next_id = 100000
        self.objects: list[str] = []
        self.connections: list[str] = []

    def new_id(self) -> int:
        self.next_id += 1
        return self.next_id

    def object(self, text: str) -> None:
        self.objects.append(text)

    def connect(self, child: int, parent: int, kind: str = "OO", prop: str = "") -> None:
        if prop:
            self.connections.append(f'\tC: "{kind}",{child},{parent},"{prop}"')
        else:
            self.connections.append(f'\tC: "{kind}",{child},{parent}')


def write_fbx(model: Model, target: str, clips: list[str], skinning: list[dict] | None = None) -> tuple[int, int, int, int]:
    fbx = Fbx()
    bone_ids = sorted(model.nodes.keys())
    bone_fbx: dict[int, int] = {}
    for object_id in bone_ids:
        bone_fbx[object_id] = fbx.new_id()

    # Foreign keys: bones reference pivots by their object id, so the pivot list index equals the object id.
    def pivot(object_id: int) -> tuple[float, float, float]:
        return model.pivots[object_id] if object_id < len(model.pivots) else (0.0, 0.0, 0.0)

    def global_pivot(object_id: int) -> tuple[float, float, float]:
        return pivot(object_id)

    # --- bones as LimbNode models, with local translation from the pivot difference.
    for object_id in bone_ids:
        node = model.nodes[object_id]
        position = to_yup(global_pivot(object_id))
        if node.parent is not None and node.parent in bone_fbx:
            parent_position = to_yup(global_pivot(node.parent))
            local = (position[0] - parent_position[0], position[1] - parent_position[1], position[2] - parent_position[2])
        else:
            local = position
        fbx.object(
            f'\tModel: {bone_fbx[object_id]}, "Model::{node.name}", "LimbNode" {{\n'
            f"\t\tVersion: 232\n"
            f"\t\tProperties70:  {{\n"
            f'\t\t\tP: "Lcl Translation", "Lcl Translation", "", "A",{local[0]:.6f},{local[1]:.6f},{local[2]:.6f}\n'
            f'\t\t\tP: "Lcl Rotation", "Lcl Rotation", "", "A",0,0,0\n'
            f"\t\t}}\n"
            f"\t}}"
        )
    for object_id in bone_ids:
        node = model.nodes[object_id]
        parent = bone_fbx.get(node.parent, 0) if node.parent is not None else 0
        fbx.connect(bone_fbx[object_id], parent)

    # --- mesh: every geoset merged into one geometry, one material slot.
    positions: list[tuple[float, float, float]] = []
    uvs: list[tuple[float, float]] = []
    indices: list[int] = []
    joints: list[list[int]] = []
    weights: list[list[float]] = []
    for geoset_index, geoset in enumerate(model.geosets):
        base = len(positions)
        for vertex in geoset.vertices:
            positions.append(to_yup(vertex))
        for uv in geoset.uvs:
            uvs.append(uv)
        for corner_a, corner_b, corner_c in geoset.triangles:
            # MDX triangles are clockwise from outside; FBX wants counter-clockwise.
            indices.extend([base + corner_a, base + corner_c, base + corner_b])
        skin = skinning[geoset_index] if skinning and geoset_index < len(skinning) else None
        for vertex_index in range(len(geoset.vertices)):
            group = geoset.groups[vertex_index] if vertex_index < len(geoset.groups) else 0
            bone_members: list[int] = []
            if skin is not None and vertex_index < len(skin["gndx"]):
                group = skin["gndx"][vertex_index]
                bone_members = group_bones(skin, group)
            if not bone_members:
                bone_members = geoset.matrix_groups[group] if 0 <= group < len(geoset.matrix_groups) else []
            if not bone_members:
                bone_members = [bone_ids[0]] if bone_ids else [0]
            share = 1.0 / len(bone_members)
            joints.append([bone_fbx.get(bone, bone_fbx[bone_ids[0]]) for bone in bone_members])
            weights.append([share for _ in bone_members])

    geometry_id = fbx.new_id()
    vertex_lines = ",".join(f"{value:.4f}" for vertex in positions for value in vertex)
    index_lines = ",".join(str(-1 - value) if i % 3 == 2 else str(value) for i, value in enumerate(indices))
    uv_lines = ",".join(f"{value:.5f}" for uv in uvs for value in uv)
    fbx.object(
        f'\tGeometry: {geometry_id}, "Geometry::grunt", "Mesh" {{\n'
        f"\t\tVertices: *{len(positions) * 3} {{\n\t\t\ta: {vertex_lines}\n\t\t}}\n"
        f"\t\tPolygonVertexIndex: *{len(indices)} {{\n\t\t\ta: {index_lines}\n\t\t}}\n"
        f'\t\tLayerElementUV: 0 {{\n\t\t\tVersion: 101\n\t\t\tName: "UVChannel_1"\n'
        f'\t\t\tMappingInformationType: "ByPolygonVertex"\n\t\t\tReferenceInformationType: "IndexToDirect"\n'
        f"\t\t\tUV: *{len(uvs) * 2} {{\n\t\t\t\ta: {uv_lines}\n\t\t\t}}\n"
        f"\t\t\tUVIndex: *{len(indices)} {{\n\t\t\t\ta: {','.join(str(value) for value in indices)}\n\t\t\t}}\n\t\t}}\n"
        f'\t\tLayerElementMaterial: 0 {{\n\t\t\tVersion: 101\n\t\t\tName: ""\n'
        f'\t\t\tMappingInformationType: "AllSame"\n\t\t\tReferenceInformationType: "IndexToDirect"\n'
        f"\t\t\tMaterials: *1 {{\n\t\t\t\ta: 0\n\t\t\t}}\n\t\t}}\n"
        f"\t\tLayer: 0 {{\n\t\t\tVersion: 100\n\t\t\tLayerElement:  {{\n\t\t\t\tType: \"LayerElementUV\"\n\t\t\t\tTypedIndex: 0\n\t\t\t}}\n"
        f"\t\t\tLayerElement:  {{\n\t\t\t\tType: \"LayerElementMaterial\"\n\t\t\t\tTypedIndex: 0\n\t\t\t}}\n\t\t}}\n\t}}"
    )

    mesh_model_id = fbx.new_id()
    fbx.object(
        f'\tModel: {mesh_model_id}, "Model::grunt", "Mesh" {{\n'
        f"\t\tVersion: 232\n\t\tProperties70:  {{\n\t\t}}\n\t}}"
    )
    fbx.connect(geometry_id, mesh_model_id)
    root_bones = [bone_fbx[oid] for oid in bone_ids if model.nodes[oid].parent is None or model.nodes[oid].parent not in bone_fbx]
    fbx.connect(mesh_model_id, root_bones[0] if root_bones else 0)

    # --- skin clusters: transform is the inverse bind matrix, TransformLink the bind matrix (both translation only).
    skin_id = fbx.new_id()
    fbx.object(f'\tDeformer: {skin_id}, "Deformer::Skin", "Skin" {{\n\t\tVersion: 101\n\t\tLink_DeformAcuracy: 50\n\t}}')
    fbx.connect(skin_id, mesh_model_id)
    for object_id in bone_ids:
        cluster_id = fbx.new_id()
        members = [i for i, bone in enumerate(joints) if bone[0] == bone_fbx[object_id]]
        member_indices = ",".join(str(value) for value in members)
        member_weights = ",".join("1" for _ in members)
        position = to_yup(global_pivot(object_id))
        bind = (
            f"1,0,0,0,0,1,0,0,0,0,1,0,{position[0]:.4f},{position[1]:.4f},{position[2]:.4f},1"
        )
        inverse = (
            f"1,0,0,0,0,1,0,0,0,0,1,0,{-position[0]:.4f},{-position[1]:.4f},{-position[2]:.4f},1"
        )
        fbx.object(
            f'\tDeformer: {cluster_id}, "SubDeformer::Cluster_{model.nodes[object_id].name}", "Cluster" {{\n'
            f"\t\tVersion: 100\n"
            f"\t\tIndexes: *{len(members)} {{\n\t\t\ta: {member_indices}\n\t\t}}\n"
            f"\t\tWeights: *{len(members)} {{\n\t\t\ta: {member_weights}\n\t\t}}\n"
            f"\t\tTransform: *16 {{\n\t\t\ta: {inverse}\n\t\t}}\n"
            f"\t\tTransformLink: *16 {{\n\t\t\ta: {bind}\n\t\t}}\n\t}}"
        )
        fbx.connect(cluster_id, skin_id)
        fbx.connect(bone_fbx[object_id], cluster_id)

    # --- animation: one stack/layer per requested clip, curves for translation/rotation on the tracks that exist.
    clip_count = 0
    curve_node_count = 0
    curve_count = 0
    for clip_name in clips:
        sequence = next((entry for entry in model.sequences if entry[0] == clip_name), None)
        if sequence is None:
            print(f"  clip missing in model: {clip_name}")
            continue
        _, start, end = sequence
        stack_id = fbx.new_id()
        stop_ticks = int((end - start) / 1000.0 * TIME_TICKS_PER_SECOND)
        fbx.object(
            f'\tAnimationStack: {stack_id}, "AnimStack::{clip_name}", "" {{\n'
            f'\t\tProperties70:  {{\n'
            f'\t\t\tP: "LocalStart", "KTime", "Time", "",0\n'
            f'\t\t\tP: "LocalStop", "KTime", "Time", "",{stop_ticks}\n'
            f'\t\t\tP: "ReferenceStart", "KTime", "Time", "",0\n'
            f'\t\t\tP: "ReferenceStop", "KTime", "Time", "",{stop_ticks}\n'
            f'\t\t}}\n\t}}'
        )
        layer_id = fbx.new_id()
        fbx.object(f'\tAnimationLayer: {layer_id}, "AnimLayer::{clip_name}", "" {{\n\t\tProperties70:  {{\n\t\t}}\n\t}}')
        fbx.connect(layer_id, stack_id)
        fbx.connect(stack_id, 0)  # the stack has to hang off the scene root or the importer never looks at it
        for object_id in bone_ids:
            node = model.nodes[object_id]
            for label, keys, default in (
                ("Lcl Translation", node.translation, (0.0, 0.0, 0.0)),
                ("Lcl Rotation", node.rotation, (0.0, 0.0, 0.0, 1.0)),
                ("Lcl Scaling", node.scaling, (1.0, 1.0, 1.0)),
            ):
                sampled = [(time, value) for time, value in keys if start <= time <= end]
                if not sampled:
                    continue
                curve_node_id = fbx.new_id()
                curve_node_count += 1
                fbx.object(
                    f'\tAnimationCurveNode: {curve_node_id}, "AnimCurveNode::{node.name}_{label.replace(" ", "")}", "" {{\n'
                    f'\t\tProperties70:  {{\n'
                    f'\t\t\tP: "d|X", "Number", "", "A",0\n\t\t\tP: "d|Y", "Number", "", "A",0\n'
                    f'\t\t\tP: "d|Z", "Number", "", "A",0\n\t\t}}\n\t}}'
                )
                fbx.connect(curve_node_id, layer_id)
                fbx.connect(curve_node_id, bone_fbx[object_id], "OP", label)
                components = 3 if label == "Lcl Rotation" else len(default)
                for axis in range(components):
                    curve_id = fbx.new_id()
                    curve_count += 1
                    times = []
                    values = []
                    for time, value in sampled:
                        times.append(int((time - start) / 1000.0 * TIME_TICKS_PER_SECOND))
                        if label == "Lcl Rotation":
                            converted = quaternion_to_euler(quaternion_to_yup(value))
                        elif label == "Lcl Scaling":
                            converted = value
                        else:
                            converted = to_yup(value)
                        values.append(converted[axis])
                    fbx.object(
                        f'\tAnimationCurve: {curve_id}, "AnimCurve::{label}_{"XYZ"[axis]}", "" {{\n'
                        f"\t\tDefault: 0\n"
                        f"\t\tKeyVer: 4009\n"
                        f"\t\tKeyTime: *{len(times)} {{\n\t\t\ta: {','.join(str(value) for value in times)}\n\t\t}}\n"
                        f"\t\tKeyValueFloat: *{len(values)} {{\n\t\t\ta: {','.join(f'{value:.6f}' for value in values)}\n\t\t}}\n"
                        f"\t\tKeyAttrFlags: *1 {{\n\t\t\ta: 24840\n\t\t}}\n"
                        f"\t\tKeyAttrDataFloat: *4 {{\n\t\t\ta: 0,0,0,0\n\t\t}}\n"
                        f"\t\tKeyAttrRefCount: *1 {{\n\t\t\ta: {len(times)}\n\t\t}}\n\t}}"
                    )
                    fbx.connect(curve_id, curve_node_id)
                    fbx.connect(curve_id, curve_node_id, "OP", "d|" + "XYZ"[axis])
            # end tracks
        clip_count += 1
    # end clips

    definitions_types = {
        "GlobalSettings": 1,
        "Model": len(bone_ids) + 1,
        "Geometry": 1,
        "Deformer": 1 + len(bone_ids),
        "AnimationStack": clip_count,
        "AnimationLayer": clip_count,
        "AnimationCurveNode": curve_node_count,
        "AnimationCurve": curve_count,
    }
    body = []
    body.append("; FBX 7.4.0 project file")
    body.append("FBXHeaderExtension:  {")
    body.append("\tFBXHeaderVersion: 1003")
    body.append("\tFBXVersion: 7400")
    body.append("}")
    body.append("GlobalSettings:  {")
    body.append("\tVersion: 1000")
    body.append("\tProperties70:  {")
    body.append('\t\tP: "UpAxis", "int", "Integer", "",1')
    body.append('\t\tP: "UpAxisSign", "int", "Integer", "",1')
    body.append('\t\tP: "FrontAxis", "int", "Integer", "",2')
    body.append('\t\tP: "FrontAxisSign", "int", "Integer", "",1')
    body.append('\t\tP: "CoordAxis", "int", "Integer", "",0')
    body.append('\t\tP: "CoordAxisSign", "int", "Integer", "",1')
    body.append('\t\tP: "UnitScaleFactor", "double", "Number", "",1')
    body.append("\t}")
    body.append("}")
    body.append("Definitions:  {")
    body.append("\tVersion: 100")
    body.append(f"\tCount: {sum(definitions_types.values())}")
    for name, count in definitions_types.items():
        body.append(f'\tObjectType: "{name}" {{\n\t\tCount: {count}\n\t}}')
    body.append("}")
    body.append("Objects:  {")
    body.extend(fbx.objects)
    body.append("}")
    body.append("Connections:  {")
    body.extend(fbx.connections)
    body.append("}")
    body.append("Takes:  {")
    takes = [clip for clip in clips if any(entry[0] == clip for entry in model.sequences)]
    body.append('\tCurrent: "' + (takes[0] if takes else "") + '"')
    for clip in takes:
        sequence = next(entry for entry in model.sequences if entry[0] == clip)
        stop_ticks = int((sequence[2] - sequence[1]) / 1000.0 * TIME_TICKS_PER_SECOND)
        body.append('\tTake: "' + clip + '" {')
        body.append('\t\tFileName: "' + clip + '.tak"')
        body.append("\t\tLocalTime: 0," + str(stop_ticks))
        body.append("\t\tReferenceTime: 0," + str(stop_ticks))
        body.append("\t}")
    body.append("}")

    os.makedirs(os.path.dirname(target) or ".", exist_ok=True)
    with open(target, "w", encoding="utf-8") as handle:
        handle.write("\n".join(body) + "\n")
    return len(positions), len(indices) // 3, len(bone_ids), clip_count


def main() -> int:
    parser = argparse.ArgumentParser(description="MDL (Warcraft III) -> ASCII FBX with skeleton and animations.")
    parser.add_argument("mdl", help="MDL text file exported by the Retera bridge")
    parser.add_argument("--out", default="ArtSource/War3/fbx", help="output directory")
    parser.add_argument("--clips", nargs="*", default=["walk", "Stand - 1", "Attack - 1"], help="sequence names to bake")
    parser.add_argument("--mdx", default="", help="matching MDX file, supplies per-vertex bone groups the MDL drops")
    args = parser.parse_args()

    with open(args.mdl, "r", encoding="utf-8", errors="ignore") as handle:
        model = parse_mdl(handle.read())
    if not model.geosets:
        print("no geosets parsed")
        return 1
    stem = os.path.splitext(os.path.basename(args.mdl))[0]
    target = os.path.join(args.out, stem + ".fbx")
    skinning = read_mdx_skinning(args.mdx) if args.mdx else None
    vertices, triangles, bones, clips = write_fbx(model, target, args.clips, skinning)
    print(f"{stem}: {vertices} verts, {triangles} tris, {bones} bones, {clips} clips -> {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
