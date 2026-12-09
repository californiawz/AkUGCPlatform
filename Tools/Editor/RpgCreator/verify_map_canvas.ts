import {snapshot} from 'editor-use-lib';
const s=snapshot({maxDepth:80});const canvas=s.nodes.find(n=>n.role==='text'&&n.name==='RPG地图布置画布');
if(!canvas?.size||canvas.size.height<=0||canvas.size.width<=0)throw new Error('Map canvas semantic child missing or not laid out');
console.log('MCP_RESULT:'+JSON.stringify({mapCanvas:true,ref:canvas.ref,size:canvas.size,type:canvas.type}));
