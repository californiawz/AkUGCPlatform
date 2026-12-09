import {click,snapshot} from 'editor-use-lib';
const scope={role:'window',name:'AkUGC RPG 玩法工坊',exact:true};
click({role:'button',name:'对象定义 · 单位与物品',exact:true,within:scope});
click({role:'button',name:'世界实例 · 单位布置 / 区域 / 变量',exact:true,within:scope});
console.log('MCP_RESULT:'+JSON.stringify({collapsed:true}));
