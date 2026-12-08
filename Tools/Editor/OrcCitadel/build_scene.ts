import * as UE from "ue";
import {$ref} from "puerts";

// 与 AkUGCOrcCitadelLayout.h 的 WorldScale=3 保持一致；只写当前兽族地图。
const S=3;
const world=UE.EditorLevelLibrary.GetEditorWorld_EditorOnly();
if(!world || world.GetName()!=="TD_OrcCitadel")throw new Error("Expected TD_OrcCitadel editor world");
const actors=UE.EditorLevelLibrary.GetAllLevelActors_EditorOnly();
const byLabel=new Map<string,UE.Actor>();
for(let i=0;i<actors.Num();i++){const a=actors.Get(i);byLabel.set(a.GetActorLabel_EditorOnly(),a);}
const base="/Game/WoWAuthorized/OrcCitadel/";
function mesh(path:string):UE.StaticMesh{
 const m=UE.EditorAssetLibrary.LoadAsset_EditorOnly(path) as UE.StaticMesh;
 if(!m||!m.IsA(UE.StaticMesh.StaticClass()))throw new Error(path);return m;
}
function mat(name:string):UE.MaterialInterface{
 const m=UE.EditorAssetLibrary.LoadAsset_EditorOnly(base+name) as UE.MaterialInterface;
 if(!m)throw new Error(name);return m;
}
const hall=mesh(base+"SM_WoW_OrcGreatHall"),plane=mesh("/Engine/BasicShapes/Plane"),cylinder=mesh("/Engine/BasicShapes/Cylinder"),cone=mesh("/Engine/BasicShapes/Cone");
const rock=mesh("/Game/Village/Nature/N_Rock_01/StaticMeshes/N_Rock_01");
const earth=mat("M_OrcEarth"),road=mat("M_OrcRoad"),wood=mat("M_OrcWood");
const labels:string[]=[];
function place(label:string,m:UE.StaticMesh,xyz:[number,number,number],scale:[number,number,number],rot:[number,number,number]=[0,0,0],material:UE.MaterialInterface|null=null){
 let a=byLabel.get(label) as UE.StaticMeshActor;
 if(!a)a=UE.EditorLevelLibrary.SpawnActorFromClass_EditorOnly(UE.StaticMeshActor.StaticClass(),new UE.Vector(...xyz),new UE.Rotator(...rot),false) as UE.StaticMeshActor;
 if(!a)throw new Error(label);
 a.SetActorLabel_EditorOnly(label,true);
 const c=a.StaticMeshComponent;
 c.SetMobility(UE.EComponentMobility.Movable);
 c.SetStaticMesh(m);
 if(UE.KismetSystemLibrary.GetPathName(c.StaticMesh)!==UE.KismetSystemLibrary.GetPathName(m))throw new Error(`Mesh readback failed: ${label}`);
 a.K2_SetActorLocationAndRotation(new UE.Vector(...xyz),new UE.Rotator(...rot),false,$ref(new UE.HitResult()),true);
 a.SetActorScale3D(new UE.Vector(...scale));
 c.SetCollisionEnabled(UE.ECollisionEnabled.NoCollision);
 if(material)c.SetMaterial(0,material);
 c.SetMobility(UE.EComponentMobility.Static);
 labels.push(label);return a;
}
// 主堡接近WoW原始尺寸：约55x57x41米，上一版只有14.6x15.2x11米。
place("OrcCitadel_CentralGreatHall",hall,[0,0,0],[0.9,0.9,0.9],[0,180,0]);
place("OrcCitadel_Battlefield",plane,[0,0,-1],[300,300,1],[0,0,0],earth);
place("OrcCitadel_InnerCourtyard",cylinder,[0,0,0],[70,70,0.06],[0,0,0],road);
for(let lane=0;lane<4;lane++){
 const ang=lane*Math.PI/2,dx=Math.cos(ang),dy=Math.sin(ang);
 place(`OrcCitadel_Road_${lane+1}`,plane,[dx*7500,dy*7500,4],[99,19.5,1],[0,lane*90,0],road);
 for(const side of [-1,1]){
  const x=dx*12000-dy*side*1290,y=dy*12000+dx*side*1290;
  place(`OrcCitadel_GatePost_${lane}_${side}`,cylinder,[x,y,540],[1.4,1.4,10.8],[0,0,0],wood);
  place(`OrcCitadel_GateSpike_${lane}_${side}`,cone,[x,y,1170],[1.8,1.8,2.0],[0,0,0],wood);
 }
 // 横梁沿道路横向旋转，门洞不压到进攻轴线。
 place(`OrcCitadel_GateBeam_${lane}`,cylinder,[dx*12000,dy*12000,1050],[1,1,28],[90,lane*90+90,0],wood);
}
for(let i=0;i<48;i++){
 const a=i*2*Math.PI/48;
 if(Math.abs(Math.sin(2*a))<0.44)continue;
 const r=3400,x=Math.cos(a)*r,y=Math.sin(a)*r;
 place(`OrcCitadel_Palisade_${i}`,cylinder,[x,y,320],[1.1,1.1,6.4],[0,0,0],wood);
 place(`OrcCitadel_PalisadeTip_${i}`,cone,[x,y,720],[1.5,1.5,1.9],[0,0,0],wood);
}
for(let i=0;i<8;i++){
 const a=i*Math.PI/4+Math.PI/8,x=Math.cos(a)*4500,y=Math.sin(a)*4500;
 place(`OrcCitadel_TowerPad_${i+1}`,cylinder,[x,y,7],[16.2,16.2,0.18],[0,0,0],road);
 const label=`OrcCitadel_SlotLabel_${i+1}`;
 let text=byLabel.get(label) as UE.TextRenderActor;
 if(!text)text=UE.EditorLevelLibrary.SpawnActorFromClass_EditorOnly(UE.TextRenderActor.StaticClass(),new UE.Vector(x-850,y,35),new UE.Rotator(90,0,0),false) as UE.TextRenderActor;
 if(!text)throw new Error(label);
 text.SetActorLabel_EditorOnly(label,true);
 text.TextRender.SetMobility(UE.EComponentMobility.Movable);
 text.K2_SetActorLocationAndRotation(new UE.Vector(x-850,y,35),new UE.Rotator(90,0,0),false,$ref(new UE.HitResult()),true);
 text.TextRender.SetText(String(i+1));text.TextRender.SetWorldSize(260);
 text.TextRender.SetMobility(UE.EComponentMobility.Static);
 text.bIsEditorOnlyActor=false;
 labels.push(label);
}
for(let i=0;i<32;i++){
 const a=(i+0.5)*Math.PI/16;
 if(Math.abs(Math.sin(2*a))<0.28)continue;
 const r=10500+(i%3)*1290;
 place(`OrcCitadel_Rock_${i}`,rock,[Math.cos(a)*r,Math.sin(a)*r,-20],[4+(i%3),5,5+(i%2)],[0,i*37,0]);
}

