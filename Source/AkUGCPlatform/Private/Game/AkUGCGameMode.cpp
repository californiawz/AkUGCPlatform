#include "Game/AkUGCGameMode.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Command/AkUGCCommandExecutor.h"
#include "Document/AkUGCDocument.h"
#include "Game/AkUGCGameState.h"
#include "Game/AkUGCGreyValleyLayout.h"
#include "Game/AkUGCOrcCitadelLayout.h"
#include "Game/AkUGCHUD.h"
#include "Pack/AkUGCLogicPack.h"
#include "Pack/AkUGCLogicPackLoader.h"
#include "Pack/AkUGCWorkLibrary.h"
#include "Release/AkUGCRuntimeObservation.h"
#include "Release/AkUGCServerReleasePin.h"
#include "Prefab/AkUGCOfficialPrefabCatalog.h"
#include "Prefab/AkUGCPrefabRegistry.h"
#include "Scene/AkUGCSceneRuntime.h"
#include "Session/AkUGCDocumentRuntimeSession.h"
#include "Game/AkUGCPlayerController.h"
#include "Template/AkUGCTowerDefenseBot.h"
#include "Template/AkUGCTowerDefenseTemplate.h"
#include "Validation/AkUGCDocumentValidator.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/GameSession.h"
#include "Engine/NetConnection.h"

AAkUGCGameMode::AAkUGCGameMode()
{
    GameStateClass = AAkUGCGameState::StaticClass();
    HUDClass = AAkUGCHUD::StaticClass();
    PlayerControllerClass = AAkUGCPlayerController::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
}

AAkUGCGameMode::~AAkUGCGameMode()
{
    delete RuntimeObservation;
    RuntimeObservation = nullptr;
}

void AAkUGCGameMode::BeginPlay()
{
    Super::BeginPlay();
    if (bServerReleasePinRequired)
    {
        StartServerReleasePin();
        return;
    }
    FString PackPath;
    if (bRoomLoadFailed) { return; }
    if (bRoomMode)
    {
        FString Error;
        const bool bPrepared = HasPreparedProject() ? PrepareRoomProject(PreparedDocument, &Error) : PrepareDefaultSoloProject(&Error);
        if (!bPrepared) { UE_LOG(LogTemp, Error, TEXT("Room preparation failed: %s"), *Error); }
        return;
    }
    if (!IsRunningDedicatedServer() && GetNetMode() == NM_Standalone && !Session
        && (bLocalOverride || !FParse::Value(FCommandLine::Get(), TEXT("LogicPack="), PackPath)))
    {
        FString Error;
        if (!PrepareDefaultSoloProject(&Error)) { UE_LOG(LogTemp, Error, TEXT("Solo preparation failed: %s"), *Error); }
    }
}

