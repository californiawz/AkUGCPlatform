import bpy,json,struct
from pathlib import Path
ROOT=Path(__file__).resolve().parents[3]
src=ROOT/'Saved/WoWExportedModelsFixed/creature/gnoll/gnoll.glb'
out=ROOT/'Saved/OrcCitadel/GnollRunMeters/A_WoW_Gnoll_Run_V0.fbx'
if out.exists():raise RuntimeError('Refusing overwrite: '+str(out))
b=src.read_bytes();n=struct.unpack_from('<I',b,12)[0];j=json.loads(b[20:20+n])
run=[a for a in j['animations'] if a['name']=='Run (ID 5 variation 0)']
if len(run)!=1:raise RuntimeError('Missing exact run clip')
j['animations']=run
payload=json.dumps(j,separators=(',',':')).encode();payload+=b' '*((-len(payload))%4)
binary=b[20+n:]
filtered=struct.pack('<III',0x46546c67,2,12+8+len(payload)+len(binary))+struct.pack('<II',len(payload),0x4e4f534a)+payload+binary
out.parent.mkdir(parents=True,exist_ok=True)
filtered_src=out.parent/'gnoll_run_only.glb'
if filtered_src.exists():raise RuntimeError('Refusing filtered GLB overwrite')
filtered_src.write_bytes(filtered)
bpy.ops.wm.read_factory_settings(use_empty=True)
# 0.8秒在24fps下是19.2帧，Interchange拒绝子帧长度；30fps下恰好24帧。
bpy.context.scene.render.fps=30
bpy.context.scene.render.fps_base=1.0
bpy.ops.import_scene.gltf(filepath=str(filtered_src))
# 动画单独导入复用既有Skeleton的100x根节点，局部轨道必须保持米制。
# 不能再烘焙100x，否则根缩放与厘米轨道相乘，角色被拉伸100倍。
bpy.ops.object.select_all(action='SELECT')
rig=next(o for o in bpy.context.scene.objects if o.type=='ARMATURE');bpy.context.view_layer.objects.active=rig
bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
actions=list(bpy.data.actions)
if len(actions)!=1:raise RuntimeError('Expected one action: '+str([a.name for a in actions]))
rig.animation_data.action=actions[0]
print('RUN_SOURCE '+json.dumps({'action':actions[0].name,'frameRange':list(actions[0].frame_range),'bones':len(rig.data.bones),'forwardBones':[{ 'name':b.name,'head':list(b.head_local)} for b in rig.data.bones if any(s in b.name.lower() for s in ['head','nose','jaw'])]}))
bpy.ops.export_scene.fbx(filepath=str(out),use_selection=False,apply_unit_scale=True,apply_scale_options='FBX_SCALE_UNITS',use_space_transform=True,bake_space_transform=False,object_types={'ARMATURE'},add_leaf_bones=False,primary_bone_axis='Y',secondary_bone_axis='X',bake_anim=True,bake_anim_use_all_bones=True,bake_anim_use_nla_strips=False,bake_anim_use_all_actions=True,bake_anim_force_startend_keying=True,bake_anim_step=1.0,bake_anim_simplify_factor=0.0)
print('RUN_EXPORTED '+str(out)+' bytes='+str(out.stat().st_size))
