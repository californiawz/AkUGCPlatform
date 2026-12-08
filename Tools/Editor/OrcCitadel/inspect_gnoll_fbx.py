import bpy,json
from pathlib import Path
ROOT=Path(__file__).resolve().parents[3]
for rel in ['Saved/WoWCharacterFinal/SK_WoW_Gnoll.fbx','Saved/OrcCitadel/GnollRun30/A_WoW_Gnoll_Run_V0.fbx']:
 bpy.ops.wm.read_factory_settings(use_empty=True)
 bpy.ops.import_scene.fbx(filepath=str(ROOT/rel),use_anim=True)
 rig=next(o for o in bpy.context.scene.objects if o.type=='ARMATURE')
 print('RIG '+json.dumps({'file':rel,'scale':list(rig.scale),'matrix':str(rig.matrix_world),'bones':len(rig.data.bones),'actions':[(a.name,list(a.frame_range)) for a in bpy.data.actions]}))
 for frame in [0,5,10]:
  bpy.context.scene.frame_set(frame)
  print('HEAD '+json.dumps({'frame':frame,'rest':list(rig.data.bones['bone_Head'].head_local),'pose':list(rig.pose.bones['bone_Head'].head),'world':list(rig.matrix_world@rig.pose.bones['bone_Head'].head)}))