bool AAkUGCGameMode::PrepareDefaultSoloProject(FString* OutError)
{
    FAkUGCPrefabRegistry Registry;
    FAkUGCProjectDocument Document;
    if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, OutError)) { return false; }
    // 兽族城堡：中心防守、四面来敌的 War3 经典塔防布局。
    if (AkUGCorcCitadel::IsOrcCitadelMap(GetWorld()))
    {
        if (!AkUGCorcCitadel::BuildDocument(Registry, Document, OutError)) { return false; }
        return bRoomMode ? PrepareRoomProject(Document, OutError) : PrepareSoloProject(Document, OutError);
    }
    // 灰谷隘口关卡：玩家手动建塔的蛇形单路三波布局。
    if (AkUGCGreyValley::IsGreyValleyMap(GetWorld()))
    {
        if (!AkUGCGreyValley::BuildDocument(Registry, Document, OutError)) { return false; }
        return bRoomMode ? PrepareRoomProject(Document, OutError) : PrepareSoloProject(Document, OutError);
    }
    if (!FAkUGCTowerDefenseTemplate::CreateDefaultDocument(Registry, Document, OutError)) { return false; }
    // 默认关卡 /Game/Maps/Phase0 的战场布局（厘米）：
    //   主路沿 X 轴自西向东，主堡 K2_castle 位于 (8200, 0)，敌人从西端入口 (-7850, 0) 进场；
    //   四座塔南北交替守在路侧：T1(-6200,-1750) T2(-3000,1750) T3(1200,-1800) T4(4600,1800)。
    // 模板自带的 1500x1000 演示场地与关卡尺度不一致，这里按关卡重建进攻路线、塔位与出生点，
    // 让白模玩法实体与美术布局处在同一坐标系。
    FAkUGCSceneDocument& Scene = Document.Scenes[0];
    Scene.Entities.RemoveAll([](const FAkUGCEntityRecord& Entity)
    {
        return Entity.PrefabId == TEXT("official.tower.basic")
            || Entity.PrefabId == TEXT("official.gameplay.path_node")
            || Entity.PrefabId == TEXT("official.environment.ground");
    });

    const FVector BaseLocation(8200.0, 0.0, 0.0);
    const FVector GoalLocation(8000.0, 0.0, 0.0);
    const FVector SpawnLocation(-7850.0, 0.0, 0.0);
    for (FAkUGCEntityRecord& Entity : Scene.Entities)
    {
        if (Entity.PrefabId == TEXT("official.gameplay.base")) { Entity.Transform = FTransform(BaseLocation); }
        else if (Entity.PrefabId == TEXT("official.gameplay.goal")) { Entity.Transform = FTransform(GoalLocation); }
        else if (Entity.PrefabId == TEXT("official.gameplay.enemy_spawn")) { Entity.Transform = FTransform(SpawnLocation); }
    }

    // 进攻路线：沿主路面自西向东，Y 在路面宽度内小幅折返，形成可读的行军线。
    const FVector PathPoints[] = {
        FVector(-7850.0, 0.0, 0.0),
        FVector(-6200.0, -350.0, 0.0),
        FVector(-4600.0, 300.0, 0.0),
        FVector(-3000.0, 450.0, 0.0),
        FVector(-1200.0, -250.0, 0.0),
        FVector(1200.0, -450.0, 0.0),
        FVector(3200.0, 250.0, 0.0),
        FVector(4600.0, 600.0, 0.0),
        FVector(6600.0, 250.0, 0.0),
        FVector(8000.0, 0.0, 0.0),
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(PathPoints); ++Index)
    {
        FAkUGCEntityRecord Node;
        if (!Registry.CreateEntityRecord(TEXT("official.gameplay.path_node"), FGuid::NewGuid(),
            FTransform(PathPoints[Index]), Node, OutError)) { return false; }
        FAkUGCValue& Order = Node.Components[0].Properties.FindChecked(TEXT("order"));
        Order.Type = EAkUGCValueType::Integer;
        Order.IntegerValue = Index;
        Scene.Entities.Add(MoveTemp(Node));
    }

    // 塔位与四座美术塔一一对应，射程覆盖主路。
    const FVector SlotLocations[] = {
        FVector(-6200.0, -1750.0, 0.0),
        FVector(-3000.0, 1750.0, 0.0),
        FVector(1200.0, -1800.0, 0.0),
        FVector(4600.0, 1800.0, 0.0),
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(SlotLocations); ++Index)
    {
        FAkUGCEntityRecord Slot;
        if (!Registry.CreateEntityRecord(TEXT("official.gameplay.tower_slot"), FGuid(0xB0700001 + Index, 0, 0, 0),
            FTransform(SlotLocations[Index]), Slot, OutError)) { return false; }
        Scene.Entities.Add(MoveTemp(Slot));
    }
    return bRoomMode ? PrepareRoomProject(Document, OutError) : PrepareSoloProject(Document, OutError);
}

bool AAkUGCGameMode::PrepareSoloProject(const FAkUGCProjectDocument& Document, FString* OutError)
{
    if (!HasAuthority() || bRoomMode || GetNetMode() != NM_Standalone || Session)
    {
        if (OutError) { *OutError = TEXT("Solo preparation requires an idle standalone world."); }
        return false;
    }
    return PrepareProject(Document, OutError);
}

