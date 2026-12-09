import * as UE from 'ue';
import {$ref,$unref} from 'puerts';
const editor=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.UnrealEditorSubsystem.StaticClass()) as UE.UnrealEditorSubsystem;
const world=editor.GetGameWorld_EditorOnly();if(!world||world.GetName()!=='RPG_CreatorDemo')throw new Error('Wrong PIE');
const pc=UE.GameplayStatics.GetPlayerController(world,0) as UE.AkUGCRpgPlayerController;
if(!pc||!pc.IsA(UE.AkUGCRpgPlayerController.StaticClass()))throw new Error('Wrong RPG controller');
const cam=pc.GetViewTarget(),loc=cam.K2_GetActorLocation();
const origin=$ref(new UE.Vector()),extent=$ref(new UE.Vector());
const hit=$ref(new UE.HitResult());
const groundHit=UE.KismetSystemLibrary.LineTraceSingle(world,new UE.Vector(1500,500,1000),new UE.Vector(1500,500,-100),UE.ETraceTypeQuery.TraceTypeQuery1,true,UE.NewArray(UE.Actor),UE.EDrawDebugTrace.None,hit,true,new UE.LinearColor(),new UE.LinearColor(),0);
if(!groundHit)throw new Error('Ground is not clickable');
const actorsRef=$ref(UE.NewArray(UE.Actor));UE.GameplayStatics.GetAllActorsOfClass(world,UE.StaticMeshActor.StaticClass(),actorsRef);
const actors=$unref(actorsRef),rows:unknown[]=[];
for(let i=0;i<actors.Num();i++){
 const a=actors.Get(i),skeletal=a.K2_GetComponentsByClass(UE.SkeletalMeshComponent.StaticClass());
 if(!skeletal.Num())continue;
 a.GetActorBounds(false,origin,extent,false);const e=$unref(extent);
 rows.push({actor:a.GetName(),bounds:[e.X,e.Y,e.Z],mesh:UE.KismetSystemLibrary.GetPathName((skeletal.Get(0) as UE.SkeletalMeshComponent).GetSkeletalMeshAsset())});
 if(e.Z>500||e.Z<30)throw new Error('Gnoll presentation bounds mismatch');
}
if(rows.length!==3)throw new Error('Expected three enemy visuals');
pc.RpgInteract('quest_giver');
const rpg=UE.SubsystemBlueprintLibrary.GetWorldSubsystem(world,UE.AkUGCRpgWorldSubsystem.StaticClass()) as UE.AkUGCRpgWorldSubsystem;
if(rpg.GetSnapshot().Variables.Get('quest_state')!==1)throw new Error('Player command failed');
console.log('MCP_RESULT:'+JSON.stringify({verified:true,controller:pc.GetClass().GetName(),cameraLocation:[loc.X,loc.Y,loc.Z],groundHit,rows,interactionState:1}));
