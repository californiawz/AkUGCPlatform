#include "Game/AkUGCOrcCitadelLayout.h"

#include "Command/AkUGCCommandExecutor.h"
#include "Engine/World.h"
#include "Prefab/AkUGCPrefabRegistry.h"
#include "Template/AkUGCTowerDefenseTemplate.h"
#include "Validation/AkUGCDocumentValidator.h"

namespace
{
    bool OrcCitadelLayoutFail(FString* OutError, const FString& Message)
    {
        if (OutError) { *OutError = Message; }
        return false;
    }

    FVector LaneDirection(int32 LaneIndex)
    {
        const FVector Directions[] = {FVector(1, 0, 0), FVector(0, 1, 0), FVector(-1, 0, 0), FVector(0, -1, 0)};
        return Directions[LaneIndex];
    }

    void SetLaneProperty(FAkUGCEntityRecord& Entity, FName ComponentType, FName Lane)
    {
        FAkUGCComponentRecord* Component = Entity.Components.FindByPredicate(
            [ComponentType](const FAkUGCComponentRecord& Candidate) { return Candidate.TypeId == ComponentType; });
        check(Component);
        FAkUGCValue& Value = Component->Properties.FindOrAdd(TEXT("lane"));
        Value.Type = EAkUGCValueType::Name;
        Value.NameValue = Lane;
    }
}

bool AkUGCorcCitadel::IsOrcCitadelMap(const UWorld* World)
{
    return World && UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()).EndsWith(TEXT("TD_OrcCitadel"));
}

TArray<FName> AkUGCorcCitadel::GetLaneNames()
{
    return {TEXT("north"), TEXT("east"), TEXT("south"), TEXT("west")};
}

