"""Headless local GLB -> centimeter FBX; preserves UVs/materials and original PNGs."""
import bpy
import json
import hashlib
import struct
from pathlib import Path
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "Saved/OrcCitadel/Export_Local_20261207"
REPORT = json.loads((OUT / "offline-export-report.json").read_text(encoding="utf-8"))
NAMES = {113003: "OrcGreatHall", 113091: "OrcTower"}
manifest = {"units": "centimeters", "scale_policy": "GLB imported in meter scene then vertices multiplied by 100 once; export scene scale_length=0.01; FBX global_scale=1, FBX_SCALE_UNITS", "pivot": "full geometric bounds XY center, minimum Z at zero", "material_import_note": "Follow per-material ue_blend_mode: Opaque samples RGB only, Masked uses alpha. FBX importers may reconnect alpha automatically; do not apply PNG alpha to opaque materials. Blender previews also set opaque image alpha_mode=NONE.", "models": []}
texture_by_hash = {hashlib.sha256(Path(t["path"]).read_bytes()).hexdigest(): t for t in REPORT["textures"]}

def bounds(objects):
    points = [obj.matrix_world @ v.co for obj in objects for v in obj.data.vertices]
    lo = Vector([min(p[i] for p in points) for i in range(3)])
    hi = Vector([max(p[i] for p in points) for i in range(3)])
    return lo, hi

def stats(objects):
    for o in objects:
        o.data.calc_loop_triangles()
    materials = {s.material.name for o in objects for s in o.material_slots if s.material}
    return {"meshes": len(objects), "vertices": sum(len(o.data.vertices) for o in objects), "triangles": sum(len(o.data.loop_triangles) for o in objects), "materials": len(materials), "material_names": sorted(materials), "uv_layers": sorted({uv.name for o in objects for uv in o.data.uv_layers}), "material_polygon_counts": {m: sum(1 for o in objects for p in o.data.polygons if o.material_slots[p.material_index].material.name == m) for m in sorted(materials)}}

def glb_material_pngs(src):
    b = src.read_bytes()
    json_len = struct.unpack_from("<I", b, 12)[0]
    j = json.loads(b[20:20+json_len])
    binary = b[20+json_len+8:]
    result = {}
    for m in j["materials"]:
        ti = m["pbrMetallicRoughness"]["baseColorTexture"]["index"]
        image = j["images"][j["textures"][ti]["source"]]
        bv = j["bufferViews"][image["bufferView"]]
        payload = binary[bv.get("byteOffset", 0):bv.get("byteOffset", 0)+bv["byteLength"]]
        result[m["name"]] = texture_by_hash[hashlib.sha256(payload).hexdigest()]
    return result

def source_duplicate_triangles(src):
    b = src.read_bytes()
    n = struct.unpack_from('<I', b, 12)[0]
    j = json.loads(b[20:20+n])
    binary = b[28+n:]
    duplicates = 0
    for mesh in j['meshes']:
        for p in mesh['primitives']:
            a = j['accessors'][p['indices']]
            view = j['bufferViews'][a['bufferView']]
            fmt, size = {5121: ('B', 1), 5123: ('H', 2), 5125: ('I', 4)}[a['componentType']]
            offset = view.get('byteOffset', 0) + a.get('byteOffset', 0)
            seen = set()
            for i in range(0, a['count'], 3):
                tri = struct.unpack_from('<3' + fmt, binary, offset+i*size)
                duplicates += tri in seen
                seen.add(tri)
    return duplicates

