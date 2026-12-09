import * as UE from 'ue';
import {snapshot} from 'editor-use-lib';
const c=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
const d=JSON.parse(c.ExportDocumentJson_EditorOnly()) as {triggers:{id:string;displayName:string}[]};
const s=snapshot({maxDepth:90});
console.log('MCP_RESULT:'+JSON.stringify({triggers:d.triggers,rows:s.nodes.filter(n=>(n.name||'').includes('trigger_1')||(n.name||'').startsWith('新触发器')).map(n=>({ref:n.ref,role:n.role,type:n.type,name:(n.name||'').slice(0,100),size:n.size})).slice(0,15)}));
