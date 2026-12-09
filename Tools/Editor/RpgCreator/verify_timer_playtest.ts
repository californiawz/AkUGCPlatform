import * as UE from 'ue';
const editor=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.UnrealEditorSubsystem.StaticClass()) as UE.UnrealEditorSubsystem;
const world=editor.GetGameWorld_EditorOnly();if(!world||world.GetName()!=='RPG_CreatorDemo')throw new Error('Requires RPG PIE');
const r=UE.SubsystemBlueprintLibrary.GetWorldSubsystem(world,UE.AkUGCRpgWorldSubsystem.StaticClass()) as UE.AkUGCRpgWorldSubsystem;
const s=r.GetSnapshot();
if(s.ElapsedGameSeconds<3||s.Variables.Get('pulses')!==3||s.Variables.Get('completed')!==1)throw new Error('Timer mechanism has not completed');
console.log('MCP_RESULT:'+JSON.stringify({verified:true,time:s.ElapsedGameSeconds,timers:s.TimerFirings,pulses:s.Variables.Get('pulses'),completed:s.Variables.Get('completed'),actions:s.ExecutedActions}));