bool AAkUGCGameMode::PrepareLibraryWork(const FGuid& ReleaseId, const FString& LibraryDirectory, FString* OutError)
{
    if (!HasAuthority() || bRoomMode || GetNetMode() != NM_Standalone || Session)
    { if (OutError) { *OutError = TEXT("仅允许空闲单人世界选择作品。"); } return false; }
    const auto Loaded = FAkUGCWorkLibrary(LibraryDirectory).Load(ReleaseId);
    if (!Loaded.bSucceeded) { if (OutError) { *OutError = Loaded.ErrorMessage; } return false; }
    return PrepareSoloProject(Loaded.Pack.Document, OutError);
}

bool AAkUGCGameMode::PrepareProject(const FAkUGCProjectDocument& Document, FString* OutError)
{
    FAkUGCPrefabRegistry Registry;
    FAkUGCTowerDefenseParameters Parameters;
    if (Document.Scenes.Num() != 1 || !FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, OutError)
        || !FAkUGCTowerDefenseTemplate::ReadParameters(Document, Document.Scenes[0].SceneId, Parameters, OutError)
        || !FAkUGCTowerDefenseTemplate::ValidateDocumentBudgets(Document, Registry, OutError)) { return false; }
    TUniquePtr<FAkUGCSceneRuntime> Preview = MakeUnique<FAkUGCSceneRuntime>(GetWorld());
    if (!Preview->LoadScene(Document.Scenes[0], Registry, OutError)) { return false; }
    SceneRuntime.Reset();
    SceneRuntime = MoveTemp(Preview);
    PreparedDocument = Document;
    BotTowerCount = 0;
    if (AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>())
    {
        State->ResetForPreparation();
        State->ProjectBaseHealth(Parameters.BaseMaxHealth, Parameters.BaseMaxHealth);
        State->InitializeResources(Parameters.InitialResources);
    }
    return true;
}

bool AAkUGCGameMode::StartSoloMatch(FString* OutError)
{
    AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>();
    if (!HasAuthority() || bRoomMode || GetNetMode() != NM_Standalone || Session
        || !State || State->GetMatchFlow() != EAkUGCMatchFlow::Preparation || PreparedDocument.Scenes.Num() != 1)
    {
        if (OutError) { *OutError = TEXT("Start requires a prepared standalone match."); }
        return false;
    }
    if (!StartPreparedMatch(OutError)) { return false; }
    bSoloSession = true;
    return true;
}

bool AAkUGCGameMode::TogglePlayerBuildSlot(int32 SlotIndex, bool& bOutBuilt, FString* OutError)
{
    bOutBuilt = false;
    const AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>();
    if (!HasAuthority() || bRoomMode || GetNetMode() != NM_Standalone || Session
        || !State || State->GetMatchFlow() != EAkUGCMatchFlow::Preparation || PreparedDocument.Scenes.Num() != 1)
    {
        if (OutError) { *OutError = TEXT("Build requires solo preparation."); }
        return false;
    }
    FAkUGCPrefabRegistry Registry;
    if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, OutError)) { return false; }
    FAkUGCProjectDocument Candidate = PreparedDocument;
    const bool bOrcCitadel = AkUGCorcCitadel::IsOrcCitadelMap(GetWorld());
    const int32 Cost = bOrcCitadel ? AkUGCorcCitadel::TowerCost : AkUGCGreyValley::TowerCost;
    const double Range = bOrcCitadel ? AkUGCorcCitadel::TowerAttackRange : AkUGCGreyValley::TowerAttackRange;
    const double Damage = bOrcCitadel ? AkUGCorcCitadel::TowerAttackDamage : AkUGCGreyValley::TowerAttackDamage;
    if (!AkUGCGreyValley::TogglePlayerTower(Candidate, SlotIndex, Registry, bOutBuilt, Cost, Range, Damage, OutError)) { return false; }
    return PrepareSoloProject(Candidate, OutError);
}

