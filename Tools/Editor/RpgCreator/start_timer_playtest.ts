import * as UE from 'ue';
import {$ref,$unref} from 'puerts';
const editor=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.UnrealEditorSubsystem.StaticClass()) as UE.UnrealEditorSubsystem;
const world=editor.GetGameWorld_EditorOnly();if(!world||world.GetName()!=='RPG_CreatorDemo')throw new Error('Requires RPG PIE');
const c=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.AkUGCRpgCreatorSubsystem.StaticClass()) as UE.AkUGCRpgCreatorSubsystem;
const r=UE.SubsystemBlueprintLibrary.GetWorldSubsystem(world,UE.AkUGCRpgWorldSubsystem.StaticClass()) as UE.AkUGCRpgWorldSubsystem;
const e=$ref('');if(!r.LoadProjectJson(c.ExportDocumentJson_EditorOnly(),e)||!r.StartProject(e))throw new Error($unref(e));
const s=r.GetSnapshot();console.log('MCP_RESULT:'+JSON.stringify({started:s.bStarted,time:s.ElapsedGameSeconds,timers:s.TimerFirings,pulses:s.Variables.Get('pulses'),completed:s.Variables.Get('completed')}));
