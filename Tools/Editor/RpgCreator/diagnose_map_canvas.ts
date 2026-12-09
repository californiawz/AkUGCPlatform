import {snapshot} from 'editor-use-lib';
const s=snapshot({maxDepth:90});
console.log('MCP_RESULT:'+JSON.stringify(s.nodes.filter(n=>n.type.includes('Canvas')||n.type.includes('Compound')||n.type==='SBox'||(n.name||'')==='世界与变量').map(n=>({ref:n.ref,type:n.type,role:n.role,name:(n.name||'').slice(0,60),size:n.size,states:n.states,parent:n.parent_ref})).slice(0,40)));
