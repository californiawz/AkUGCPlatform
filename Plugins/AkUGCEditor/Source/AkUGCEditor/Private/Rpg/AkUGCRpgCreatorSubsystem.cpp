#include "Rpg/AkUGCRpgCreatorSubsystem.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Validation/AkUGCInputBudget.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Framework/Docking/TabManager.h"

void UAkUGCRpgCreatorSubsystem::OpenPanel()
{
    FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("AkUGCRpgCreator")));
}

FString UAkUGCRpgCreatorSubsystem::DefaultPath()
{
    return FPaths::ProjectContentDir()/TEXT("Rpg/Examples/VillageRpg.json");
}
bool UAkUGCRpgCreatorSubsystem::NewExample(FString& Error)
{
    const auto Candidate=FAkUGCRpgDocumentCodec::CreateExample();
    if(!FAkUGCRpgDocumentCodec::Validate(Candidate,&Error)){return false;}
    Document=Candidate;UndoHistory.Reset();RedoHistory.Reset();bOpen=true;++Revision;return true;
}
bool UAkUGCRpgCreatorSubsystem::ApplyDocument(const FAkUGCRpgDocument& Candidate,FString& Error)
{
    if(!FAkUGCRpgDocumentCodec::Validate(Candidate,&Error)){return false;}
    if(bOpen){UndoHistory.Add(Document);if(UndoHistory.Num()>100){UndoHistory.RemoveAt(0);}}
    RedoHistory.Reset();Document=Candidate;bOpen=true;++Revision;return true;
}
bool UAkUGCRpgCreatorSubsystem::ApplyDocumentJson(const FString& Json,FString& Error)
{
    FAkUGCRpgDocument Candidate;
    return FAkUGCRpgDocumentCodec::FromJson(Json,Candidate,&Error)&&ApplyDocument(Candidate,Error);
}
FString UAkUGCRpgCreatorSubsystem::ExportDocumentJson() const
{
    FString Json,Error;
    if(bOpen){FAkUGCRpgDocumentCodec::ToJson(Document,Json,&Error);}
    return Json;
}
bool UAkUGCRpgCreatorSubsystem::SaveProject(const FString& Path,FString& Error)
{
    if(!bOpen){Error=TEXT("No RPG document open.");return false;}
    FString Json;if(!FAkUGCRpgDocumentCodec::ToJson(Document,Json,&Error)){return false;}
    // This is a local-author editor action, never an action available to untrusted triggers.
    const FString Full=FPaths::ConvertRelativePathToFull(Path);
    if(!Full.EndsWith(TEXT(".json"))){Error=TEXT("RPG document must be saved as .json.");return false;}
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Full),true);
    if(!FFileHelper::SaveStringToFile(Json,*Full,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {Error=TEXT("Failed to save RPG document.");return false;}
    FString Saved;FAkUGCRpgDocument Readback;
    return AkUGCInputBudget::LoadTextFile(Full,1024*1024,TEXT("RPG document"),Saved,&Error)
        &&FAkUGCRpgDocumentCodec::FromJson(Saved,Readback,&Error);
}
bool UAkUGCRpgCreatorSubsystem::LoadProject(const FString& Path,FString& Error)
{
    FString Json;
    return AkUGCInputBudget::LoadTextFile(Path,1024*1024,TEXT("RPG document"),Json,&Error)&&ApplyDocumentJson(Json,Error);
}
bool UAkUGCRpgCreatorSubsystem::Undo()
{
    if(UndoHistory.IsEmpty()){return false;}
    RedoHistory.Add(Document);Document=UndoHistory.Pop();++Revision;return true;
}
bool UAkUGCRpgCreatorSubsystem::Redo()
{
    if(RedoHistory.IsEmpty()){return false;}
    UndoHistory.Add(Document);Document=RedoHistory.Pop();++Revision;return true;
}
bool UAkUGCRpgCreatorSubsystem::DebugExampleRun(TArray<FAkUGCRpgDebugStep>& OutTrace,FString& Summary,FString& Error) const
{
    OutTrace.Reset();Summary.Reset();
    if(!bOpen){Error=TEXT("请先创建或加载RPG文档。");return false;}
    FAkUGCRpgRuntime Test;
    if(!Test.Load(Document,&Error)||!Test.Start(&Error)){return false;}
    // Tracing only records; it never changes which actions run or what they compute.
    Test.SetDebugTraceEnabled(true);
    auto Step=[&Test,&Error](bool bOk){if(!bOk){Test.SetDebugTraceEnabled(false);}return bOk;};
    if(!Step(Test.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error))){return false;}
    for(const FName Target:{FName(TEXT("wolf_1")),FName(TEXT("wolf_2")),FName(TEXT("wolf_3"))})
    {
        if(!Step(Test.Damage(TEXT("hero"),Target,100000,&Error))){return false;}
    }
    if(!Step(Test.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error))){return false;}
    const auto S=Test.GetSnapshot();
    OutTrace=S.DebugTrace;
    Summary=FString::Printf(TEXT("调试运行完成：轨迹%d步（上限%d步保留最新）；quest_state=%d，kills=%d，gold=%d；执行动作%d。"),
        OutTrace.Num(),AkUGCRpgLimits::MaxDebugTraceSteps,S.Variables.FindRef(TEXT("quest_state")),S.Variables.FindRef(TEXT("kills")),
        S.Variables.FindRef(TEXT("gold")),S.ExecutedActions);
    return true;
}

FString UAkUGCRpgCreatorSubsystem::TestExampleMechanisms() const
{
    if(!bOpen){return TEXT("请先创建或加载RPG文档。");}
    FAkUGCRpgRuntime Test;FString Error;
    if(!Test.Load(Document,&Error)||!Test.Start(&Error)){return Error;}
    // Explicit example scenario, not part of the generic runtime: execute the same primitives a player uses.
    if(!Test.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error)){return Error;}
    for(const FName Target:{FName(TEXT("wolf_1")),FName(TEXT("wolf_2")),FName(TEXT("wolf_3"))})
    {
        if(!Test.Damage(TEXT("hero"),Target,100000,&Error)){return Error;}
    }
    if(!Test.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error)){return Error;}
    const auto S=Test.GetSnapshot();
    return FString::Printf(TEXT("隔离机制测试：quest_state=%d，kills=%d，gold=%d，token=%d；执行动作%d。示例测试不改变当前文档或PIE。"),
        S.Variables.FindRef(TEXT("quest_state")),S.Variables.FindRef(TEXT("kills")),S.Variables.FindRef(TEXT("gold")),S.Inventory.FindRef(TEXT("token")),S.ExecutedActions);
}
