import {click} from 'editor-use-lib';
const scope={role:'window',name:'AkUGC RPG 玩法工坊',exact:true};
for(const label of ['接受委托 · accept_quest','记录进度 · count_kill','完成委托 · complete_quest','领取奖励 · claim_reward'])click({role:'button',name:label,exact:true,within:scope});
console.log('MCP_RESULT:'+JSON.stringify({collapsedExamples:true}));
