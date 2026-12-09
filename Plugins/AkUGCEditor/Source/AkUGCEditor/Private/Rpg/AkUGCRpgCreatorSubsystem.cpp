#include "Rpg/AkUGCRpgCreatorSubsystem.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Pack/AkUGCLogicPackHasher.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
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
    Document=Candidate;UndoHistory.Reset();RedoHistory.Reset();bOpen=true;++Revision;
    PackIdentity=FAkUGCRpgPackageManifest();ProjectPath.Reset();EnsurePackageIdentity();return true;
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
    ProjectPath=Full;SaveIdentity(Full);
    FString Saved;FAkUGCRpgDocument Readback;
    return AkUGCInputBudget::LoadTextFile(Full,1024*1024,TEXT("RPG document"),Saved,&Error)
        &&FAkUGCRpgDocumentCodec::FromJson(Saved,Readback,&Error);
}
bool UAkUGCRpgCreatorSubsystem::LoadProject(const FString& Path,FString& Error)
{
    FString Json;
    if(!AkUGCInputBudget::LoadTextFile(Path,1024*1024,TEXT("RPG document"),Json,&Error)||!ApplyDocumentJson(Json,Error)){return false;}
    return LoadIdentity(Path);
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

// ---- Distribution ----
FString UAkUGCRpgCreatorSubsystem::IdentityPath(const FString& ProjectPath)
{
    // Keyed by the absolute project path, so two maps never share an identity file by accident.
    const FString Key=FAkUGCLogicPackHasher::Sha256Hex(FPaths::ConvertRelativePathToFull(ProjectPath)).Left(32);
    return FPaths::ProjectSavedDir()/TEXT("Rpg/Identity")/(Key+TEXT(".json"));
}

void UAkUGCRpgCreatorSubsystem::EnsurePackageIdentity()
{
    if(!PackIdentity.PackageId.IsValid()){PackIdentity.PackageId=FGuid::NewGuid();}
    FString Title=PackIdentity.Title.TrimStartAndEnd();
    if(Title.IsEmpty())
    {
        Title=Document.DisplayName.TrimStartAndEnd();
        if(Title.IsEmpty()){Title=TEXT("未命名地图");}
        if(Title.Len()>AkUGCRpgPackLimits::MaxTitleCharacters){Title=Title.Left(AkUGCRpgPackLimits::MaxTitleCharacters);}
    }
    PackIdentity.Title=Title;
    if(PackIdentity.Version<1){PackIdentity.Version=1;}
    PackIdentity.FormatVersion=AkUGCRpgPackLimits::FormatVersion;
}

bool UAkUGCRpgCreatorSubsystem::LoadIdentity(const FString& Path)
{
    ProjectPath=FPaths::ConvertRelativePathToFull(Path);
    PackIdentity=FAkUGCRpgPackageManifest();
    FString Json;
    FString Error;
    // A missing or unreadable identity file only means "first time this map is exported"; it is never an error.
    if(AkUGCInputBudget::LoadTextFile(IdentityPath(ProjectPath),64*1024,TEXT("RPG map identity"),Json,&Error))
    {
        TSharedPtr<FJsonObject> Root;
        if(FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Root)&&Root.IsValid())
        {
            FString Text;
            FGuid Id;
            if(Root->TryGetStringField(TEXT("packageId"),Text)&&FGuid::Parse(Text,Id)){PackIdentity.PackageId=Id;}
            if(Root->TryGetStringField(TEXT("title"),Text)){PackIdentity.Title=Text;}
            if(Root->TryGetStringField(TEXT("author"),Text)){PackIdentity.Author=Text;}
            int32 Version=0;
            if(Root->TryGetNumberField(TEXT("version"),Version)){PackIdentity.Version=Version;}
        }
    }
    EnsurePackageIdentity();
    return true;
}

