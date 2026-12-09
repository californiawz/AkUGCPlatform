import * as UE from "ue";
import {$ref,$unref} from "puerts";
const world=UE.EditorLevelLibrary.GetEditorWorld_EditorOnly();
if(!world||world.GetName()!=="RPG_CreatorDemo")throw new Error("Wrong editor map");
world.K2_GetWorldSettings().DefaultGameMode=UE.AkUGCRpgGameMode.StaticClass();
const existing=UE.EditorLevelLibrary.GetAllLevelActors_EditorOnly();
const labels=new Map<string,UE.Actor>();for(let i=0;i<existing.Num();i++)labels.set(existing.Get(i).GetActorLabel_EditorOnly(),existing.Get(i));
function spawn(cls:UE.Class,label:string,loc:UE.Vector,rot:UE.Rotator):UE.Actor{
 const a=labels.get(label)||UE.EditorLevelLibrary.SpawnActorFromClass_EditorOnly(cls,loc,rot,false);if(!a)throw new Error(label);a.SetActorLabel_EditorOnly(label,true);return a;
}
const sun=spawn(UE.DirectionalLight.StaticClass(),"RpgDemo_Sun",new UE.Vector(0,0,2000),new UE.Rotator(-55,-30,0)) as UE.DirectionalLight;
sun.LightComponent.SetIntensity(5);
spawn(UE.SkyAtmosphere.StaticClass(),"RpgDemo_Sky",new UE.Vector(),new UE.Rotator());
const skylight=spawn(UE.SkyLight.StaticClass(),"RpgDemo_Ambient",new UE.Vector(0,0,500),new UE.Rotator()) as UE.SkyLight;
skylight.LightComponent.SetIntensity(1);skylight.LightComponent.SetRealTimeCapture(true);
const creator=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
const err=$ref("");
if(!creator||!creator.NewExample_EditorOnly(err))throw new Error($unref(err));
if(!creator.SaveProject_EditorOnly("E:/AkStudio/AkUGCPlatform/Content/Rpg/Examples/VillageRpg.json",err))throw new Error($unref(err));
UE.EditorLevelLibrary.SetLevelViewportCameraInfo_EditorOnly(new UE.Vector(-1600,0,2100),new UE.Rotator(-50,0,0));
if(!UE.EditorLevelLibrary.SaveCurrentLevel_EditorOnly())throw new Error("Map save failed");
console.log('MCP_RESULT:'+JSON.stringify({map:world.GetName(),gameMode:UE.KismetSystemLibrary.GetPathName(world.K2_GetWorldSettings().DefaultGameMode),jsonBytes:creator.ExportDocumentJson_EditorOnly().length,saved:true}));