bool AkUGCorcCitadel::BuildDocument(const FAkUGCPrefabRegistry& Registry, FAkUGCProjectDocument& OutDocument, FString* OutError)
{
    FAkUGCProjectDocument Document;
    if (!FAkUGCTowerDefenseTemplate::CreateDefaultDocument(Registry, Document, OutError)) { return false; }
    Document.Manifest.DisplayName = TEXT("Orc Citadel Defense");
    FAkUGCSceneDocument& Scene = Document.Scenes[0];
    Scene.DisplayName = TEXT("OrcCitadel");
    // 保留模板的三波独立出生点，先让参数事务正常配置它们；之后每个模板复制到四个方向。
    Scene.Entities.RemoveAll([](const FAkUGCEntityRecord& Entity)
    {
        return Entity.PrefabId == TEXT("official.tower.basic")
            || Entity.PrefabId == TEXT("official.gameplay.path_node")
            || Entity.PrefabId == TEXT("official.environment.ground");
    });
    for (FAkUGCEntityRecord& Entity : Scene.Entities)
    {
        if (Entity.PrefabId == TEXT("official.gameplay.base")) { Entity.Transform = FTransform(FVector::ZeroVector); }
        else if (Entity.PrefabId == TEXT("official.gameplay.goal")) { Entity.Transform = FTransform(FVector::ZeroVector); }
    }

    // 静态关卡已保存300米地面；逻辑文档无需重复生成隐藏地面。
    const TArray<FName> Lanes = GetLaneNames();
    const double NodeRadii[] = {SpawnRadius, 1800.0 * WorldScale, CitadelRadius};
    for (int32 LaneIndex = 0; LaneIndex < Lanes.Num(); ++LaneIndex)
    {
        for (int32 NodeIndex = 0; NodeIndex < UE_ARRAY_COUNT(NodeRadii); ++NodeIndex)
        {
            FAkUGCEntityRecord Node;
            if (!Registry.CreateEntityRecord(TEXT("official.gameplay.path_node"),
                FGuid(0xB0830001 + LaneIndex * 10 + NodeIndex, 0, 0, 0),
                FTransform(LaneDirection(LaneIndex) * NodeRadii[NodeIndex]), Node, OutError)) { return false; }
            FAkUGCValue& Order = Node.Components[0].Properties.FindChecked(TEXT("order"));
            Order.Type = EAkUGCValueType::Integer;
            Order.IntegerValue = NodeIndex;
            SetLaneProperty(Node, TEXT("tower_defense.path_node"), Lanes[LaneIndex]);
            Scene.Entities.Add(MoveTemp(Node));
        }
    }
    for (int32 Index = 0; Index < SlotCount; ++Index)
    {
        const double Angle = 2.0 * PI * Index / SlotCount + PI / 8.0;
        const FVector Location(FMath::Cos(Angle) * TowerSlotRadius, FMath::Sin(Angle) * TowerSlotRadius, 0.0);
        FAkUGCEntityRecord Slot;
        if (!Registry.CreateEntityRecord(TEXT("official.gameplay.tower_slot"),
            FGuid(0xB0810001 + Index, 0, 0, 0), FTransform(Location), Slot, OutError)) { return false; }
        FAkUGCValue& Tag = Slot.Components[0].Properties.FindChecked(TEXT("allowedTowerTag"));
        Tag.Type = EAkUGCValueType::Name;
        Tag.NameValue = TEXT("tower.player");
        Slot.Tags.Add(FName(*FString::Printf(TEXT("akugc.slot.%d"), Index + 1)));
        Scene.Entities.Add(MoveTemp(Slot));
    }

    FAkUGCTowerDefenseParameters Parameters;
    Parameters.BaseMaxHealth = 400.0;
    Parameters.InitialResources = InitialResources;
    Parameters.WaveIntervalSeconds = 10.0;
    const struct { int32 PerLane; double Interval, Health, Speed, Damage, Delay; } Waves[] = {
        {3, 1.6, 70.0, 240.0, 20.0, 6.0},
        {4, 1.3, 140.0, 280.0, 25.0, 0.0},
        {5, 1.0, 210.0, 330.0, 30.0, 0.0},
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Waves); ++Index)
    {
        FAkUGCTowerDefenseWaveParameters& Wave = Parameters.Waves[Index];
        Wave.EnemyCount = Waves[Index].PerLane;
        Wave.SpawnIntervalSeconds = Waves[Index].Interval;
        Wave.EnemyMaxHealth = Waves[Index].Health;
        Wave.EnemyMoveSpeed = Waves[Index].Speed * WorldScale;
        Wave.EnemyGoalDamage = Waves[Index].Damage;
        Wave.StartDelaySeconds = Waves[Index].Delay;
    }
    FAkUGCCommandTransaction Transaction;
    if (!FAkUGCTowerDefenseTemplate::BuildTransaction(Document, Scene.SceneId, Parameters, Registry, Transaction, OutError)) { return false; }
    const FAkUGCCommandExecutionResult Applied = FAkUGCCommandExecutor::Apply(Document, Transaction);
    if (!Applied.bSucceeded) { return OrcCitadelLayoutFail(OutError, Applied.ErrorPath + TEXT(": ") + Applied.ErrorMessage); }

    // 每波每路使用独立锚点，避免后续波次覆盖共享出生点的血量/数量，导致三波实际相同。
    FAkUGCSceneDocument& ResultScene = Document.Scenes[0];
    TArray<FAkUGCEntityRecord> NewSpawns;
    for (int32 WaveIndex = 0; WaveIndex < ResultScene.Ruleset.Waves.Num(); ++WaveIndex)
    {
        FAkUGCTowerDefenseWave& Wave = ResultScene.Ruleset.Waves[WaveIndex];
        const FAkUGCEntityRecord* TemplateSpawn = ResultScene.Entities.FindByPredicate(
            [&Wave](const FAkUGCEntityRecord& Entity) { return Entity.EntityId == Wave.SpawnPointEntityId; });
        if (!TemplateSpawn) { return OrcCitadelLayoutFail(OutError, TEXT("Wave template spawn is missing.")); }
        Wave.SpawnPointEntityIds.Reset();
        for (int32 LaneIndex = 0; LaneIndex < Lanes.Num(); ++LaneIndex)
        {
            FAkUGCEntityRecord Spawn = *TemplateSpawn;
            Spawn.EntityId = FGuid(0xB0840001 + WaveIndex * 4 + LaneIndex, 0, 0, 0);
            Spawn.Transform = FTransform(LaneDirection(LaneIndex) * SpawnRadius);
            SetLaneProperty(Spawn, TEXT("tower_defense.spawn"), Lanes[LaneIndex]);
            Wave.SpawnPointEntityIds.Add(Spawn.EntityId);
            NewSpawns.Add(MoveTemp(Spawn));
        }
        Wave.SpawnPointEntityId = Wave.SpawnPointEntityIds[0];
    }
    ResultScene.Entities.RemoveAll([](const FAkUGCEntityRecord& Entity)
    {
        return Entity.PrefabId == TEXT("official.gameplay.enemy_spawn");
    });
    ResultScene.Entities.Append(MoveTemp(NewSpawns));
    const FAkUGCValidationResult Validation = FAkUGCDocumentValidator::Validate(Document);
    if (!Validation.IsValid()) { return OrcCitadelLayoutFail(OutError, TEXT("Orc Citadel document validation failed.")); }
    if (!FAkUGCTowerDefenseTemplate::ValidateDocumentBudgets(Document, Registry, OutError)) { return false; }
    OutDocument = MoveTemp(Document);
    return true;
}