// 已有项目植被，保留原材质。HISM只需9个持久组件承载成片树木/灌木/草，避免数千Actor。
let seed=77129;
function random(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296;}
const groups=[
 {name:"N_CommonTree_01",count:110,min:6000,scale:[1.25,2.15]},
 {name:"N_CommonTree_03",count:110,min:6000,scale:[1.3,2.3]},
 {name:"N_TwistedTree_01",count:100,min:7200,scale:[0.7,1.15]},
 {name:"N_DeadTree_01",count:100,min:6500,scale:[0.65,1.15]},
 {name:"N_Bush_01",count:300,min:5500,scale:[1.4,3.0]},
 {name:"N_Bush_04",count:300,min:5600,scale:[0.28,0.58]},
 {name:"N_Grass_01",count:1200,min:5200,scale:[0.5,0.85]},
 {name:"N_Grass_03",count:1200,min:5200,scale:[0.7,1.15]},
 {name:"N_Plant_01",count:260,min:5500,scale:[0.7,1.0]},
];
const foliage:unknown[]=[];
for(const group of groups){
 const m=mesh(`/Game/Village/Nature/${group.name}/StaticMeshes/${group.name}`);
 const label=`OrcCitadel_Foliage_${group.name}`;
 let owner=byLabel.get(label);
 if(!owner)owner=UE.EditorLevelLibrary.SpawnActorFromClass_EditorOnly(UE.Actor.StaticClass(),new UE.Vector(0,0,0),new UE.Rotator(0,0,0),false);
 if(!owner)throw new Error(label);
 owner.SetActorLabel_EditorOnly(label,true);
 const root=owner.K2_GetRootComponent();
 if(root)root.SetMobility(UE.EComponentMobility.Static);
 const comps=owner.K2_GetComponentsByClass(UE.HierarchicalInstancedStaticMeshComponent.StaticClass());
 const c=(comps.Num()?comps.Get(0):owner.AddComponentByClass(UE.HierarchicalInstancedStaticMeshComponent.StaticClass(),false,new UE.Transform(),false)) as UE.HierarchicalInstancedStaticMeshComponent;
 if(!c)throw new Error(`HISM creation failed: ${label}`);
 // AddComponentByClass默认是构造期组件；按AActor::AddInstanceComponent的原生语义登记，才能保存重载。
 c.CreationMethod=UE.EComponentCreationMethod.Instance;
 const persistent=owner.InstanceComponents;
 let exists=false;
 for(let i=0;i<persistent.Num();i++)if(persistent.Get(i)===c)exists=true;
 if(!exists)persistent.Add(c);
 owner.InstanceComponents=persistent;
 c.SetMobility(UE.EComponentMobility.Movable);c.SetStaticMesh(m);c.SetCollisionEnabled(UE.ECollisionEnabled.NoCollision);c.ClearInstances();
 const b=m.GetBounds(),minZ=b.Origin.Z-b.BoxExtent.Z;
 let n=0;
 for(let attempts=0;n<group.count&&attempts<group.count*60;attempts++){
  const x=(random()*2-1)*14400,y=(random()*2-1)*14400,r=Math.hypot(x,y);
  const scale=group.scale[0]+random()*(group.scale[1]-group.scale[0]);
  const crownRadius=Math.max(b.BoxExtent.X,b.BoxExtent.Y)*scale;
  // 主堡内圈、八个塔台、四条路线全部留白；按树冠尺寸而非仅树干避让。
  if(r<group.min||Math.min(Math.abs(x),Math.abs(y))<1050+crownRadius)continue;
  const t=UE.KismetMathLibrary.MakeTransform(new UE.Vector(x,y,-minZ*scale),new UE.Rotator(0,random()*360,0),new UE.Vector(scale,scale,scale));
  if(c.AddInstance(t,true)<0)throw new Error(label+" AddInstance failed");n++;
 }
 c.SetMobility(UE.EComponentMobility.Static);
 if(n!==group.count)throw new Error(`Insufficient placement: ${label}`);
 foliage.push({name:group.name,count:c.GetInstanceCount()});
}
UE.EditorLevelLibrary.SetLevelViewportCameraInfo_EditorOnly(new UE.Vector(-7000,0,11000),new UE.Rotator(-58,0,0));
if(!UE.EditorLevelLibrary.SaveCurrentLevel_EditorOnly())throw new Error("Level save failed");
console.log("MCP_RESULT:"+JSON.stringify({level:world.GetName(),actors:labels.length,hallScale:0.9,fieldMeters:300,worldScale:S,foliage,saved:true}));
