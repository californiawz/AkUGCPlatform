import bpy, json
from pathlib import Path
from collections import defaultdict, Counter
ROOT=Path(__file__).resolve().parents[3]
SRC=ROOT/'Saved/OrcCitadel/Export_Local_20261207/FBX/OrcGreatHall/SM_WoW_OrcGreatHall.fbx'
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.unit_settings.system='METRIC'
bpy.context.scene.unit_settings.scale_length=0.01
bpy.ops.import_scene.fbx(filepath=str(SRC),use_anim=False)
objects=[o for o in bpy.context.scene.objects if o.type=='MESH']
seen=defaultdict(list)
for o in objects:
 o.data.calc_loop_triangles()
 for t in o.data.loop_triangles:
  pos=[o.matrix_world@o.data.vertices[i].co for i in t.vertices]
  key=tuple(sorted(tuple(round(float(c),3) for c in p) for p in pos))
  mat=o.material_slots[t.material_index].material.name
  uv=o.data.uv_layers.active
  row={'object':o.name,'polygon':t.polygon_index,'material':mat,'normal':list(t.normal),'points':[list(p) for p in pos],'uv':[list(uv.data[i].uv) for i in t.loops]}
  seen[key].append(row)
dups=[v for v in seen.values() if len(v)>1]
report={'source':str(SRC),'triangles':sum(len(o.data.loop_triangles) for o in objects),'duplicates':len(dups),'byMaterial':dict(Counter(r['material'] for v in dups for r in v)),'pairs':dups}
out=ROOT/'Saved/OrcCitadel/overlap_before.json'
out.write_text(json.dumps(report,indent=2))
print('OVERLAP_SUMMARY '+json.dumps({k:v for k,v in report.items() if k!='pairs'}))
cloth=[r for rows in seen.values() for r in rows if r['material']=='mat_mm_orc_roof_01']
print('CLOTH '+json.dumps(cloth))
from mathutils import Vector
# For cloth faces find near-coplanar overlapping triangles even when diagonal/winding differs.
def clip(poly,tri):
 area=sum(tri[i][0]*tri[(i+1)%3][1]-tri[(i+1)%3][0]*tri[i][1] for i in range(3))
 sign=1 if area>0 else -1
 for i in range(3):
  a,b=tri[i],tri[(i+1)%3]
  def side(p):return sign*((b[0]-a[0])*(p[1]-a[1])-(b[1]-a[1])*(p[0]-a[0]))
  output=[]
  if not poly:return []
  prev=poly[-1];sp=side(prev)
  for p in poly:
   s=side(p)
   if (s>=0)!=(sp>=0):
    f=sp/(sp-s);output.append((prev[0]+f*(p[0]-prev[0]),prev[1]+f*(p[1]-prev[1])))
   if s>=0:output.append(p)
   prev=p;sp=s
  poly=output
 return poly
near=[]
for a in cloth:
 p=Vector(a['points'][0]);n=Vector(a['normal']);drop=max(range(3),key=lambda i:abs(n[i]));axes=[i for i in range(3) if i!=drop]
 at=[tuple(v[i] for i in axes) for v in a['points']]
 for rows in seen.values():
  for b in rows:
   if b['polygon']<=a['polygon'] and b['material']=='mat_mm_orc_roof_01':continue
   if abs(n.dot(Vector(b['normal'])))<0.999:continue
   ds=[abs(n.dot(Vector(v)-p)) for v in b['points']]
   if max(ds)>0.1:continue
   bt=[tuple(v[i] for i in axes) for v in b['points']];poly=clip(at,bt)
   if len(poly)<3:continue
   area=abs(sum(poly[i][0]*poly[(i+1)%len(poly)][1]-poly[(i+1)%len(poly)][0]*poly[i][1] for i in range(len(poly))))/2
   if area>1:near.append({'clothPoly':a['polygon'],'otherPoly':b['polygon'],'otherMaterial':b['material'],'normalDot':n.dot(Vector(b['normal'])),'maxDistanceCm':max(ds),'overlapAreaCm2':area})
print('CLOTH_OVERLAPS '+json.dumps(near))
report['cloth']=cloth;report['cloth_overlaps']=near
out.write_text(json.dumps(report,indent=2))
