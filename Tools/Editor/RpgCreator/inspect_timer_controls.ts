import {snapshot} from 'editor-use-lib';
const s=snapshot({maxDepth:80});
const rows=s.nodes.filter(n=>['button','text','checkbox','spinbox'].includes(n.role)&&((n.name||'').includes('计时')||(n.name||'').includes('脉冲'))).map(n=>({ref:n.ref,role:n.role,name:(n.name||'').slice(0,80),size:n.size}));
if(!rows.some(n=>n.name==='计时周期（游戏秒）'&&n.size&&n.size.height>0))throw new Error('Timer period field not rendered');
console.log('MCP_RESULT:'+JSON.stringify({verified:true,rows}));
