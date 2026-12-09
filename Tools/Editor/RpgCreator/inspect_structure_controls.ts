import {snapshot} from 'editor-use-lib';
const s=snapshot({maxDepth:70});
console.log('MCP_RESULT:'+JSON.stringify(s.nodes.filter(n=>['button','text','control'].includes(n.role)&&['对象定义 ·','世界实例 ·','触发器 ·','新增触发器','新增变量'].some(t=>(n.name||'').startsWith(t))).map(n=>({ref:n.ref,role:n.role,type:n.type,name:(n.name||'').slice(0,80),size:n.size,position:n.position,parent:n.parent_ref})).slice(0,30)));