bool AAkUGCGameMode::StartPreparedMatch(FString* OutError)
{
    AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>();
    if (!HasAuthority() || Session || !State || PreparedDocument.Scenes.Num() != 1) { return false; }
    FAkUGCPrefabRegistry Registry;
    FAkUGCCommandTransaction Transaction;
    int32 Count = 0;
    if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, OutError)) { return false; }
    FAkUGCProjectDocument Candidate = PreparedDocument;
    // 灰谷隘口与兽族城堡由玩家手动建塔，不让 Bot 代建。
    if (!AkUGCGreyValley::IsPlayerBuildMap(GetWorld()))
    {
        if (!FAkUGCTowerDefenseBot::BuildPreparationTransaction(PreparedDocument, Registry, Transaction, Count, OutError)) { return false; }
        if (!FAkUGCCommandExecutor::Apply(Candidate, Transaction).bSucceeded) { return false; }
    }
    SceneRuntime.Reset();
    State->ResetForPreparation();
    bHasProjectedState = false;
    if (!InitializeSessionInternal(Candidate, OutError))
    {
        FString RestoreError;
        PrepareProject(PreparedDocument, &RestoreError);
        return false;
    }
    BotTowerCount = Count;
    State->ProjectMatchFlow(EAkUGCMatchFlow::Playing);
    return true;
}

bool AAkUGCGameMode::ReturnToPreparation(FString* OutError)
{
    if (!HasAuthority() || bRoomMode || !HasPreparedProject() || (Session && !bSoloSession)
        || GetNetMode() != NM_Standalone)
    {
        if (OutError) { *OutError = TEXT("Return requires a local solo project."); }
        return false;
    }
    Session.Reset();
    SceneRuntime.Reset();
    PrefabRegistry.Reset();
    ScoreAccumulator.Initialize(0);
    bHasProjectedState = false;
    return PrepareSoloProject(PreparedDocument, OutError);
}

void AAkUGCGameMode::PublishRoom()
{
    if (AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>()) { State->ProjectRoomMembers(RoomRoster.GetMembers()); }
}

void AAkUGCGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
    Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
    if (bRoomLoadFailed) { ErrorMessage = TEXT("RoomUnavailable"); }
    else if (bRoomMode && RoomRoster.GetMembers().Num() >= FAkUGCRoomRoster::MaxMembers) { ErrorMessage = TEXT("RoomFull"); }
    if (ErrorMessage.IsEmpty())
    {
        const FString PinError = GetServerReleaseJoinError(Options);
        if (!PinError.IsEmpty()) { ErrorMessage = PinError; }
    }
}

void AAkUGCGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    if (!bRoomMode) { return; }
    const int32 Id = RoomRoster.Join(GetNetMode() == NM_ListenServer && NewPlayer->IsLocalController());
    if (Id == 0)
    {
        if (!GameSession || !GameSession->KickPlayer(NewPlayer, FText::FromString(TEXT("RoomFull"))))
        {
            if (UNetConnection* Connection = NewPlayer->GetNetConnection()) { Connection->Close(); }
            NewPlayer->Destroy();
        }
        return;
    }
    RoomPlayerIds.Add(NewPlayer, Id);
    if (AAkUGCPlayerController* Controller = Cast<AAkUGCPlayerController>(NewPlayer)) { Controller->SetRoomMemberId(Id); }
    PublishRoom();
    UE_LOG(LogTemp, Display, TEXT("[AkUGCRoom] Joined Id=%d Members=%d"), Id, RoomRoster.GetMembers().Num());
}

void AAkUGCGameMode::Logout(AController* Exiting)
{
    if (APlayerController* Player = Cast<APlayerController>(Exiting))
    {
        if (const int32* Id = RoomPlayerIds.Find(Player))
        {
            const int32 RemovedId = *Id;
            RoomRoster.Leave(RemovedId); RoomPlayerIds.Remove(Player); PublishRoom();
            UE_LOG(LogTemp, Display, TEXT("[AkUGCRoom] Left Id=%d Members=%d"), RemovedId, RoomRoster.GetMembers().Num());
        }
    }
    Super::Logout(Exiting);
}

bool AAkUGCGameMode::PrepareRoomProject(const FAkUGCProjectDocument& Document, FString* OutError)
{
    if (!HasAuthority() || !bRoomMode || bRoomLoadFailed || Session) { return false; }
    if (!PrepareProject(Document, OutError)) { return false; }
    RoomRoster.ResetReady();
    PublishRoom();
    return true;
}

bool AAkUGCGameMode::SetMemberReady(APlayerController* Player, bool bReady)
{
    const int32* Id = RoomPlayerIds.Find(Player);
    const AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>();
    if (!bRoomMode || !Id || !State || State->GetMatchFlow() != EAkUGCMatchFlow::Preparation) { return false; }
    const bool Result = RoomRoster.SetReady(*Id, bReady);
    PublishRoom();
    return Result;
}

