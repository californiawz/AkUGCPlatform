#include "Game/AkUGCGreyValleyLayout.h"

#include "Game/AkUGCOrcCitadelLayout.h"

#include "Command/AkUGCCommandExecutor.h"
#include "Engine/World.h"
#include "Prefab/AkUGCPrefabRegistry.h"
#include "Template/AkUGCTowerDefenseTemplate.h"

namespace
{
    constexpr double CmPerUnit = 7.0;
    constexpr double DesignCenterX = 495.0;
    constexpr double DesignCenterY = 267.0;
    const FName PlayerTowerTag(TEXT("akugc.player"));
    const FName PlayerSlotTowerTag(TEXT("tower.player"));

    bool LayoutFail(FString* OutError, const FString& Message)
    {
        if (OutError) { *OutError = Message; }
        return false;
    }

    /** 设计稿坐标（SVG，y 向下）转世界厘米：设计 x → 世界 Y，设计 y → 世界 -X。 */
    FVector DesignToWorld(double X, double Y)
    {
        return FVector(-(Y - DesignCenterY) * CmPerUnit, (X - DesignCenterX) * CmPerUnit, 0.0);
    }

    FName SlotTag(int32 Index)
    {
        return FName(*FString::Printf(TEXT("akugc.slot.%d"), Index + 1));
    }

    int32 SlotIndexOf(const FAkUGCEntityRecord& Entity)
    {
        // 按 tag 反查真实下标，不依赖固定槽位数：灰谷 6 座、兽族城堡 8 座都能用。
        for (int32 Index = 0; Index < 64; ++Index)
        {
            if (Entity.Tags.Contains(SlotTag(Index))) { return Index; }
        }
        return INDEX_NONE;
    }

    bool IsPlayerSlot(const FAkUGCEntityRecord& Entity)
    {
        if (Entity.PrefabId != TEXT("official.gameplay.tower_slot") || SlotIndexOf(Entity) == INDEX_NONE) { return false; }
        const FAkUGCComponentRecord* Config = Entity.Components.FindByPredicate(
            [](const FAkUGCComponentRecord& Component) { return Component.TypeId == TEXT("tower_defense.tower_slot"); });
        const FAkUGCValue* Tag = Config ? Config->Properties.Find(TEXT("allowedTowerTag")) : nullptr;
        return Tag && Tag->Type == EAkUGCValueType::Name && Tag->NameValue == PlayerSlotTowerTag;
    }

    int32 FindTowerAt(const FAkUGCSceneDocument& Scene, const FVector& Location)
    {
        return Scene.Entities.IndexOfByPredicate([&](const FAkUGCEntityRecord& Entity)
        {
            return Entity.PrefabId == TEXT("official.tower.basic")
                && FVector::DistSquared(Entity.Transform.GetLocation(), Location) < 1.0;
        });
    }
}

bool AkUGCGreyValley::IsPlayerBuildMap(const UWorld* World)
{
    return IsGreyValleyMap(World) || AkUGCorcCitadel::IsOrcCitadelMap(World);
}

bool AkUGCGreyValley::IsGreyValleyMap(const UWorld* World)
{
    if (!World) { return false; }
    return UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()).EndsWith(TEXT("TD_GreyValley"));
}

