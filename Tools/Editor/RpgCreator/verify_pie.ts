import * as UE from "ue";
import {$ref,$unref} from "puerts";
const editor=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.UnrealEditorSubsystem.StaticClass()) as UE.UnrealEditorSubsystem;
const world=editor.GetGameWorld_EditorOnly();if(!world||world.GetName()!=="RPG_CreatorDemo")throw new Error("Wrong PIE world");
const rpg=UE.SubsystemBlueprintLibrary.GetWorldSubsystem(world,UE.AkUGCRpgWorldSubsystem.StaticClass()) as UE.AkUGCRpgWorldSubsystem;
if(!rpg||!rpg.HasProject())throw new Error("RPG project not loaded");
const s=rpg.GetSnapshot(),units:unknown[]=[];
for(let i=0;i<s.Units.Num();i++){const u=s.Units.Get(i);units.push({id:u.Id,hp:u.CurrentHealth,max:u.MaximumHealth,alive:u.bAlive,location:[u.Location.X,u.Location.Y,u.Location.Z]});}
console.log('MCP_RESULT:'+JSON.stringify({world:world.GetName(),mode:UE.GameplayStatics.GetGameMode(world).GetClass().GetName(),started:s.bStarted,kills:s.KillCount,variables:{state:s.Variables.Get('quest_state'),kills:s.Variables.Get('kills'),gold:s.Variables.Get('gold')},token:s.Inventory.Get('token'),actions:s.ExecutedActions,units}));