bool AAkUGCGameMode::StartRoomMatch(APlayerController* Player)
{
    const int32* Id = RoomPlayerIds.Find(Player);
    const AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>();
    if (!bRoomMode || !Id || !State || State->GetMatchFlow() != EAkUGCMatchFlow::Preparation || !RoomRoster.CanStart(*Id))
    {
        UE_LOG(LogTemp, Display, TEXT("[AkUGCRoom] StartRejected Id=%d"), Id ? *Id : 0);
        return false;
    }
    FString Error;
    if (!StartPreparedMatch(&Error)) { UE_LOG(LogTemp, Warning, TEXT("Room start failed: %s"), *Error); return false; }
    bRoomSession = true;
    UE_LOG(LogTemp, Display, TEXT("[AkUGCRoom] Started Members=%d Round=%d"), RoomRoster.GetMembers().Num(), State->GetRoundId());
    return true;
}

bool AAkUGCGameMode::ReturnRoomToPreparation(APlayerController* Player)
{
    const int32* Id = RoomPlayerIds.Find(Player);
    const AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>();
    if (!bRoomMode || !bRoomSession || !Id || !RoomRoster.IsHost(*Id) || !State
        || State->GetMatchFlow() != EAkUGCMatchFlow::Settlement) { return false; }
    Session.Reset(); SceneRuntime.Reset(); PrefabRegistry.Reset();
    bHasProjectedState = false;
    bRoomSession = false;
    return PrepareRoomProject(PreparedDocument);
}

bool AAkUGCGameMode::InitializeAuthoritySession(FAkUGCProjectDocument& Document, FString* OutError)
{
    if (bRoomMode) { if (OutError) { *OutError = TEXT("Room sessions must pass host and readiness gates."); } return false; }
    return InitializeSessionInternal(Document, OutError);
}

bool AAkUGCGameMode::InitializeSessionInternal(FAkUGCProjectDocument& Document, FString* OutError)
{
    if (Session.IsValid())
    {
        if (OutError)
        {
            *OutError = TEXT("Authority session is already initialized.");
        }
        return false;
    }

    UWorld* World = GetWorld();
    if (!World)
    {
        if (OutError)
        {
            *OutError = TEXT("GameMode has no world.");
        }
        return false;
    }

    if (Document.Scenes.IsEmpty())
    {
        if (OutError)
        {
            *OutError = TEXT("Document contains no scene.");
        }
        return false;
    }

    const FAkUGCSceneDocument& Scene = Document.Scenes[0];

    SceneRuntime = MakeUnique<FAkUGCSceneRuntime>(World);
    PrefabRegistry = MakeUnique<FAkUGCPrefabRegistry>();
    if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(*PrefabRegistry, OutError))
    {
        SceneRuntime.Reset();
        PrefabRegistry.Reset();
        return false;
    }

    Session = MakeUnique<FAkUGCDocumentRuntimeSession>(
        *SceneRuntime,
        *PrefabRegistry,
        Scene.SceneId,
        EAkUGCRuntimeSessionMode::PlayAuthority);

    const FAkUGCCommandExecutionResult Result = Session->Initialize(Document);
    if (!Result.bSucceeded)
    {
        if (OutError)
        {
            *OutError = Result.ErrorMessage;
        }
        Session.Reset();
        PrefabRegistry.Reset();
        SceneRuntime.Reset();
        return false;
    }

    bSoloSession = false;
    ScoreAccumulator.Initialize(Scene.Ruleset.InitialResources);
    ProjectStateToGameState(GetWorld()->GetGameState<AAkUGCGameState>());
    return true;
}

bool AAkUGCGameMode::LoadAndInitializeAuthoritySession(
    const FString& PackFilePath,
    const FString& TrustedPublicKeyHex,
    FString* OutError)
{
    if (Session.IsValid())
    {
        if (OutError)
        {
            *OutError = TEXT("Authority session is already initialized.");
        }
        return false;
    }

    const FAkUGCLogicPackLoadResult LoadResult =
        FAkUGCLogicPackLoader::LoadVerifiedFromFile(PackFilePath, TrustedPublicKeyHex);
    if (!LoadResult.bSucceeded)
    {
        if (OutError)
        {
            *OutError = LoadResult.ErrorMessage;
        }
        return false;
    }

    FAkUGCProjectDocument Document = LoadResult.Pack.Document;
    return InitializeAuthoritySession(Document, OutError);
}

