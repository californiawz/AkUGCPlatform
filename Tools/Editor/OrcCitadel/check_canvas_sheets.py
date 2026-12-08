import bpy,json
from pathlib import Path
from collections import Counter
ROOT=Path(__file__).resolve().parents[3]
for name in ['OrcGreatHall','OrcTower']:
 bpy.ops.wm.read_factory_settings(use_empty=True)
 bpy.context.scene.unit_settings.system='METRIC';bpy.context.scene.unit_settings.scale_length=0.01
 src=ROOT/f'Saved/OrcCitadel/Export_Local_20261207/FBX/{name}/SM_WoW_{name}.fbx'
 bpy.ops.import_scene.fbx(filepath=str(src),use_anim=False)
 rows=[]
 for o in bpy.context.scene.objects:
  if o.type!='MESH':continue
  o.data.calc_loop_triangles()
  for t in o.data.loop_triangles:
   if o.material_slots[t.material_index].material.name!='mat_mm_orc_roof_01':continue
   rows.append({'polygon':t.polygon_index,'normal':list(t.normal),'points':[list(o.matrix_world@o.data.vertices[i].co) for i in t.vertices]})
 # Each cloth section was authored with front and back polygons; inspect counts and total area by facing.
 up=sum(1 for r in rows if r['normal'][2]>0)
 down=sum(1 for r in rows if r['normal'][2]<0)
 print('CANVAS_SHEETS '+json.dumps({'mesh':name,'clothTriangles':len(rows),'upward':up,'downward':down,'faces':rows}))
