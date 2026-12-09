import * as UE from "ue";
import {$ref,$unref} from "puerts";
const editor=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.UnrealEditorSubsystem.StaticClass()) as UE.UnrealEditorSubsystem;
const world=editor.GetGameWorld_EditorOnly();if(!world||world.GetName()!=="RPG_CreatorDemo")throw new Error("Wrong PIE world");
const rpg=UE.SubsystemBlueprintLibrary.GetWorldSubsystem(world,UE.AkUGCRpgWorldSubsystem.StaticClass()) as UE.AkUGCRpgWorldSubsystem;
const error=$ref('');if(!rpg||!rpg.HasProject())throw new Error('No RPG');
let s=rpg.GetSnapshot();
if(s.Variables.Get('quest_state')===0){if(!rpg.Interact('hero','quest_giver',error))throw new Error($unref(error));}
if(!rpg.MoveUnit('hero',new UE.Vector(700,0,0),error))throw new Error($unref(error));
const attacked:string[]=[];
for(const id of ['wolf_1','wolf_2','wolf_3']){
 s=rpg.GetSnapshot();let alive=false;for(let i=0;i<s.Units.Num();i++)if(s.Units.Get(i).Id===id)alive=s.Units.Get(i).bAlive;
 if(!alive)continue;
 if(rpg.Attack('hero',id,error)){attacked.push(id);break;}
 throw new Error($unref(error));
}
s=rpg.GetSnapshot();
console.log('MCP_RESULT:'+JSON.stringify({attacked,kills:s.KillCount,questState:s.Variables.Get('quest_state'),actions:s.ExecutedActions}));
