import * as UE from 'ue';
const editor=UE.EditorSubsystemBlueprintLibrary.GetEditorSubsystem_EditorOnly(UE.UnrealEditorSubsystem.StaticClass()) as UE.UnrealEditorSubsystem;
const world=editor.GetGameWorld_EditorOnly();if(!world||world.GetName()!=='RPG_CreatorDemo')throw new Error('Wrong PIE');
const pc=UE.GameplayStatics.GetPlayerController(world,0) as UE.AkUGCRpgPlayerController;
if(!pc||!pc.IsA(UE.AkUGCRpgPlayerController.StaticClass()))throw new Error('Wrong controller');
pc.RpgRestart();pc.FocusOverviewOn(new UE.Vector(400,0,0));pc.SnapOverviewCamera();
const rpg=UE.SubsystemBlueprintLibrary.GetWorldSubsystem(world,UE.AkUGCRpgWorldSubsystem.StaticClass()) as UE.AkUGCRpgWorldSubsystem;
const s=rpg.GetSnapshot();if(!s.bStarted||s.KillCount!==0||s.Variables.Get('quest_state')!==0)throw new Error('Reset failed');
console.log('MCP_RESULT:'+JSON.stringify({world:world.GetName(),started:s.bStarted,questState:0,kills:0,units:s.Units.Num(),cameraFocus:[400,0,0],readyForUser:true}));