for model in REPORT["models"]:
    if model["status"] != "exported":
        raise RuntimeError("Refusing partial source model")
    name = NAMES[model["id"]]
    src = Path(model["path"])
    dst = OUT / "FBX" / name / ("SM_WoW_" + name + ".fbx")
    if dst.exists():
        raise RuntimeError("Refusing to overwrite " + str(dst))
    dst.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = 'METRIC'
    # glTF importer respects scene units; import into a meter scene first.
    bpy.context.scene.unit_settings.scale_length = 1.0
    bpy.ops.import_scene.gltf(filepath=str(src))
    meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    if not meshes:
        raise RuntimeError("No meshes")
    bindings = glb_material_pngs(src)
    # Link exact exported source PNGs; do not re-encode or fabricate textures.
    for mat in bpy.data.materials:
        if mat.name not in bindings:
            raise RuntimeError("Unmapped material " + mat.name)
        tex = bindings[mat.name]
        source_material = next(m for m in model["wmo"]["materials"] if m["texture1"] == tex["id"])
        masked = source_material["blendMode"] == 1
        for node in mat.node_tree.nodes:
            if node.type == 'TEX_IMAGE':
                node.image = bpy.data.images.load(tex["path"], check_existing=True)
            if node.type == 'BSDF_PRINCIPLED' and not masked:
                for link in list(node.inputs['Alpha'].links):
                    mat.node_tree.links.remove(link)
                node.inputs['Alpha'].default_value = 1.0
        # BLP alpha does not imply transparency: honor original WMO blend mode.
        mat.use_backface_culling = False
        if masked:
            mat.surface_render_method = 'DITHERED'
    # glTF import already slices each shared POSITION accessor to used vertices.
    # Keep the imported mesh directly: BMesh would merge repeated source faces.
    before = stats(meshes)
    lo_m, hi_m = bounds(meshes)
    before["exact_duplicate_source_triangles_removed_by_gltf_import"] = source_duplicate_triangles(src)
    if before["triangles"] + before["exact_duplicate_source_triangles_removed_by_gltf_import"] != model["stats"]["triangles"] or before["materials"] != model["stats"]["materials"]:
        raise RuntimeError("Source topology/material mismatch actual=" + json.dumps(before) + " expected=" + json.dumps(model["stats"]))
    shift = Vector(((lo_m.x+hi_m.x)/2, (lo_m.y+hi_m.y)/2, lo_m.z))
    for obj in meshes:
        world = obj.matrix_world.copy()
        for v in obj.data.vertices:
            v.co = (world @ v.co - shift) * 100.0
        obj.matrix_world.identity()
    bpy.ops.object.select_all(action='DESELECT')
    for obj in meshes:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    bpy.ops.object.join()
    joined = bpy.context.view_layer.objects.active
    joined.name = "SM_WoW_" + name
    joined.data.name = joined.name
    joined.location = (0, 0, 0)
    exported = stats([joined])
    lo, hi = bounds([joined])
    assert abs(lo.z) < 1e-3 and abs(lo.x+hi.x) < 1e-3 and abs(lo.y+hi.y) < 1e-3
    bpy.context.scene.unit_settings.scale_length = 0.01
    bpy.ops.export_scene.fbx(filepath=str(dst), use_selection=True, global_scale=1.0,
        apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
        axis_forward='-Z', axis_up='Y', use_space_transform=True,
        object_types={'MESH'}, use_mesh_modifiers=True, bake_anim=False,
        path_mode='RELATIVE', embed_textures=False)
    # Round-trip with centimeter Blender scene; verify actual exported FBX.
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = 'METRIC'
    bpy.context.scene.unit_settings.scale_length = 0.01
    bpy.ops.import_scene.fbx(filepath=str(dst), use_anim=False)
    imported = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    roundtrip = stats(imported)
    rt_lo, rt_hi = bounds(imported)
    error = max(abs((rt_hi-rt_lo)[i]-(hi-lo)[i]) for i in range(3))
    if error > 0.02 or roundtrip["triangles"] != exported["triangles"] or roundtrip["materials"] != exported["materials"]:
        raise RuntimeError("FBX round-trip mismatch " + str(error))
    for o in imported:
        assert o.data.uv_layers
    result = {"id": model["id"], "name": name, "source_glb": str(src), "fbx": str(dst), "fbx_bytes": dst.stat().st_size,
        "source_bounds_m": {"min": list(lo_m), "max": list(hi_m)}, "dimensions_cm": list(hi-lo),
        "bounds_cm": {"min": list(lo), "max": list(hi)}, "pivot_cm": [0,0,0],
        "source": before, "exported": exported, "roundtrip": roundtrip, "roundtrip_dimension_max_error_cm": error,
        "textures": [{"material": mat, "id": tex["id"], "png": tex["path"], "width": tex["width"], "height": tex["height"], "wmo_blend_mode": next(m["blendMode"] for m in model["wmo"]["materials"] if m["texture1"] == tex["id"]), "ue_blend_mode": "Masked" if next(m["blendMode"] for m in model["wmo"]["materials"] if m["texture1"] == tex["id"]) == 1 else "Opaque"} for mat, tex in bindings.items()]}
    manifest["models"].append(result)
    print("VERIFIED " + json.dumps({"name": name, "dimensions_cm": result["dimensions_cm"], "stats": exported, "roundtrip_error_cm": error}))

with (OUT / "fbx-manifest.json").open('x', encoding='utf-8') as f:
    json.dump(manifest, f, indent=2)
    f.write('\n')
