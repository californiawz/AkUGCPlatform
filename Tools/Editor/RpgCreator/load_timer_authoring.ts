import * as UE from 'ue';
import {$ref,$unref} from 'puerts';
const c=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
if(!c)throw new Error('No creator');
const e=$ref('');if(!c.LoadProject_EditorOnly('E:/AkStudio/AkUGCPlatform/Content/Rpg/Examples/TimerDemo.json',e))throw new Error($unref(e));
c.OpenPanel_EditorOnly();
console.log('MCP_RESULT:'+JSON.stringify({loaded:true,json:c.ExportDocumentJson_EditorOnly().length}));