bool AkUGCGreyValley::BuildDocument(const FAkUGCPrefabRegistry& Registry, FAkUGCProjectDocument& OutDocument, FString* OutError)
{
    FAkUGCProjectDocument Document;
    if (!FAkUGCTowerDefenseTemplate::CreateDefaultDocument(Registry, Document, OutError)) { return false; }
    Document.Manifest.DisplayName = TEXT("Grey Valley Pass");
    FAkUGCSceneDocument& Scene = Document.Scenes[0];
    Scene.DisplayName = TEXT("GreyValley");
    Scene.Entities.RemoveAll([](const FAkUGCEntityRecord& Entity)
    {
        return Entity.PrefabId == TEXT("official.tower.basic")
            || Entity.PrefabId == TEXT("official.gameplay.path_node")
            || Entity.PrefabId == TEXT("official.environment.ground");
    });

    // 蛇形路径：右上出生 → 上段向左 → 竖井 → 中段向右 → 竖井 → 下段向左 → 左下基地。
    const FVector2D PathDesign[] = {{850, 80}, {250, 80}, {250, 230}, {700, 230}, {700, 400}, {140, 400}};
    const FVector SpawnLocation = DesignToWorld(PathDesign[0].X, PathDesign[0].Y);
    const FVector GoalLocation = DesignToWorld(PathDesign[5].X, PathDesign[5].Y);
    const FVector BaseLocation = DesignToWorld(PathDesign[5].X - 30.0, PathDesign[5].Y);
    for (FAkUGCEntityRecord& Entity : Scene.Entities)
    {
        if (Entity.PrefabId == TEXT("official.gameplay.base")) { Entity.Transform = FTransform(BaseLocation); }
        else if (Entity.PrefabId == TEXT("official.gameplay.goal")) { Entity.Transform = FTransform(GoalLocation); }
        else if (Entity.PrefabId == TEXT("official.gameplay.enemy_spawn")) { Entity.Transform = FTransform(SpawnLocation); }
    }

    // 地面：3x2 块 2000cm 平面，覆盖 X[-2000,2000] Y[-3000,3000]。
    for (int32 Row = 0; Row < 2; ++Row)
    {
        for (int32 Column = 0; Column < 3; ++Column)
        {
            FAkUGCEntityRecord Ground;
            FTransform Transform(FVector(Row == 0 ? 1000.0 : -1000.0, -2000.0 + 2000.0 * Column, -2.0));
            Transform.SetScale3D(FVector(20.0, 20.0, 1.0));
            if (!Registry.CreateEntityRecord(TEXT("official.environment.ground"), FGuid(0xB0720001 + Row * 3 + Column, 0, 0, 0),
                Transform, Ground, OutError)) { return false; }
            Scene.Entities.Add(MoveTemp(Ground));
        }
    }

    for (int32 Index = 0; Index < UE_ARRAY_COUNT(PathDesign); ++Index)
    {
        FAkUGCEntityRecord Node;
        if (!Registry.CreateEntityRecord(TEXT("official.gameplay.path_node"), FGuid(0xB0730001 + Index, 0, 0, 0),
            FTransform(DesignToWorld(PathDesign[Index].X, PathDesign[Index].Y)), Node, OutError)) { return false; }
        FAkUGCValue& Order = Node.Components[0].Properties.FindChecked(TEXT("order"));
        Order.Type = EAkUGCValueType::Integer;
        Order.IntegerValue = Index;
        Scene.Entities.Add(MoveTemp(Node));
    }

    // 6 塔位：A/B/C 在上中通道之间，D/E 在中下通道之间，F 守基地门口；按键 1-6 对应 A-F。
    const FVector2D SlotDesign[SlotCount] = {{430, 155}, {180, 155}, {620, 155}, {300, 315}, {560, 315}, {190, 455}};
    for (int32 Index = 0; Index < SlotCount; ++Index)
    {
        FAkUGCEntityRecord Slot;
        if (!Registry.CreateEntityRecord(TEXT("official.gameplay.tower_slot"), FGuid(0xB0710001 + Index, 0, 0, 0),
            FTransform(DesignToWorld(SlotDesign[Index].X, SlotDesign[Index].Y)), Slot, OutError)) { return false; }
        FAkUGCComponentRecord* Config = Slot.Components.FindByPredicate(
            [](const FAkUGCComponentRecord& Component) { return Component.TypeId == TEXT("tower_defense.tower_slot"); });
        if (!Config) { return LayoutFail(OutError, TEXT("Tower Slot prefab lacks tower_defense.tower_slot.")); }
        FAkUGCValue& Tag = Config->Properties.FindChecked(TEXT("allowedTowerTag"));
        Tag.Type = EAkUGCValueType::Name;
        Tag.NameValue = PlayerSlotTowerTag;
        Slot.Tags.Add(SlotTag(Index));
        Scene.Entities.Add(MoveTemp(Slot));
    }

    // 三波：侦察 → 主力 → 冲锋（全部使用官方 Basic Enemy，表现层按波次区分）。
    FAkUGCTowerDefenseParameters Parameters;
    Parameters.BaseMaxHealth = 250.0;
    Parameters.InitialResources = InitialResources;
    Parameters.WaveIntervalSeconds = 8.0;
    // 数值按 PIE 实测定标（塔伤害 40 / 射程 900）：原 40/90/130 时三塔仅漏 1 只、五塔零漏，
    // 整体上调约 1.45 倍，目标是最优五塔险胜、三塔在第 3 波被击穿。
    const struct { int32 Count; double Interval, Health, Speed, Damage, Delay; } Waves[] = {
        {12, 1.0, 60.0, 280.0, 25.0, 3.0},
        {22, 0.8, 130.0, 320.0, 30.0, 0.0},
        {20, 0.7, 190.0, 400.0, 40.0, 0.0},
    };
    Parameters.Waves.SetNum(UE_ARRAY_COUNT(Waves));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Waves); ++Index)
    {
        FAkUGCTowerDefenseWaveParameters& Wave = Parameters.Waves[Index];
        Wave.EnemyCount = Waves[Index].Count;
        Wave.SpawnIntervalSeconds = Waves[Index].Interval;
        Wave.EnemyMaxHealth = Waves[Index].Health;
        Wave.EnemyMoveSpeed = Waves[Index].Speed;
        Wave.EnemyGoalDamage = Waves[Index].Damage;
        Wave.StartDelaySeconds = Waves[Index].Delay;
    }
    FAkUGCCommandTransaction Transaction;
    if (!FAkUGCTowerDefenseTemplate::BuildTransaction(Document, Scene.SceneId, Parameters, Registry, Transaction, OutError)) { return false; }
    const FAkUGCCommandExecutionResult Applied = FAkUGCCommandExecutor::Apply(Document, Transaction);
    if (!Applied.bSucceeded) { return LayoutFail(OutError, Applied.ErrorPath + TEXT(": ") + Applied.ErrorMessage); }
    OutDocument = MoveTemp(Document);
    return true;
}