bool AAkUGCGameMode::HasAuthoritySession() const
{
    return Session.IsValid();
}

bool AAkUGCGameMode::HasPinnedServerRelease() const
{
    return ServerReleasePin.IsValid() && ServerReleasePin->IsPinned();
}

FString AAkUGCGameMode::GetServerReleaseJoinError(const FString& Options) const
{
    if (!bServerReleasePinRequired)
    {
        return FString();
    }
    if (!ServerReleasePin.IsValid())
    {
        return TEXT("ReleaseNotPinned");
    }
    return ServerReleasePin->GetJoinError(Options);
}

bool AAkUGCGameMode::ActivatePinnedServerRelease(FString* OutError)
{
    if (!ServerReleasePin.IsValid() || !ServerReleasePin->IsPinned() || bServerPinSessionStarted)
    {
        if (OutError) { *OutError = TEXT("ReleaseNotPinned"); }
        return false;
    }
    FAkUGCProjectDocument Document;
    FString Error;
    if (!ServerReleasePin->MaterializeDocument(Document, Error)
        || !InitializeAuthoritySession(Document, &Error))
    {
        ServerReleasePin->FailClosed(TEXT("session_init"), Error);
        if (OutError) { *OutError = Error.IsEmpty() ? TEXT("session_init") : Error; }
        return false;
    }
    bServerPinSessionStarted = true;
    const FAkUGCServerReleasePinRecord& Record = ServerReleasePin->GetRecord();
    if (AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>())
    {
        State->ProjectServerReleasePin(Record.ReleaseId, Record.ContentHash);
    }
    UE_LOG(
        LogTemp,
        Display,
        TEXT("[AkUGCServerPin] Pinned Release=%s ContentHash=%s"),
        *Record.ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower),
        *Record.ContentHash);
    if (RuntimeObservation)
    {
        RuntimeObservation->ReportLoad(Record.ReleaseId);
        RuntimeObservation->OpenSession(Record.ReleaseId);
    }
    return true;
}

void AAkUGCGameMode::StartServerReleasePin()
{
    ServerReleasePin = MakeUnique<FAkUGCServerReleasePin>();
    if (!RuntimeObservation)
    {
        RuntimeObservation = new FAkUGCRuntimeObservation();
    }
    RuntimeObservation->Configure(ServerPinBaseUrl, ServerPinToken);
    RuntimeObservation->NoteLoadStarted();
    if (bServerPinAmbiguous)
    {
        ServerReleasePin->FailClosed(
            TEXT("ambiguous_source"),
            TEXT("Server pin cannot combine LogicPack or room mode."));
        SecureResetServerPinToken();
        UE_LOG(LogTemp, Error, TEXT("[AkUGCServerPin] Failed Code=ambiguous_source"));
        return;
    }
    FString Error;
    if (!ServerReleasePin->Begin(
            ServerPinBaseUrl,
            ServerPinToken,
            ServerPinReleaseId,
            ServerPinTrustedKey,
            ServerPinLibrary,
            Error))
    {
        const FString Detail = ServerReleasePin->GetDetail();
        ServerReleasePin->FailClosed(Error.IsEmpty() ? TEXT("start_failed") : Error, Detail);
        UE_LOG(LogTemp, Error, TEXT("[AkUGCServerPin] Failed Code=%s Detail=%s"), *Error, *Detail);
    }
    SecureResetServerPinToken();
}

#if WITH_DEV_AUTOMATION_TESTS
void AAkUGCGameMode::AdoptPinnedServerReleaseForTest(
    const FGuid& ReleaseId,
    const FGuid& ProjectId,
    const FString& ContentHash,
    const FString& ArtifactSha256,
    const FString& LibraryDirectory)
{
    bServerReleasePinRequired = true;
    ServerReleasePin = MakeUnique<FAkUGCServerReleasePin>();
    FAkUGCServerReleasePinRecord Record;
    Record.ReleaseId = ReleaseId;
    Record.ProjectId = ProjectId;
    Record.ContentHash = ContentHash;
    Record.ArtifactSha256 = ArtifactSha256;
    Record.LibraryDirectory = LibraryDirectory;
    ServerReleasePin->SealPinnedForTest(Record);
}
#endif

