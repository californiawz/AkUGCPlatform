#include "Misc/AutomationTest.h"

#include "Game/AkUGCOrcCitadelLayout.h"
#include "Game/AkUGCGreyValleyLayout.h"
#include "Game/AkUGCGameMode.h"
#include "Game/AkUGCGameState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Gameplay/AkUGCTowerDefensePath.h"
#include "Document/AkUGCDocumentJson.h"
#include "Command/AkUGCCommandExecutor.h"
#include "Prefab/AkUGCOfficialPrefabCatalog.h"
#include "Prefab/AkUGCPrefabRegistry.h"
#include "Template/AkUGCTowerDefenseBot.h"
#include "Template/AkUGCTowerDefenseTemplate.h"
#include "Validation/AkUGCDocumentValidator.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FAkUGCOrcCitadelLayoutTest,
    "AkUGC.Runtime.OrcCitadel.FourLaneLayout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext
        | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCOrcCitadelLayoutTest::RunTest(const FString& Parameters)
{
    FAkUGCPrefabRegistry Registry;
    FAkUGCProjectDocument Document;
    FString Error;
    if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, &Error)
        || !AkUGCorcCitadel::BuildDocument(Registry, Document, &Error))
    {
        AddError(Error);
        return false;
    }

    const FAkUGCValidationResult Validation = FAkUGCDocumentValidator::Validate(Document);
    for (const FAkUGCValidationIssue& Issue : Validation.Issues)
    {
        if (Issue.Severity == EAkUGCValidationSeverity::Error)
        {
            AddError(Issue.Path + TEXT(": ") + Issue.Message);
        }
        else
        {
            AddInfo(Issue.Path + TEXT(": ") + Issue.Message);
        }
    }
    if (!Validation.IsValid()) { return false; }
    if (!TestEqual(TEXT("Scene count"), Document.Scenes.Num(), 1)) { return false; }

    const FAkUGCSceneDocument& Scene = Document.Scenes[0];
    TestEqual(TEXT("Wave count"), Scene.Ruleset.Waves.Num(), 3);
    TestEqual(TEXT("Initial resources"), Scene.Ruleset.InitialResources, AkUGCorcCitadel::InitialResources);

    // 四路路径：必须分成 4 条 lane，每条都能独立成路。
    const FAkUGCTowerDefensePathBuildResult PathResult = FAkUGCTowerDefensePathBuilder::Build(Scene, true);
    if (!TestTrue(TEXT("Path builds"), PathResult.bSucceeded))
    {
        AddError(PathResult.ErrorPath + TEXT(": ") + PathResult.ErrorMessage);
        return false;
    }
    const TArray<FName> Lanes = PathResult.Path.GetLanes();
    TestEqual(TEXT("Lane count"), Lanes.Num(), 4);
    for (const FName& ExpectedLane : AkUGCorcCitadel::GetLaneNames())
    {
        TestTrue(FString::Printf(TEXT("Lane %s exists in path"), *ExpectedLane.ToString()), Lanes.Contains(ExpectedLane));
        const auto LaneNodes = PathResult.Path.GetLaneNodes(ExpectedLane);
        if (!TestTrue(FString::Printf(TEXT("Lane %s has path"), *ExpectedLane.ToString()), LaneNodes.Num() >= 2)) { return false; }
        TestTrue(TEXT("Spawn radius expanded to 120 metres"), FMath::IsNearlyEqual(LaneNodes[0].Location.Size(), AkUGCorcCitadel::SpawnRadius));
        TestTrue(TEXT("Citadel perimeter expanded to 27 metres"), FMath::IsNearlyEqual(LaneNodes.Last().Location.Size(), AkUGCorcCitadel::CitadelRadius));
    }

    // 8 个玩家塔位，且 Bot 不会占用它们。
    int32 PlayerSlots = 0;
    for (const FAkUGCEntityRecord& Entity : Scene.Entities)
    {
        if (Entity.PrefabId == TEXT("official.gameplay.tower_slot")) { ++PlayerSlots; }
    }
    TestEqual(TEXT("Tower slot count"), PlayerSlots, AkUGCorcCitadel::SlotCount);

    FAkUGCCommandTransaction BotTransaction;
    int32 BotTowers = -1;
    if (TestTrue(TEXT("Bot preparation runs"),
        FAkUGCTowerDefenseBot::BuildPreparationTransaction(Document, Registry, BotTransaction, BotTowers, &Error)))
    {
        TestEqual(TEXT("Bot builds no towers on player slots"), BotTowers, 0);
    }

    // 每个出生点都必须带 lane，且能对应到一条真实路径。
    int32 SpawnCount = 0;
    for (const FAkUGCEntityRecord& Entity : Scene.Entities)
    {
        if (Entity.PrefabId != TEXT("official.gameplay.enemy_spawn")) { continue; }
        ++SpawnCount;
        const FAkUGCComponentRecord* Spawn = Entity.Components.FindByPredicate(
            [](const FAkUGCComponentRecord& Component) { return Component.TypeId == TEXT("tower_defense.spawn"); });
        const FAkUGCValue* Lane = Spawn ? Spawn->Properties.Find(TEXT("lane")) : nullptr;
        if (!TestTrue(TEXT("Spawn declares a lane"), Lane != nullptr && Lane->Type == EAkUGCValueType::Name))
        {
            continue;
        }
        TestTrue(TEXT("Spawn lane resolves to a path"),
            PathResult.Path.GetLaneNodes(Lane->NameValue).Num() >= 2);
    }
    TestEqual(TEXT("Independent spawn for each wave and lane"), SpawnCount, 12);
    const int32 Counts[] = {3, 4, 5};
    const double Health[] = {70.0, 140.0, 210.0};
    for (int32 WaveIndex = 0; WaveIndex < 3; ++WaveIndex)
    {
        const auto& Wave = Scene.Ruleset.Waves[WaveIndex];
        TestEqual(TEXT("Four anchors per wave"), Wave.SpawnPointEntityIds.Num(), 4);
        for (const FGuid& SpawnId : Wave.SpawnPointEntityIds)
        {
            const auto* SpawnEntity = Scene.Entities.FindByPredicate([&](const FAkUGCEntityRecord& Entity) { return Entity.EntityId == SpawnId; });
            if (!TestNotNull(TEXT("Anchor exists"), SpawnEntity)) { return false; }
            const auto* Config = SpawnEntity->Components.FindByPredicate([](const FAkUGCComponentRecord& Component) { return Component.TypeId == TEXT("tower_defense.spawn"); });
            if (!TestNotNull(TEXT("Spawn config exists"), Config)) { return false; }
            TestEqual(TEXT("Per-wave enemy count"), Config->Properties.FindChecked(TEXT("enemyCount")).IntegerValue, static_cast<int64>(Counts[WaveIndex]));
            TestEqual(TEXT("Per-wave enemy health"), Config->Properties.FindChecked(TEXT("enemyMaxHealth")).NumberValue, Health[WaveIndex]);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCOrcCitadelRuntimeTest,
    "AkUGC.Runtime.OrcCitadel.FourLaneRuntimeAndBudgets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCOrcCitadelRuntimeTest::RunTest(const FString& Parameters)
{
    FAkUGCPrefabRegistry Registry;
    FAkUGCProjectDocument Document;
    FString Error;
    if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, &Error)
        || !AkUGCorcCitadel::BuildDocument(Registry, Document, &Error)) { AddError(Error); return false; }
    FString Json;
    FAkUGCProjectDocument Reloaded;
    if (!FAkUGCDocumentJson::Serialize(Document, Json, &Error)
        || !FAkUGCDocumentJson::Deserialize(Json, Reloaded, &Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Multi-spawn JSON roundtrip"), Reloaded.Scenes[0].Ruleset.Waves[2].SpawnPointEntityIds.Num(), 4);

    auto TooMany = Document;
    for (auto& Entity : TooMany.Scenes[0].Entities)
    {
        if (Entity.PrefabId != TEXT("official.gameplay.enemy_spawn")) { continue; }
        Entity.Components[0].Properties.FindChecked(TEXT("enemyCount")).IntegerValue = 50;
    }
    TestFalse(TEXT("Budget includes every lane across all waves"), FAkUGCTowerDefenseTemplate::ValidateDocumentBudgets(TooMany, Registry, &Error));
    auto DeleteAnchor = Document;
    FAkUGCCommandTransaction Transaction;
    Transaction.TransactionId = FGuid::NewGuid();
    auto& Delete = Transaction.Commands.AddDefaulted_GetRef();
    Delete.CommandId = FGuid::NewGuid();
    Delete.SceneId = Document.Scenes[0].SceneId;
    Delete.Type = EAkUGCCommandType::DeleteEntity;
    Delete.EntityId = Document.Scenes[0].Ruleset.Waves[0].SpawnPointEntityIds[1];
    TestFalse(TEXT("Secondary wave anchors cannot be deleted"), FAkUGCCommandExecutor::Apply(DeleteAnchor, Transaction).bSucceeded);

    bool bBuilt = false;
    for (int32 Index = 0; Index < AkUGCorcCitadel::SlotCount; ++Index)
    {
        if (!AkUGCGreyValley::TogglePlayerTower(Document, Index, Registry, bBuilt,
            AkUGCorcCitadel::TowerCost, AkUGCorcCitadel::TowerAttackRange, AkUGCorcCitadel::TowerAttackDamage, &Error))
        { AddError(Error); return false; }
    }
    UWorld* World = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
    World->WorldType = EWorldType::Game;
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    World->InitializeNewWorld(UWorld::InitializationValues().InitializeScenes(false).AllowAudioPlayback(false)
        .CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false));
    auto* Mode = World->SpawnActor<AAkUGCGameMode>();
    auto* State = World->SpawnActor<AAkUGCGameState>();
    World->SetGameState(State);
    if (!Mode || !State || !Mode->InitializeAuthoritySession(Document, &Error))
    { AddError(Error); GEngine->DestroyWorldContext(World); World->DestroyWorld(false); return false; }
    auto* Logic = World->GetSubsystem<UAkUGCLogicRuntimeSubsystem>();
    TestTrue(TEXT("Advance through first spawn"), Logic->AdvanceLogicTime(6.05).bSucceeded);
    TestEqual(TEXT("All four lanes spawn simultaneously"), Logic->GetSpawnedEntities().Num(), 4);
    TestTrue(TEXT("Advance all three waves"), Logic->AdvanceLogicTime(150.0).bSucceeded);
    Mode->ProjectStateToGameState(State);
    TestEqual(TEXT("All per-wave lane batches spawned"), Logic->GetSpawnedEntities().Num(), 48);
    TestTrue(TEXT("Match settled"), State->GetScoreSnapshot().bSettled);
    TestEqual(TEXT("Well-defended citadel wins"), State->GetScoreSnapshot().Result, EAkUGCTowerDefenseMatchResult::Victory);
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    return true;
}

#endif
