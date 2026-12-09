import * as UE from "ue";
import {snapshot} from "editor-use-lib";
const c=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
if(!c)throw new Error('No RPG creator subsystem');
c.OpenPanel_EditorOnly();
const s=snapshot({maxDepth:60});
const rows=s.nodes.filter(n=>(n.name||'').includes('RPG')||(n.name||'').includes('玩法')||(n.name||'').includes('机制')||(n.name||'').includes('奖励')||(n.name||'').includes('委托'));
console.log('MCP_RESULT:'+JSON.stringify({widgetCount:s.widget_count,project:c.HasProject_EditorOnly(),rows:rows.map(n=>({ref:n.ref,role:n.role,name:n.name,value:n.value,type:n.type})).slice(0,40)}));