void AAkUGCGameMode::SecureResetServerPinToken()
{
    auto ResetSecret = [](FString& Value)
    {
        TArray<TCHAR>& Characters = Value.GetCharArray();
        if (!Characters.IsEmpty())
        {
            FMemory::Memzero(Characters.GetData(), Characters.Num() * sizeof(TCHAR));
        }
        Value.Reset();
    };
    ResetSecret(ServerPinToken);
    ResetSecret(ServerPinTrustedKey);
}

void AAkUGCGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    bLocalOverride = GetNetMode() == NM_Standalone && !IsRunningDedicatedServer()
        && (UGameplayStatics::ParseOption(Options, TEXT("local")) == TEXT("1")
            || UGameplayStatics::HasOption(Options, TEXT("closed")) || UGameplayStatics::HasOption(Options, TEXT("failed")));
    bRoomMode = !bLocalOverride && (FParse::Param(FCommandLine::Get(), TEXT("AkUGCRoom"))
        || UGameplayStatics::ParseOption(Options, TEXT("room")) == TEXT("1"));
    bServerReleasePinRequired = FParse::Param(FCommandLine::Get(), TEXT("AkUGCServerPin"));
    if (bServerReleasePinRequired)
    {
        FString LogicPackPath;
        bServerPinAmbiguous = bRoomMode
            || FParse::Value(FCommandLine::Get(), TEXT("LogicPack="), LogicPackPath);
        FParse::Value(FCommandLine::Get(), TEXT("RegistryBase="), ServerPinBaseUrl);
        FParse::Value(FCommandLine::Get(), TEXT("RegistryToken="), ServerPinToken);
        FParse::Value(FCommandLine::Get(), TEXT("RegistryRelease="), ServerPinReleaseId);
        FParse::Value(FCommandLine::Get(), TEXT("WorkTrustedKey="), ServerPinTrustedKey);
        FParse::Value(FCommandLine::Get(), TEXT("WorkLibrary="), ServerPinLibrary);
        return;
    }
    if (bLocalOverride) { return; }
    if (bRoomMode)
    {
        FString Path, Key;
        if (FParse::Value(FCommandLine::Get(), TEXT("LogicPack="), Path))
        {
            FParse::Value(FCommandLine::Get(), TEXT("LogicPackKey="), Key);
            const auto Loaded = FAkUGCLogicPackLoader::LoadVerifiedFromFile(Path, Key);
            if (!Loaded.bSucceeded) { bRoomLoadFailed = true; ErrorMessage = Loaded.ErrorMessage; return; }
            PreparedDocument = Loaded.Pack.Document;
        }
        return;
    }

    // 服务器权威端启动时，从命令行解析并自动加载签名 Logic Pack：
    //   -LogicPack=<path>  发布包 JSON 文件路径
    //   -LogicPackKey=<hex>  可信公钥（十六进制）
    FString LogicPackPath;
    if (FParse::Value(FCommandLine::Get(), TEXT("LogicPack="), LogicPackPath))
    {
        FString LogicPackKey;
        FParse::Value(FCommandLine::Get(), TEXT("LogicPackKey="), LogicPackKey);

        FString LoadError;
        if (!LoadAndInitializeAuthoritySession(LogicPackPath, LogicPackKey, &LoadError))
        {
            UE_LOG(LogTemp, Error,
                TEXT("[AkUGC] Authority Logic Pack load failed for '%s': %s"),
                *LogicPackPath, *LoadError);
        }
        else
        {
            UE_LOG(LogTemp, Log,
                TEXT("[AkUGC] Authority Logic Pack loaded: %s"), *LogicPackPath);
        }
    }
}

