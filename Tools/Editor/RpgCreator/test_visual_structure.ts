import * as UE from 'ue';
import {click,snapshot} from 'editor-use-lib';
const c=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
if(!c)throw new Error('No creator');c.OpenPanel_EditorOnly();
const original=c.ExportDocumentJson_EditorOnly();
const before=JSON.parse(original) as {triggers:unknown[];variables:unknown[]};
const scope={role:'window',name:'AkUGC RPG 玩法工坊',exact:true};
click({role:'button',name:'新增触发器',exact:true,within:scope});
const after=JSON.parse(c.ExportDocumentJson_EditorOnly()) as {triggers:{id:string;event:string;actions:unknown[]}[]};
if(after.triggers.length!==before.triggers.length+1)throw new Error('Add trigger button failed');
const id=after.triggers[after.triggers.length-1].id;
// Slate next Tick rebuilds the rows. Inspect in a later call, not inside this synchronous click.
console.log('MCP_RESULT:'+JSON.stringify({clicked:true,newTrigger:id,count:after.triggers.length,requiresNextTick:true}));
