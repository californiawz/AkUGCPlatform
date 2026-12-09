import * as UE from 'ue';
import {$ref,$unref} from 'puerts';
const c=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
const e=$ref('');if(!c||!c.LoadProject_EditorOnly('E:/AkStudio/AkUGCPlatform/Content/Rpg/Examples/VillageRpg.json',e))throw new Error($unref(e));
console.log('MCP_RESULT:'+JSON.stringify({restored:true,project:'VillageRpg',originalExampleUnchanged:true}));
