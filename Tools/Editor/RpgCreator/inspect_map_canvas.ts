import {click,snapshot} from 'editor-use-lib';
const scope={role:'window',name:'AkUGC RPG 玩法工坊',exact:true};
click({role:'button',name:'世界与变量',exact:true,within:scope});
console.log('MCP_RESULT:'+JSON.stringify({worldSection:true,requiresNextTick:true}));