bool UAkUGCRpgCreatorSubsystem::SaveIdentity(const FString& Path)
{
    if(Path.IsEmpty()){return false;}
    EnsurePackageIdentity();
    const TSharedRef<FJsonObject> Root=MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("packageId"),PackIdentity.PackageId.ToString(EGuidFormats::DigitsWithHyphens).ToLower());
    Root->SetStringField(TEXT("title"),PackIdentity.Title);
    Root->SetStringField(TEXT("author"),PackIdentity.Author);
    Root->SetNumberField(TEXT("version"),PackIdentity.Version);
    FString Json;
    if(!FJsonSerializer::Serialize(Root,TJsonWriterFactory<>::Create(&Json))){return false;}
    const FString Full=IdentityPath(Path);
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Full),true);
    return FFileHelper::SaveStringToFile(Json,*Full,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

FString UAkUGCRpgCreatorSubsystem::GetPackageId() const
{
    return PackIdentity.PackageId.IsValid()?PackIdentity.PackageId.ToString(EGuidFormats::DigitsWithHyphens).ToLower():FString();
}
FString UAkUGCRpgCreatorSubsystem::GetPackageTitle() const{return PackIdentity.Title;}
FString UAkUGCRpgCreatorSubsystem::GetPackageAuthor() const{return PackIdentity.Author;}
int32 UAkUGCRpgCreatorSubsystem::GetPackageVersion() const{return PackIdentity.Version;}

bool UAkUGCRpgCreatorSubsystem::SetPackageIdentity(const FString& Title,const FString& Author,int32 Version,FString& Error)
{
    if(!bOpen){Error=TEXT("请先创建或加载RPG文档。");return false;}
    EnsurePackageIdentity();
    FAkUGCRpgPackageManifest Draft=PackIdentity;
    Draft.Title=Title;
    Draft.Author=Author;
    Draft.Version=Version;
    // Pack validates the identity exactly as the shipping path will, so the panel can show the real message.
    FAkUGCRpgPackage Probe;
    if(!FAkUGCRpgPackageCodec::Pack(Document,Draft,Probe,&Error)){return false;}
    PackIdentity.Title=Draft.Title.TrimStartAndEnd();
    PackIdentity.Author=Draft.Author.TrimStartAndEnd();
    PackIdentity.Version=Draft.Version;
    PackIdentity.ContentHash=Probe.Manifest.ContentHash;
    PackIdentity.SoundAssets=Probe.Manifest.SoundAssets;
    if(!ProjectPath.IsEmpty()){SaveIdentity(ProjectPath);}
    return true;
}

bool UAkUGCRpgCreatorSubsystem::BuildPackage(FAkUGCRpgPackage& OutPackage,FString& Error)
{
    if(!bOpen){Error=TEXT("请先创建或加载RPG文档。");return false;}
    EnsurePackageIdentity();
    if(!FAkUGCRpgPackageCodec::Pack(Document,PackIdentity,OutPackage,&Error)){return false;}
    PackIdentity.ContentHash=OutPackage.Manifest.ContentHash;
    PackIdentity.SoundAssets=OutPackage.Manifest.SoundAssets;
    return true;
}

FString UAkUGCRpgCreatorSubsystem::ExportPackageJson()
{
    FAkUGCRpgPackage Package;
    FString Error,Json;
    if(!BuildPackage(Package,Error)||!FAkUGCRpgPackageCodec::Serialize(Package,Json,&Error)){return FString();}
    return Json;
}

bool UAkUGCRpgCreatorSubsystem::SavePackage(const FString& Path,FString& OutPath,FString& Error)
{
    FAkUGCRpgPackage Package;
    if(!BuildPackage(Package,Error)){return false;}
    FString Full=FPaths::ConvertRelativePathToFull(Path);
    if(!Full.EndsWith(TEXT(".rpkg"))){Full+=TEXT(".rpkg");}
    FString Json;
    if(!FAkUGCRpgPackageCodec::Serialize(Package,Json,&Error)){return false;}
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Full),true);
    if(!FFileHelper::SaveStringToFile(Json,*Full,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {Error=TEXT("写入地图包失败。");return false;}
    FAkUGCRpgPackage Readback;
    if(!FAkUGCRpgPackLibrary::ReadFile(Full,Readback,&Error)){return false;}
    OutPath=Full;
    return true;
}

bool UAkUGCRpgCreatorSubsystem::InstallPackage(FString& OutPath,FString& Error)
{
    FAkUGCRpgPackage Package;
    return BuildPackage(Package,Error)&&FAkUGCRpgPackLibrary::Install(Package,OutPath,&Error);
}

TArray<FAkUGCRpgPackEntry> UAkUGCRpgCreatorSubsystem::ListInstalledPackages()
{
    TArray<FAkUGCRpgPackEntry> Entries;
    FAkUGCRpgPackLibrary::ListInstalled(Entries,nullptr);
    return Entries;
}

FString UAkUGCRpgCreatorSubsystem::DescribeInstalledPackages()
{
    TArray<FAkUGCRpgPackEntry> Entries;
    TArray<FString> Warnings;
    FAkUGCRpgPackLibrary::ListInstalled(Entries,&Warnings);
    TArray<FString> Lines;
    for(const FAkUGCRpgPackEntry& Entry:Entries)
    {
        const FString Author=Entry.Manifest.Author.IsEmpty()?FString(TEXT("匿名")):Entry.Manifest.Author;
        Lines.Add(FString::Printf(TEXT("%s v%d — %s（%s）"),*Entry.Manifest.Title,Entry.Manifest.Version,*Author,
            *Entry.Manifest.PackageId.ToString(EGuidFormats::Digits).Left(8).ToLower()));
    }
    if(!Warnings.IsEmpty()){Lines.Add(FString::Printf(TEXT("另有%d个文件无法读取，已跳过。"),Warnings.Num()));}
    return Lines.IsEmpty()?FString(TEXT("尚未安装任何地图包。")):FString::Join(Lines,TEXT("\n"));
}

bool UAkUGCRpgCreatorSubsystem::UninstallPackage(const FString& PackageId,FString& Error)
{
    FGuid Id;
    if(!FGuid::Parse(PackageId,Id)&&!FGuid::ParseExact(PackageId,EGuidFormats::Digits,Id))
    {Error=TEXT("地图包ID格式无效。");return false;}
    return FAkUGCRpgPackLibrary::Uninstall(Id,&Error);
}
