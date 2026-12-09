import * as UE from 'ue';
import {click} from 'editor-use-lib';
const c=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
if(!c)throw new Error('No creator');c.OpenPanel_EditorOnly();
click({role:'button',name:'触发器机制',exact:true,within:{role:'window',name:'AkUGC RPG 玩法工坊',exact:true}});
console.log('MCP_RESULT:'+JSON.stringify({section:'triggers',selected:true,requiresNextTick:true}));
