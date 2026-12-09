import {click,snapshot} from 'editor-use-lib';
const scope={role:'window',name:'AkUGC RPG 玩法工坊',exact:true};
click({role:'button',name:'测试示例机制（隔离运行）',exact:true,within:scope});
const s=snapshot({maxDepth:60});
const rows=s.nodes.filter(n=>n.role==='text'&&(n.name||'').includes('隔离机制测试：'));
if(!rows.some(n=>(n.name||'').includes('gold=100')))throw new Error('Creator test button output missing');
console.log('MCP_RESULT:'+JSON.stringify({clicked:true,result:rows.map(n=>n.name)}));