TArray<FAkUGCPlayerBuildSlotView> AkUGCGreyValley::GetPlayerBuildSlots(const FAkUGCProjectDocument& Document)
{
    TArray<FAkUGCPlayerBuildSlotView> Result;
    if (Document.Scenes.Num() != 1) { return Result; }
    const FAkUGCSceneDocument& Scene = Document.Scenes[0];
    for (const FAkUGCEntityRecord& Entity : Scene.Entities)
    {
        if (!IsPlayerSlot(Entity)) { continue; }
        FAkUGCPlayerBuildSlotView& View = Result.AddDefaulted_GetRef();
        View.Index = SlotIndexOf(Entity);
        View.Location = Entity.Transform.GetLocation();
        View.bOccupied = FindTowerAt(Scene, View.Location) != INDEX_NONE;
    }
    Result.Sort([](const FAkUGCPlayerBuildSlotView& A, const FAkUGCPlayerBuildSlotView& B) { return A.Index < B.Index; });
    return Result;
}

bool AkUGCGreyValley::TogglePlayerTower(FAkUGCProjectDocument& Document, int32 SlotIndex,
    const FAkUGCPrefabRegistry& Registry, bool& bOutBuilt, FString* OutError)
{
    return TogglePlayerTower(Document, SlotIndex, Registry, bOutBuilt,
        TowerCost, TowerAttackRange, TowerAttackDamage, OutError);
}

bool AkUGCGreyValley::TogglePlayerTower(FAkUGCProjectDocument& Document, int32 SlotIndex,
    const FAkUGCPrefabRegistry& Registry, bool& bOutBuilt,
    int32 InCost, double InRange, double InDamage, FString* OutError)
{
    bOutBuilt = false;
    if (Document.Scenes.Num() != 1) { return LayoutFail(OutError, TEXT("Player build requires one scene.")); }
    FAkUGCSceneDocument& Scene = Document.Scenes[0];
    const FAkUGCEntityRecord* Slot = Scene.Entities.FindByPredicate([SlotIndex](const FAkUGCEntityRecord& Entity)
    {
        return IsPlayerSlot(Entity) && SlotIndexOf(Entity) == SlotIndex;
    });
    if (!Slot) { return LayoutFail(OutError, FString::Printf(TEXT("Slot %d is not a player build slot."), SlotIndex + 1)); }
    const FVector Location = Slot->Transform.GetLocation();
    const FGuid SlotId = Slot->EntityId;
    const int32 Existing = FindTowerAt(Scene, Location);
    if (Existing != INDEX_NONE)
    {
        if (!Scene.Entities[Existing].Tags.Contains(PlayerTowerTag))
        {
            return LayoutFail(OutError, TEXT("Only player-built towers can be removed."));
        }
        Scene.Entities.RemoveAt(Existing);
        Scene.Ruleset.InitialResources = FMath::Min(Scene.Ruleset.InitialResources + InCost,
            AkUGCTowerDefenseRulesetLimits::MaxInitialResources);
        return true;
    }
    if (Scene.Ruleset.InitialResources < InCost)
    {
        return LayoutFail(OutError, FString::Printf(TEXT("Need %d gold, have %d."), InCost, Scene.Ruleset.InitialResources));
    }
    FAkUGCEntityRecord Tower;
    const FGuid TowerId = FGuid::NewDeterministicGuid(TEXT("akugc-player-tower-") + SlotId.ToString(EGuidFormats::Digits));
    if (!Registry.CreateEntityRecord(TEXT("official.tower.basic"), TowerId, FTransform(Location), Tower, OutError)) { return false; }
    FAkUGCComponentRecord* Attack = Tower.Components.FindByPredicate(
        [](const FAkUGCComponentRecord& Component) { return Component.TypeId == TEXT("tower_defense.tower"); });
    if (!Attack) { return LayoutFail(OutError, TEXT("Basic Tower prefab lacks tower_defense.tower.")); }
    FAkUGCValue& Range = Attack->Properties.FindChecked(TEXT("attackRange"));
    Range.Type = EAkUGCValueType::Number;
    Range.NumberValue = InRange;
    FAkUGCValue& Damage = Attack->Properties.FindChecked(TEXT("attackDamage"));
    Damage.Type = EAkUGCValueType::Number;
    Damage.NumberValue = InDamage;
    Tower.Tags.Add(PlayerTowerTag);
    Scene.Entities.Add(MoveTemp(Tower));
    Scene.Ruleset.InitialResources -= InCost;
    bOutBuilt = true;
    return true;
}