void AAkUGCGameMode::ProjectStateToGameState(AAkUGCGameState* InGameState)
{
    if (!HasAuthority() || !InGameState || !Session.IsValid() || !SceneRuntime.IsValid())
    {
        return;
    }

    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    UAkUGCLogicRuntimeSubsystem* Logic = World->GetSubsystem<UAkUGCLogicRuntimeSubsystem>();
    if (!Logic)
    {
        return;
    }

    const FAkUGCWaveRuntimeSnapshot Snapshot = Logic->GetWaveRuntimeState();

    // 忽略逐帧变化的瞬态字段（SecondsUntilNextBoundary），仅在离散状态变化时投影波次快照。
    const bool bWaveChanged = !bHasProjectedState
        || Snapshot.State != LastProjectedWaveSnapshot.State
        || Snapshot.Result != LastProjectedWaveSnapshot.Result
        || Snapshot.CurrentWaveIndex != LastProjectedWaveSnapshot.CurrentWaveIndex
        || Snapshot.CurrentWaveId != LastProjectedWaveSnapshot.CurrentWaveId
        || Snapshot.TotalWaveCount != LastProjectedWaveSnapshot.TotalWaveCount;
    if (bWaveChanged)
    {
        InGameState->ProjectWaveSnapshot(Snapshot);
        LastProjectedWaveSnapshot = Snapshot;
    }

    const double BaseCurrent = SceneRuntime->GetBaseCurrentHealth();
    const double BaseMaximum = SceneRuntime->GetBaseMaximumHealth();
    if (!bHasProjectedState
        || BaseCurrent != LastProjectedBaseHealthCurrent
        || BaseMaximum != LastProjectedBaseHealthMaximum)
    {
        InGameState->ProjectBaseHealth(BaseCurrent, BaseMaximum);
        LastProjectedBaseHealthCurrent = BaseCurrent;
        LastProjectedBaseHealthMaximum = BaseMaximum;
    }

    const int32 EnemyCount = SceneRuntime->GetActiveEnemyMovementCount();
    if (!bHasProjectedState || EnemyCount != LastProjectedActiveEnemyCount)
    {
        InGameState->ProjectActiveEnemyCount(EnemyCount);
        LastProjectedActiveEnemyCount = EnemyCount;
    }

    ScoreAccumulator.Update(Logic->GetSpawnedEntities(), Logic->GetDeathEvents(), Snapshot.Result, BaseCurrent, BaseMaximum);
    FAkUGCTowerDefenseScoreSnapshot Score = ScoreAccumulator.GetSnapshot();
    Score.RoundId = InGameState->GetRoundId();
    InGameState->ProjectScoreSnapshot(Score);
    InGameState->ProjectMatchFlow(ScoreAccumulator.GetSnapshot().bSettled ? EAkUGCMatchFlow::Settlement : EAkUGCMatchFlow::Playing);
    bHasProjectedState = true;
}

void AAkUGCGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (ServerReleasePin.IsValid())
    {
        ServerReleasePin->Poll();
        if (!bServerPinSessionStarted && ServerReleasePin->IsPinned())
        {
            FString PinError;
            if (!ActivatePinnedServerRelease(&PinError))
            {
                UE_LOG(LogTemp, Error, TEXT("[AkUGCServerPin] Session init failed: %s"), *PinError);
            }
        }
    }
    if (RuntimeObservation)
    {
        RuntimeObservation->Poll();
        const AAkUGCGameState* ObservedState = GetWorld()
            ? GetWorld()->GetGameState<AAkUGCGameState>()
            : nullptr;
        if (!bSessionObservationQueued
            && bServerPinSessionStarted
            && ServerReleasePin.IsValid()
            && ServerReleasePin->IsPinned()
            && ObservedState
            && ObservedState->GetScoreSnapshot().bSettled
            && RuntimeObservation->ReportSessionCompleted(
                ServerReleasePin->GetRecord().ReleaseId))
        {
            bSessionObservationQueued = true;
        }
    }

    if (Session.IsValid())
    {
        ProjectStateToGameState(GetWorld()->GetGameState<AAkUGCGameState>());
    }
}

void AAkUGCGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (ServerReleasePin.IsValid())
    {
        ServerReleasePin->Cancel();
    }
    SecureResetServerPinToken();
    Session.Reset();
    PrefabRegistry.Reset();
    SceneRuntime.Reset();

    Super::EndPlay(EndPlayReason);
}
