import * as UE from "ue";
import {$ref,$unref} from "puerts";
const subsystem=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.UnrealEditorSubsystem.StaticClass()) as UE.UnrealEditorSubsystem;
const pie=subsystem.GetGameWorld_EditorOnly();
const world=pie||UE.EditorLevelLibrary.GetEditorWorld_EditorOnly();
if(!world||world.GetName()!=="TD_OrcCitadel")throw new Error("Wrong world");
const refs=$ref(UE.NewArray(UE.Actor));
UE.GameplayStatics.GetAllActorsOfClass(world,UE.Actor.StaticClass(),refs);
const actors=$unref(refs);
const out:unknown[]=[];let trees=0,bushes=0,grass=0,plants=0,groups=0;
for(let i=0;i<actors.Num();i++){
 const a=actors.Get(i),label=pie?a.GetName():a.GetActorLabel_EditorOnly();
 const cs=a.K2_GetComponentsByClass(UE.HierarchicalInstancedStaticMeshComponent.StaticClass());
 for(let j=0;j<cs.Num();j++){
  const c=cs.Get(j) as UE.HierarchicalInstancedStaticMeshComponent;
  if(!c.StaticMesh)continue;
  groups++;const n=c.GetInstanceCount(),name=c.StaticMesh.GetName();
  if(name.includes("Tree"))trees+=n;else if(name.includes("Bush"))bushes+=n;else if(name.includes("Grass"))grass+=n;else plants+=n;
  if(!c.IsVisible())throw new Error("Foliage visibility disabled: "+name);
  out.push({label,mesh:name,instances:n,visible:c.IsVisible(),rootMobility:a.K2_GetRootComponent()?.Mobility});
 }
 if(a.IsA(UE.StaticMeshActor.StaticClass())){
  const sma=a as UE.StaticMeshActor,m=sma.StaticMeshComponent.StaticMesh;
  if(m?.GetName()==="SM_WoW_OrcGreatHall"){
   const loc=a.K2_GetActorLocation(),s=a.GetActorScale3D(),b=m.GetBounds();
   out.push({hall:true,location:[loc.X,loc.Y,loc.Z],scale:[s.X,s.Y,s.Z],sizeMeters:[b.BoxExtent.X*2*s.X/100,b.BoxExtent.Y*2*s.Y/100,b.BoxExtent.Z*2*s.Z/100]});
   if(Math.abs(s.X-0.9)>0.001)throw new Error("Hall scale mismatch");
  }
 }
}
const verified=groups===9&&trees===420&&bushes===600&&grass===2400&&plants===260;
console.log("MCP_RESULT:"+JSON.stringify({world:world.GetName(),pie:!!pie,trees,bushes,grass,plants,groups,verified,out}));
