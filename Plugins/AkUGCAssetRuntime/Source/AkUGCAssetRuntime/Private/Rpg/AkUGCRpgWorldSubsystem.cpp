#include "Rpg/AkUGCRpgWorldSubsystem.h"
#include "Rpg/AkUGCRpgAnimationSet.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/SkeletalMeshActor.h"

#include "Animation/AnimSequence.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Kismet/GameplayStatics.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundBase.h"

namespace
{
    /** Terrain material presets, indexed by EAkUGCRpgTerrainKind (Grass, Dirt, Water, Stone). */
    const TCHAR* TerrainMaterialPath(uint8 KindIndex)
    {
        // One material per authored kind. These are the project's own surface materials, so grass looks like grass and
        // a road looks like a road instead of every patch sharing the floor's colour.
        static const TCHAR* const Paths[] = {
            TEXT("/Game/Village/Materials/Inst/MI_Ground_Grass.MI_Ground_Grass"),
            TEXT("/Game/WoWAuthorized/OrcCitadel/M_OrcRoad.M_OrcRoad"),
            TEXT("/Game/Village/Materials/Inst/MI_River_Water.MI_River_Water"),
            TEXT("/Game/Village/Materials/Inst/MI_Path_Cobble.MI_Path_Cobble") };
        return Paths[KindIndex < UE_ARRAY_COUNT(Paths) ? KindIndex : 0];
    }
}

bool UAkUGCRpgWorldSubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
    return Type == EWorldType::Game || Type == EWorldType::PIE;
}

TStatId UAkUGCRpgWorldSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UAkUGCRpgWorldSubsystem, STATGROUP_Tickables);
}

bool UAkUGCRpgWorldSubsystem::IsTickable() const
{
    // A room's guest ticks too: its world is real, only the clock belongs to the host (bExternalClock keeps this
    // tick down to presentation, the frames arrive through the net subsystem).
    return bLoaded && Runtime.GetSnapshot().bStarted && GetWorld()
        && (GetWorld()->GetNetMode() != NM_Client || bClientSimulation);
}

void UAkUGCRpgWorldSubsystem::Deinitialize()
{
    CloseProject();
    Super::Deinitialize();
}

bool UAkUGCRpgWorldSubsystem::RequirePlayable(FString& Error) const
{
    if (!bLoaded || !Runtime.GetSnapshot().bStarted || !GetWorld() || GetWorld()->GetNetMode() == NM_Client)
    {
        Error = TEXT("试玩尚未开始或当前世界没有权威。");
        return false;
    }
    return true;
}

bool UAkUGCRpgWorldSubsystem::LoadProjectJson(const FString& Json, FString& Error)
{
    // The host owns the world it was given; a room's guest owns a copy of the host's world and replays its frames,
    // so the client guard only applies outside lockstep (bClientSimulation is set by the room before this call).
    if (!GetWorld() || (GetWorld()->GetNetMode() == NM_Client && !bClientSimulation))
    {
        Error = TEXT("加载玩法需要权威世界。"); return false;
    }
    FAkUGCRpgDocument Candidate;
    if (!FAkUGCRpgDocumentCodec::FromJson(Json, Candidate, &Error) || !Runtime.Load(Candidate, &Error)) { return false; }
    // Peers must roll the same numbers: the seed is a function of the document, never of the wall clock.
    Runtime.SetRandomSeed(FAkUGCRpgRuntime::DocumentSeed(Json));
    ClearVisuals();
    bLoaded = true; bMoving = false; AttackReadyTime.Reset(); PreviousLocations.Reset();
    RebuildVisuals();
    LastStatus = TEXT("玩法文档已加载，机制全部来自文档中的触发器。");
    return true;
}

bool UAkUGCRpgWorldSubsystem::LoadExample(FString& Error)
{
    FString Json;
    return FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Json, &Error)
        && LoadProjectJson(Json, Error);
}

bool UAkUGCRpgWorldSubsystem::StartProject(FString& Error)
{
    if (!bLoaded || !GetWorld() || (GetWorld()->GetNetMode() == NM_Client && !bClientSimulation))
    { Error = TEXT("没有已加载的玩法文档。"); return false; }
    if (!Runtime.Start(&Error)) { return false; }
    LastStatus = TEXT("左键点地面移动，点 NPC 交互，点附近的敌人攻击。");
    return true;
}

void UAkUGCRpgWorldSubsystem::ClearVisuals()
{
    // Every table that owns actors destroys them, doodads included: they used to be forgotten here, which left their
    // actors (and the meshes/materials they hold) alive past the world that created them.
    for (auto& Pair : Visuals) { if (AActor* Actor = Pair.Value.Get()) { Actor->Destroy(); } }
    for (auto& Pair : GroundVisuals) { if (AActor* Actor = Pair.Value.Get()) { Actor->Destroy(); } }
    for (auto& Pair : DoodadVisuals) { if (AActor* Actor = Pair.Value.Get()) { Actor->Destroy(); } }
    for (auto& Weak : Environment) { if (AActor* Actor = Weak.Get()) { Actor->Destroy(); } }
    for (auto& Weak : TerrainSections) { if (AActor* Actor = Weak.Get()) { Actor->Destroy(); } }
    Visuals.Reset(); GroundVisuals.Reset(); DoodadVisuals.Reset(); Environment.Reset(); TerrainSections.Reset();
}

void UAkUGCRpgWorldSubsystem::CloseProject()
{
    ClearVisuals(); UnitClips.Reset(); PlayingClip.Reset(); bLoaded = false; bMoving = false; AttackReadyTime.Reset(); PreviousLocations.Reset();
    Runtime = FAkUGCRpgRuntime(); LastStatus.Reset();
}

AActor* UAkUGCRpgWorldSubsystem::FindVisual(FName Id) const
{
    const auto* Weak = Visuals.Find(Id);
    return Weak ? Weak->Get() : nullptr;
}

FName UAkUGCRpgWorldSubsystem::GetEntityForActor(AActor* Actor) const
{
    for (const auto& Pair : Visuals) { if (Pair.Value.Get() == Actor) { return Pair.Key; } }
    // Destructible props are clickable too; they answer with their doodad id so Attack can chop them.
    for (const auto& Pair : DoodadVisuals) { if (Pair.Value.Get() == Actor) { return Pair.Key; } }
    return NAME_None;
}

FName UAkUGCRpgWorldSubsystem::GetPlayerEntityId() const
{
    for (const auto& Entity : Runtime.GetDocument().Entities)
    {
        const auto* Unit = Runtime.GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Entity.UnitId; });
        if (Unit && Unit->Faction == EAkUGCRpgFaction::Friendly) { return Entity.Id; }
    }
    return NAME_None;
}

FAkUGCRpgSnapshot UAkUGCRpgWorldSubsystem::GetSnapshot() const { return Runtime.GetSnapshot(); }

bool UAkUGCRpgWorldSubsystem::ValidateCommandPair(FName SourceId, FName TargetId, double Range, FString& Error) const
{
    if (!RequirePlayable(Error)) { return false; }
    const auto Snapshot = Runtime.GetSnapshot();
    const auto* Source = Snapshot.Units.FindByPredicate([&](const auto& U) { return U.Id == SourceId; });
    const auto* Target = Snapshot.Units.FindByPredicate([&](const auto& U) { return U.Id == TargetId; });
    if (!Source || !Target || !Source->bAlive || !Target->bAlive || SourceId == TargetId)
    { Error = TEXT("需要两个不同且存活的单位。"); return false; }
    const auto* Def = Runtime.GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Source->UnitId; });
    if (!Def || Def->Faction != EAkUGCRpgFaction::Friendly)
    { Error = TEXT("只有友方单位可以执行玩家命令。"); return false; }
    if (FVector::DistSquared2D(Source->Location, Target->Location) > Range * Range)
    { Error = TEXT("距离太远：先点地面走近一些。"); return false; }
    return true;
}

bool UAkUGCRpgWorldSubsystem::Interact(FName SourceId, FName TargetId, FString& Error)
{
    if (!ValidateCommandPair(SourceId, TargetId, 600.0, Error)) { LastStatus = Error; return false; }
    const bool Ok = Runtime.Dispatch(EAkUGCRpgEventType::Interact, TargetId, SourceId, &Error);
    LastStatus = Ok ? TEXT("已交互。") : PlayerFacing(Error);
    LogDialogState(Ok ? TEXT("interact") : TEXT("interact rejected"));
    return Ok;
}

bool UAkUGCRpgWorldSubsystem::Attack(FName SourceId, FName TargetId, FString& Error)
{
    const auto Snapshot = Runtime.GetSnapshot();
    const auto* Source = Snapshot.Units.FindByPredicate([&](const auto& U) { return U.Id == SourceId; });
    const auto* Target = Snapshot.Units.FindByPredicate([&](const auto& U) { return U.Id == TargetId; });
    const auto* Def = Source ? Runtime.GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Source->UnitId; }) : nullptr;
    const auto* TargetDef = Target ? Runtime.GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Target->UnitId; }) : nullptr;
    const FAkUGCRpgDoodadDefinition* PropDef = AkUGCRpgFindDoodad(Runtime.GetDocument(), TargetId);
    if (PropDef)
    {
        // Chopping a prop shares the unit attack path: same cooldown, same damage, same debug feedback.
        const auto* Prop = Snapshot.Doodads.FindByPredicate([&](const auto& D) { return D.Id == TargetId; });
        if (PropDef->Health <= 0 || (Prop && Prop->bDestroyed))
        { Error = TEXT("这个目标已经无法破坏。"); LastStatus = Error; return false; }
        if (!Source || !Def || Def->Faction != EAkUGCRpgFaction::Friendly)
        { Error = TEXT("只有存活的友方单位可以破坏目标。"); LastStatus = Error; return false; }
        const double Reach = Def->AttackRange + AkUGCRpgDoodadBlockingRadius(PropDef->Kind) * PropDef->Scale;
        if (FVector::Dist2D(Source->Location, PropDef->Location) > Reach)
        { Error = TEXT("目标太远，请靠近后再破坏。"); LastStatus = Error; return false; }
        const FVector PropSource = Source->Location;
        const double PropDamage = Runtime.EffectiveAttackDamage(SourceId);
        // One swing is one rule: the same core call a lockstep wire replays, so solo and online agree.
        if (!Runtime.Attack(SourceId, TargetId, &Error)) { LastStatus = PlayerFacing(Error); return false; }
        bMoving = false;
        const bool bStillStanding = Runtime.GetSnapshot().Doodads.ContainsByPredicate(
            [&](const auto& D) { return D.Id == TargetId && !D.bDestroyed && D.Health > 0; });
        if (GetWorld()->GetNetMode() != NM_DedicatedServer)
        {
            DrawDebugDirectionalArrow(GetWorld(), PropSource + FVector(0,0,100), PropDef->Location + FVector(0,0,100),
                55, FColor::Yellow, false, 0.45f, 0, 8.0f);
            DrawDebugSphere(GetWorld(), PropDef->Location + FVector(0,0,60), 90, 12,
                bStillStanding ? FColor::Orange : FColor::Green, false, 0.35f, 0, 4);
        }
        LastStatus = FString::Printf(TEXT("%s %s：%.0f 点伤害"),
            bStillStanding ? TEXT("敲打") : TEXT("摧毁"), *TargetId.ToString(), PropDamage);
        UpdateVisuals();
        return true;
    }
    if (!Def || !TargetDef || TargetDef->Faction != EAkUGCRpgFaction::Hostile
        || !ValidateCommandPair(SourceId, TargetId, Def->AttackRange, Error))
    { if (Error.IsEmpty()) { Error = TEXT("请选择一个存活的敌人。"); } LastStatus = Error; return false; }
    const FVector SourceLocation = Source->Location;
    const FVector TargetLocation = Target->Location;
    // Equipment and buff bonuses apply to player attacks too; the cooldown is the document's, in game time.
    const double AttackDamage = Runtime.EffectiveAttackDamage(SourceId);
    if (!Runtime.Attack(SourceId, TargetId, &Error)) { LastStatus = PlayerFacing(Error); return false; }
    bMoving = false;
    if (GetWorld()->GetNetMode() != NM_DedicatedServer)
    {
        DrawDebugDirectionalArrow(GetWorld(), SourceLocation + FVector(0,0,100), TargetLocation + FVector(0,0,100),
            55, FColor::Orange, false, 0.45f, 0, 8.0f);
        DrawDebugSphere(GetWorld(), TargetLocation + FVector(0,0,90), 90, 12, FColor::Red, false, 0.35f, 0, 4);
    }
    LastStatus = FString::Printf(TEXT("命中 %s：%.0f 点伤害"), TargetDef ? *TargetDef->DisplayName : *TargetId.ToString(), AttackDamage);
    UpdateVisuals(); return true;
}

bool UAkUGCRpgWorldSubsystem::CastAbilitySlot(FName CasterId, int32 Slot, FName TargetId, FString& Error)
{
    if (!RequirePlayable(Error)) { LastStatus = Error; return false; }
    const auto Snapshot = Runtime.GetSnapshot();
    const auto* Caster = Snapshot.Units.FindByPredicate([&](const auto& U) { return U.Id == CasterId; });
    const auto* Def = Caster ? Runtime.GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Caster->UnitId; }) : nullptr;
    if (!Def || Def->Faction != EAkUGCRpgFaction::Friendly || !Def->Abilities.IsValidIndex(Slot))
    { Error = TEXT("该技能栏没有技能。"); LastStatus = Error; return false; }
    const FName Ability = Def->Abilities[Slot];
    if (!Runtime.CastAbility(CasterId, Ability, TargetId, &Error)) { LastStatus = PlayerFacing(Error); return false; }
    const auto* AbilityDef = Runtime.GetDocument().Abilities.FindByPredicate([&](const auto& A) { return A.Id == Ability; });
    LastStatus = FString::Printf(TEXT("施放：%s"), AbilityDef ? *AbilityDef->DisplayName : *Ability.ToString());
    UpdateVisuals();
    return true;
}

bool UAkUGCRpgWorldSubsystem::UseItemSlot(FName UnitId, int32 Slot, FName TargetId, FString& Error)
{
    if (!RequirePlayable(Error)) { LastStatus = Error; return false; }
    const auto Snapshot = Runtime.GetSnapshot();
    const auto* Holder = Snapshot.Units.FindByPredicate([&](const auto& U) { return U.Id == UnitId; });
    const auto* Def = Holder ? Runtime.GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Holder->UnitId; }) : nullptr;
    if (!Def || Def->Faction != EAkUGCRpgFaction::Friendly)
    { Error = TEXT("只有友方单位可以使用物品。"); LastStatus = Error; return false; }
    const FName ItemId = Holder->Items.IsValidIndex(Slot) ? Holder->Items[Slot] : NAME_None;
    if (!Runtime.UseItem(UnitId, Slot, TargetId, &Error)) { LastStatus = PlayerFacing(Error); return false; }
    const auto* ItemInfo = Runtime.GetDocument().Items.FindByPredicate([&](const auto& I) { return I.Id == ItemId; });
    LastStatus = FString::Printf(TEXT("使用：%s"), ItemInfo ? *ItemInfo->DisplayName : *ItemId.ToString());
    UpdateVisuals();
    return true;
}

AActor* UAkUGCRpgWorldSubsystem::FindGroundItemVisual(FName GroundItemId) const
{
    const auto* Weak = GroundVisuals.Find(GroundItemId);
    return Weak ? Weak->Get() : nullptr;
}

bool UAkUGCRpgWorldSubsystem::MoveUnit(FName Id, const FVector& Location, FString& Error)
{
    if (!RequirePlayable(Error) || !Runtime.Move(Id, Location, &Error)) { LastStatus = PlayerFacing(Error); return false; }
    UpdateVisuals(); return true;
}

bool UAkUGCRpgWorldSubsystem::MovePlayerTo(const FVector& Location, FString& Error)
{
    if (!RequirePlayable(Error) || Location.ContainsNaN() || FMath::Abs(Location.X) > 5000 || FMath::Abs(Location.Y) > 5000)
    { if (Error.IsEmpty()) { Error = TEXT("目标点超出了试玩区域。"); } return false; }
    // Walking is a runtime Move order, so heightmap documents route the click through the nav grid.
    if (!Runtime.OrderMove(GetPlayerEntityId(), Location, &Error)) { LastStatus = PlayerFacing(Error); return false; }
    PlayerMoveTarget = FVector(Location.X, Location.Y, 0); bMoving = false; UpdateVisuals(); return true;
}

bool UAkUGCRpgWorldSubsystem::ClickDialogButton(FName DialogId, FName ButtonId, FString& Error)
{
    if (!RequirePlayable(Error)) { return false; }
    // Visibility and enablement live in the runtime, so a rejected click leaves the panel exactly as it was.
    if (!Runtime.ClickDialogButton(DialogId, ButtonId, &Error)) { LastStatus = PlayerFacing(Error); LogDialogState(TEXT("click rejected")); return false; }
    LogDialogState(TEXT("click accepted"));
    UpdateVisuals(); return true;
}

void UAkUGCRpgWorldSubsystem::LogDialogState(const TCHAR* Why) const
{
    // One line per call keeps PIE acceptance readable without a HUD screenshot.
    const FAkUGCRpgSnapshot Snap = GetSnapshot();
    FString Visible;
    for (const FAkUGCRpgDialogState& Dialog : Snap.Dialogs)
    {
        if (!Dialog.bVisible) { continue; }
        Visible += FString::Printf(TEXT("%s("), *Dialog.DialogId.ToString());
        for (int32 Index = 0; Index < Dialog.Buttons.Num(); ++Index)
        {
            const FAkUGCRpgDialogButtonState& Button = Dialog.Buttons[Index];
            Visible += FString::Printf(TEXT("%s%s%s#%d"), Index > 0 ? TEXT(",") : TEXT(""),
                *Button.ButtonId.ToString(), Button.bEnabled ? TEXT("") : TEXT("/disabled"), Button.Clicks);
        }
        Visible += TEXT(") ");
    }
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpg] %s -> visible dialogs: %s status: %s"), Why,
        Visible.IsEmpty() ? TEXT("<none>") : *Visible, *LastStatus);
}

void UAkUGCRpgWorldSubsystem::SetClientSimulation(bool bEnabled)
{
    bClientSimulation = bEnabled;
    if (bEnabled)
    {
        // A real transport is not a metronome: let the lag follow the arrival wobble instead of assuming it away.
        Interpolator.SetAdaptive(true);
    }
    else
    {
        // Left the room: there is nobody to interpolate against, and stale samples would draw ghosts.
        Interpolator.Reset();
    }
}

void UAkUGCRpgWorldSubsystem::PushInterpolationSample(int32 Frame, double TimeSeconds)
{
    if (!bClientSimulation)
    {
        return;
    }
    TArray<FAkUGCRpgInterpSample> Samples;
    const auto Snapshot = Runtime.GetSnapshot();
    Samples.Reserve(Snapshot.Units.Num());
    for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
    {
        FAkUGCRpgInterpSample Sample;
        Sample.UnitId = Unit.Id;
        Sample.Location = Unit.Location;
        Samples.Add(Sample);
    }
    FString Error;
    // The arrival instant is wall-clock on purpose: jitter lives in *when frames show up*, not in where the sim says
    // they are on its own timeline.
    FAkUGCRpgInterpTrack Track;
    Track.Frame = Frame;
    Track.TimeSeconds = TimeSeconds;
    Track.Units = MoveTemp(Samples);
    const double ArrivalWall = GetWorld() ? GetWorld()->GetTimeSeconds() : TimeSeconds;
    if (!Interpolator.PushAt(Track, ArrivalWall, &Error))
    {
        // A duplicate or an older frame is a transport hiccup, not a reason to stop drawing.
        UE_LOG(LogTemp, Verbose, TEXT("[AkUGCRpgInterp] %s"), *Error);
    }
}

void UAkUGCRpgWorldSubsystem::Tick(float DeltaTime)
{
    if (!IsTickable()) { return; }
    if (bExternalClock)
    {
        // A room owns the clock; advancing here as well would play the match twice and desync every peer.
        // The guest only moves its *render* clock, which is what makes 20 committed frames a second look smooth.
        Interpolator.Advance(DeltaTime);
        RefreshPresentation();
        return;
    }
    FString TimeError;    if (!Runtime.AdvanceTime(DeltaTime, &TimeError))
    {
        LastStatus = PlayerFacing(TimeError);
        bMoving = false;
        return; // Failed time commands are atomic; never continue movement on a rejected tick.
    }
    UpdateVisuals();
    PlayPendingSounds();
}

void UAkUGCRpgWorldSubsystem::PlayPendingSounds()
{
    if (!GetWorld()) { return; }
    const auto Snapshot = Runtime.GetSnapshot();
    if (Snapshot.SoundEvents.Num() == 0) { return; }
    const auto& Document = Runtime.GetDocument();
    for (const auto& Event : Snapshot.SoundEvents)
    {
        // The cue carries an id only; the document is the single place a path lives, so a renamed or
        // missing asset degrades to a log line instead of breaking the tick.
        const auto* Definition = Document.Sounds.FindByPredicate(
            [&Event](const FAkUGCRpgSoundDefinition& Sound) { return Sound.Id == Event.Id; });
        auto* Cue = Definition ? LoadObject<USoundBase>(nullptr, *Definition->AssetPath) : nullptr;
        if (!Cue)
        {
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpg] sound %s skipped: could not load %s"),
                *Event.Id.ToString(), Definition ? *Definition->AssetPath : TEXT("<unregistered>"));
            continue;
        }
        if (Event.b3D)
        {
            UGameplayStatics::SpawnSoundAtLocation(this, Cue, Event.Location, FRotator::ZeroRotator,
                Event.Volume, Event.Pitch, 0.0f, nullptr, nullptr, Event.bLoop);
        }
        else
        {
            UGameplayStatics::SpawnSound2D(this, Cue, Event.Volume, Event.Pitch, 0.0f, nullptr,
                Event.bLoop, false);
        }
    }
    Runtime.DrainSoundEvents();
}

double UAkUGCRpgWorldSubsystem::GroundHeightAt(const FVector& Location) const
{
    // The document owns the surface: heightmap blend first, then authored plateaus on top of it.
    return AkUGCRpgGroundHeight(Runtime.GetDocument(), FVector2D(Location.X, Location.Y));
}

UStaticMeshComponent* UAkUGCRpgWorldSubsystem::AddPart(AActor* Owner, const TCHAR* MeshPath, const TCHAR* MaterialPath,
    const FVector& RelativeLocation, const FVector& Scale, const FRotator& Rotation)
{
    if (!Owner) { return nullptr; }
    auto* Part = NewObject<UStaticMeshComponent>(Owner);
    Owner->AddInstanceComponent(Part);
    if (auto* Root = Cast<USceneComponent>(Owner->GetRootComponent())) { Part->SetupAttachment(Root); }
    Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, MeshPath));
    Part->SetRelativeLocation(RelativeLocation); Part->SetRelativeScale3D(Scale); Part->SetRelativeRotation(Rotation);
    Part->SetMobility(EComponentMobility::Movable); Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if (auto* Material = LoadObject<UMaterialInterface>(nullptr, MaterialPath)) { Part->SetMaterial(0, Material); }
    Part->RegisterComponent();
    return Part;
}

void UAkUGCRpgWorldSubsystem::RebuildVisuals()
{
    if (!GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer) { return; }
    UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    UMaterialInterface* Ground = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/WoWAuthorized/OrcCitadel/M_OrcEarth.M_OrcEarth"));
    auto* Floor = GetWorld()->SpawnActor<AStaticMeshActor>(FVector(0,0,-3), FRotator::ZeroRotator);
    if (Floor)
    {
        auto* C = Floor->GetStaticMeshComponent(); C->SetMobility(EComponentMobility::Movable); C->SetStaticMesh(Plane);
        Floor->SetActorScale3D(FVector(100,100,1)); C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        C->SetCollisionResponseToAllChannels(ECR_Ignore); C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        if (Ground) { C->SetMaterial(0,Ground); } Environment.Add(Floor);
    }
    RebuildGeometry();
    UpdateVisuals();
}

void UAkUGCRpgWorldSubsystem::RebuildHeightmapMesh()
{
    const FAkUGCRpgHeightmap& Map = Runtime.GetDocument().Heightmap;
    if (Map.Columns < 2 || Map.Rows < 2 || Map.Heights.Num() != Map.Columns * Map.Rows) { return; }
    // One shared vertex lattice on the cell edges, so neighbouring cells never crack apart.
    const int32 GridX = Map.Columns + 1;
    const int32 GridY = Map.Rows + 1;
    TArray<FVector> Lattice;
    Lattice.SetNumUninitialized(GridX * GridY);
    for (int32 Row = 0; Row < GridY; ++Row)
    {
        for (int32 Column = 0; Column < GridX; ++Column)
        {
            const double X = Map.Origin.X + (Column - 0.5) * Map.CellSize;
            const double Y = Map.Origin.Y + (Row - 0.5) * Map.CellSize;
            bool bCovered = false;
            const double Z = AkUGCRpgHeightmapHeightAt(Map, FVector2D(X, Y), &bCovered);
            Lattice[Row * GridX + Column] = FVector(X, Y, bCovered ? Z : Map.Origin.Z);
        }
    }
    const TArray<EAkUGCRpgTerrainKind>* Surfaces = Map.Surfaces.Num() == Map.Columns * Map.Rows ? &Map.Surfaces : nullptr;
    const bool bLayers = AkUGCRpgHeightmapHasLayers(Map);
    // Cell layers are resolved once: a layered cell may hold a floor plus a blended overlay texture.
    TArray<uint8> CellFloor;
    TArray<uint8> CellOverlay;
    TArray<uint8> CellBlend;
    CellFloor.Init(static_cast<uint8>(EAkUGCRpgTerrainKind::Grass), Map.Columns * Map.Rows);
    CellOverlay.Init(static_cast<uint8>(EAkUGCRpgTerrainKind::Grass), Map.Columns * Map.Rows);
    CellBlend.Init(0, Map.Columns * Map.Rows);
    for (int32 Row = 0; Row < Map.Rows; ++Row)
    {
        for (int32 Column = 0; Column < Map.Columns; ++Column)
        {
            const int32 Index = Row * Map.Columns + Column;
            if (bLayers)
            {
                EAkUGCRpgTerrainKind Floor = EAkUGCRpgTerrainKind::Grass;
                EAkUGCRpgTerrainKind Overlay = EAkUGCRpgTerrainKind::Grass;
                int32 Blend = 0;
                AkUGCRpgHeightmapCellLayer(Map, Column, Row, Floor, Overlay, Blend);
                CellFloor[Index] = static_cast<uint8>(Floor);
                CellOverlay[Index] = static_cast<uint8>(Overlay);
                CellBlend[Index] = static_cast<uint8>(Blend);
            }
            else
            {
                CellFloor[Index] = static_cast<uint8>(Surfaces ? (*Surfaces)[Index] : EAkUGCRpgTerrainKind::Grass);
                CellOverlay[Index] = CellFloor[Index];
            }
        }
    }
    // Ordered dither that decides which sub-quads of a blended cell take the overlay texture.
    constexpr int32 Splat = 3;
    constexpr int32 SplatRank[Splat * Splat] = { 0, 4, 8, 2, 6, 1, 5, 3, 7 };
    for (uint8 KindIndex = 0; KindIndex < 4; ++KindIndex)
    {
        TArray<FVector> Verts; TArray<int32> Tris; TArray<FVector> Normals; TArray<FVector2D> UVs; TArray<FProcMeshTangent> Tangents;
        for (int32 Row = 0; Row + 1 < GridY; ++Row)
        {
            for (int32 Column = 0; Column + 1 < GridX; ++Column)
            {
                const int32 Cell = FMath::Min(Row, Map.Rows - 1) * Map.Columns + FMath::Min(Column, Map.Columns - 1);
                const uint8 Floor = CellFloor[Cell];
                const uint8 Overlay = CellOverlay[Cell];
                const int32 Blend = CellBlend[Cell];
                if (Floor != KindIndex && (Overlay != KindIndex || Blend <= 0)) { continue; }
                const FVector& L00 = Lattice[Row * GridX + Column];
                const FVector& L10 = Lattice[Row * GridX + Column + 1];
                const FVector& L11 = Lattice[(Row + 1) * GridX + Column + 1];
                const FVector& L01 = Lattice[(Row + 1) * GridX + Column];
                // A blended cell is splatted into 3x3 patches by weight, which reads as a soft war3 texture
                // transition without needing a per-vertex blend material.
                const int32 Steps = Blend > 0 && Floor != Overlay ? Splat : 1;
                const int32 OverlayPatches = FMath::RoundToInt(Blend / 255.0 * (Splat * Splat));
                const auto Corner = [&](double U, double V)
                {
                    const FVector Bottom = FMath::Lerp(L00, L10, U);
                    const FVector Top = FMath::Lerp(L01, L11, U);
                    return FMath::Lerp(Bottom, Top, V);
                };
                for (int32 SubY = 0; SubY < Steps; ++SubY)
                {
                    for (int32 SubX = 0; SubX < Steps; ++SubX)
                    {
                        const bool bOverlayPatch = Steps > 1 && SplatRank[SubY * Splat + SubX] < OverlayPatches;
                        if ((bOverlayPatch ? Overlay : Floor) != KindIndex) { continue; }
                        const double U0 = static_cast<double>(SubX) / Steps; const double U1 = static_cast<double>(SubX + 1) / Steps;
                        const double V0 = static_cast<double>(SubY) / Steps; const double V1 = static_cast<double>(SubY + 1) / Steps;
                        const int32 Base = Verts.Add(Corner(U0, V0));
                        Verts.Add(Corner(U1, V0));
                        Verts.Add(Corner(U1, V1));
                        Verts.Add(Corner(U0, V1));
                        Tris.Append({ Base, Base + 3, Base + 1, Base + 3, Base + 2, Base + 1 });
                        // Flat normals per quad keep the faceted, hand-painted look of a war3 heightmap.
                        const FVector Normal = FVector::CrossProduct(Verts[Base + 3] - Verts[Base], Verts[Base + 1] - Verts[Base]).GetSafeNormal();
                        const FVector Up = Normal.Z < 0.0 ? -Normal : Normal;
                        for (int32 Corner2 = 0; Corner2 < 4; ++Corner2) { Normals.Add(Up); }
                        UVs.Append({ FVector2D(Verts[Base].X, Verts[Base].Y) / 256.0, FVector2D(Verts[Base + 1].X, Verts[Base + 1].Y) / 256.0,
                            FVector2D(Verts[Base + 2].X, Verts[Base + 2].Y) / 256.0, FVector2D(Verts[Base + 3].X, Verts[Base + 3].Y) / 256.0 });
                        for (int32 Corner2 = 0; Corner2 < 4; ++Corner2) { Tangents.Add(FProcMeshTangent(1.0, 0.0, 0.0)); }
                    }
                }
            }
        }
        if (Tris.IsEmpty() || !GetWorld()) { continue; }
        auto* Actor = GetWorld()->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
        if (!Actor) { continue; }
        auto* Mesh = NewObject<UProceduralMeshComponent>(Actor);
        Actor->AddInstanceComponent(Mesh);
        Actor->SetRootComponent(Mesh);
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->RegisterComponent();
        Mesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, TArray<FLinearColor>(), Tangents, false);
        if (auto* M = LoadObject<UMaterialInterface>(nullptr, TerrainMaterialPath(KindIndex))) { Mesh->SetMaterial(0, M); }
        // Collision stays query-only so clicks reach the ground; blocking is decided by the document.
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
        Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        TerrainSections.Add(Actor);
    }
}

void UAkUGCRpgWorldSubsystem::RebuildGeometry()
{
    // Authored terrain and props are built from engine primitives plus fixed material presets: the document
    // names a preset, never an asset path, so user projects cannot load arbitrary content.
    const FAkUGCRpgDocument& Doc = Runtime.GetDocument();
    RebuildHeightmapMesh();
    for (const FAkUGCRpgTerrainPatch& Patch : Doc.Terrain)
    {
        // Cube is 100cm; scale by the patch size and hang the block below its top surface.
        const FVector Location(Patch.Center.X, Patch.Center.Y, Patch.Center.Z - Patch.Extent.Z);
        auto* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(Location, FRotator::ZeroRotator);
        if (!Actor) { continue; }
        auto* C = Actor->GetStaticMeshComponent(); C->SetMobility(EComponentMobility::Movable);
        C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        C->SetWorldScale3D(FVector(Patch.Extent.X / 50.0, Patch.Extent.Y / 50.0, Patch.Extent.Z / 50.0));
        // Collision stays query-only so clicks reach the surface; blocking is decided by the document.
        C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        C->SetCollisionResponseToAllChannels(ECR_Ignore); C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        const uint8 KindIndex = static_cast<uint8>(Patch.Kind);
        if (auto* M = LoadObject<UMaterialInterface>(nullptr, TerrainMaterialPath(KindIndex)))
        {
            C->SetMaterial(0, M);
        }
        Environment.Add(Actor);
    }
    for (const FAkUGCRpgDoodadDefinition& Doodad : Doc.Doodads)
    {
        auto* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(Doodad.Location, FRotator(0.0, Doodad.Yaw, 0.0));
        if (!Actor) { continue; }
        const float S = static_cast<float>(Doodad.Scale);
        auto* Root = Actor->GetStaticMeshComponent(); Root->SetMobility(EComponentMobility::Movable);
        // Destructible props must be clickable, so the cursor can target them; indestructible ones stay inert.
        Root->SetCollisionEnabled(Doodad.Health > 0 ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
        Root->SetCollisionResponseToAllChannels(ECR_Block);
        switch (Doodad.Kind)
        {
        case EAkUGCRpgDoodadKind::Tree:
            // Proportions matter as much as material: a 0.3-wide trunk under a canopy 260 units up reads as a pole.
            Root->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
            Root->SetRelativeScale3D(FVector(0.4f * S, 0.4f * S, 1.2f * S)); Root->SetRelativeLocation(FVector(0, 0, 60.0f * S));
            if (auto* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/WoWAuthorized/OrcCitadel/M_OrcWood.M_OrcWood"))) { Root->SetMaterial(0, M); }
            // Canopy in foliage colour: an earth-coloured cone disappeared into the ground it stood on.
            AddPart(Actor, TEXT("/Engine/BasicShapes/Cone.Cone"), TEXT("/Game/Village/Materials/Inst/MI_Vine.MI_Vine"),
                FVector(0, 0, 190.0f * S), FVector(2.4f * S, 2.4f * S, 2.0f * S), FRotator::ZeroRotator);
            break;
        case EAkUGCRpgDoodadKind::Rock:
            Root->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
            Root->SetRelativeScale3D(FVector(0.9f * S, 0.7f * S, 0.6f * S)); Root->SetRelativeLocation(FVector(0, 0, 25.0f * S));
            Root->SetRelativeRotation(FRotator(18.0f, 45.0f * Doodad.Yaw / 45.0f, 12.0f));
            if (auto* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_StoneWall.M_StoneWall"))) { Root->SetMaterial(0, M); }
            break;
        case EAkUGCRpgDoodadKind::Fence:
            Root->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
            Root->SetRelativeScale3D(FVector(1.6f * S, 0.12f * S, 0.9f * S)); Root->SetRelativeLocation(FVector(0, 0, 45.0f * S));
            if (auto* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_StoneGround.M_StoneGround"))) { Root->SetMaterial(0, M); }
            break;
        case EAkUGCRpgDoodadKind::Crate:
            Root->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
            Root->SetRelativeScale3D(FVector(0.6f * S, 0.6f * S, 0.6f * S)); Root->SetRelativeLocation(FVector(0, 0, 30.0f * S));
            if (auto* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_StoneGround.M_StoneGround"))) { Root->SetMaterial(0, M); }
            break;
        case EAkUGCRpgDoodadKind::Totem:
            Root->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
            Root->SetRelativeScale3D(FVector(0.22f * S, 0.22f * S, 1.8f * S)); Root->SetRelativeLocation(FVector(0, 0, 90.0f * S));
            if (auto* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_StoneWall.M_StoneWall"))) { Root->SetMaterial(0, M); }
            AddPart(Actor, TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Game/Art/Materials/M_EmissiveFire.M_EmissiveFire"),
                FVector(0, 0, 200.0f * S), FVector(0.45f * S), FRotator::ZeroRotator);
            break;
        default:
            Actor->Destroy();
            continue;
        }
        Environment.Add(Actor);
        DoodadVisuals.Add(Doodad.Id, Actor);
    }
}

AActor* UAkUGCRpgWorldSubsystem::SpawnVisual(const FAkUGCRpgUnitState& Unit)
{
    const auto* Def = Runtime.GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Unit.UnitId; });
    if (!Def || !GetWorld()) { return nullptr; }
    const float VisualScale = static_cast<float>(FMath::Clamp(Def->VisualScale, 0.2, 4.0));
    // A document can hand the unit a real model (`model`); when it does, the model's own material and proportions win and
    // the primitive silhouette below is only the fallback. The vertical offset keeps the feet on the ground instead of
    // the pivot: imported meshes carry their own origin, unlike the engine primitives whose pivot is the centre.
    if (!Def->VisualModel.IsEmpty())
    {
        // A skeletal mesh gets its own actor: it needs a SkeletalMeshComponent plus a play queue, which a static mesh
        // actor cannot host. The clip set is resolved once here and cached, so the update loop only toggles idle/walk.
        if (USkeletalMesh* SkelModel = LoadObject<USkeletalMesh>(nullptr, *Def->VisualModel))
        {
            auto* Actor = GetWorld()->SpawnActor<ASkeletalMeshActor>(Unit.Location + FVector(0, 0, 90), FRotator::ZeroRotator);
            if (!Actor) { return nullptr; }
            USkeletalMeshComponent* Skel = Actor->GetSkeletalMeshComponent();
            Skel->SetMobility(EComponentMobility::Movable);
            Skel->SetSkeletalMesh(SkelModel);
            Skel->SetWorldScale3D(FVector(VisualScale));
            Skel->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            Skel->SetCollisionResponseToAllChannels(ECR_Ignore);
            Skel->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
            const FBoxSphereBounds SkelBounds = SkelModel->GetBounds();
            VisualMeshOffsets.Add(Unit.Id, -90.0 - (SkelBounds.Origin.Z - SkelBounds.BoxExtent.Z) * VisualScale);
            VisualMeshHeights.Add(Unit.Id, SkelBounds.BoxExtent.Z * 2.0 * VisualScale);
            FAkUGCRpgAnimationSet Clips;
            if (FAkUGCRpgAnimationSet::ResolveForModel(Def->VisualModel, Clips))
            {
                UnitClips.Add(Unit.Id, Clips);
                Skel->SetAnimationMode(EAnimationMode::AnimationSingleNode);
                if (UAnimSequence* Idle = LoadObject<UAnimSequence>(nullptr, *Clips.ClipFor(false)))
                {
                    Skel->PlayAnimation(Idle, true);
                    PlayingClip.Add(Unit.Id, Idle);
                }
            }
            // Registering here (not only at the end of the function) matters: the update loop looks the actor up by unit
            // id, and an unregistered skeletal unit would be respawned every frame.
            Visuals.Add(Unit.Id, Actor);
            PreviousLocations.Add(Unit.Id, Unit.Location);
            return Actor;
        }
        if (UStaticMesh* Model = LoadObject<UStaticMesh>(nullptr, *Def->VisualModel))
        {
            auto* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(Unit.Location + FVector(0, 0, 90), FRotator::ZeroRotator);
            if (!Actor) { return nullptr; }
            auto* C = Actor->GetStaticMeshComponent();
            C->SetMobility(EComponentMobility::Movable);
            C->SetStaticMesh(Model);
            const FBoxSphereBounds Bounds = Model->GetBounds();
            const FVector Scaled = Bounds.BoxExtent * 2.0 * VisualScale;
            C->SetWorldScale3D(FVector(VisualScale));
            C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            C->SetCollisionResponseToAllChannels(ECR_Ignore);
            C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
            // The caller places the actor at ground + 90 (the primitive pivot); undo that and sit the model's own
            // bounding-box bottom on the ground instead.
            VisualMeshOffsets.Add(Unit.Id, -90.0 - (Bounds.Origin.Z - Bounds.BoxExtent.Z) * VisualScale);
            VisualMeshHeights.Add(Unit.Id, Scaled.Z);
            return Actor;
        }
    }
    // Silhouette first: a scout, a brute and a chieftain have to be tellable apart before anything is clicked. The
    // document owns the choice (`shape` / `visualScale`), so a map can restyle its units without a code change.
    const TCHAR* ShapePath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
    switch (Def->Shape)
    {
    case EAkUGCRpgUnitShape::Cube: ShapePath = TEXT("/Engine/BasicShapes/Cube.Cube"); break;
    case EAkUGCRpgUnitShape::Sphere: ShapePath = TEXT("/Engine/BasicShapes/Sphere.Sphere"); break;
    case EAkUGCRpgUnitShape::Cone: ShapePath = TEXT("/Engine/BasicShapes/Cone.Cone"); break;
    case EAkUGCRpgUnitShape::Cylinder:
    case EAkUGCRpgUnitShape::Auto:
    default: break;
    }
    UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, ShapePath);
    {
        auto* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(Unit.Location + FVector(0,0,90), FRotator::ZeroRotator);
        if (!Actor) { return nullptr; }
        auto* C = Actor->GetStaticMeshComponent(); C->SetMobility(EComponentMobility::Movable); C->SetStaticMesh(Cylinder);
        C->SetWorldScale3D(FVector(0.75, 0.75, 1.8) * VisualScale);
        C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        C->SetCollisionResponseToAllChannels(ECR_Ignore); C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        // A coloured unit has to use the material that actually owns the tint parameter: the hostile material is an
        // environment shader without `BaseTint`, so tinting through it silently did nothing.
        const bool bTinted = !Def->VisualColor.IsEmpty();
        const TCHAR* MatPath = (Def->Faction == EAkUGCRpgFaction::Friendly || bTinted)
            ? TEXT("/Game/Art/Materials/M_UnitBody.M_UnitBody")
            : TEXT("/Game/Art/Materials/M_StoneWall.M_StoneWall");
        if (auto* M = LoadObject<UMaterialInterface>(nullptr, MatPath)) { C->SetMaterial(0,M); }
        // Per-unit tint: a scout, a brute and a chieftain must differ by colour as well as by silhouette. The tint goes
        // through a dynamic instance so the shared material asset stays untouched.
        if (!Def->VisualColor.IsEmpty() && Def->VisualColor.Len() == 7)
        {
            const FColor Parsed = FColor::FromHex(Def->VisualColor.Mid(1));
            const FLinearColor Tint(Parsed);
            if (auto* Dynamic = C->CreateAndSetMaterialInstanceDynamic(0))
            {
                // The asset's own parameter name, plus the two most common alternatives, so a re-authored material
                // keeps working without touching code.
                Dynamic->SetVectorParameterValue(TEXT("BaseTint"), Tint);
                Dynamic->SetVectorParameterValue(TEXT("Color"), Tint);
                Dynamic->SetVectorParameterValue(TEXT("BaseColor"), Tint);
            }
        }
        if (Def->Faction == EAkUGCRpgFaction::Hostile && Def->Shape == EAkUGCRpgUnitShape::Auto)
        {
            auto* Mesh = LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/WoWAuthorized/Creatures/Gnoll/SK_WoW_Gnoll.SK_WoW_Gnoll"));
            if (Mesh)
            {
                auto* Sk = NewObject<USkeletalMeshComponent>(Actor); Actor->AddInstanceComponent(Sk); Sk->SetupAttachment(C);
                Sk->SetSkeletalMesh(Mesh); Sk->SetRelativeLocation(FVector(0,0,-50));
                Sk->SetRelativeScale3D(FVector(1.08/0.75,1.08/0.75,1.08/1.8)); Sk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Sk->RegisterComponent(); C->SetVisibility(false,false);
            }
        }
        // Name tags are drawn by the HUD: TextRender fonts are pre-baked without CJK glyphs.
        Visuals.Add(Unit.Id,Actor); PreviousLocations.Add(Unit.Id,Unit.Location);
        return Actor;
    }
}

void UAkUGCRpgWorldSubsystem::UpdateVisuals()
{
    if (!GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer) { return; }
    const auto Snapshot = Runtime.GetSnapshot();
    // Decayed runtime-created units leave the snapshot; their actors go with them.
    for (auto It = Visuals.CreateIterator(); It; ++It)
    {
        if (!Snapshot.Units.ContainsByPredicate([&](const auto& U) { return U.Id == It.Key(); }))
        {
            if (AActor* Stale = It.Value().Get()) { Stale->Destroy(); }
            PreviousLocations.Remove(It.Key());
            It.RemoveCurrent();
        }
    }
    // Ground items: picked-up ones leave the snapshot; new drops get a small labelled marker.
    for (auto It = GroundVisuals.CreateIterator(); It; ++It)
    {
        if (!Snapshot.GroundItems.ContainsByPredicate([&](const auto& G) { return G.Id == It.Key(); }))
        {
            if (AActor* Stale = It.Value().Get()) { Stale->Destroy(); }
            It.RemoveCurrent();
        }
    }
    for (const auto& Ground : Snapshot.GroundItems)
    {
        if (FindGroundItemVisual(Ground.Id)) { continue; }
        auto* Marker = GetWorld()->SpawnActor<AStaticMeshActor>(Ground.Location + FVector(0,0,25), FRotator(0,45,0));
        if (!Marker) { continue; }
        auto* C = Marker->GetStaticMeshComponent(); C->SetMobility(EComponentMobility::Movable);
        C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        C->SetWorldScale3D(FVector(0.35)); C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if (auto* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_UnitBody.M_UnitBody"))) { C->SetMaterial(0, M); }
        GroundVisuals.Add(Ground.Id, Marker);
    }
    // Destroyed props leave the world: the runtime already stops their blocking, the actor just hides.
    for (const auto& Prop : Snapshot.Doodads)
    {
        const auto Weak = DoodadVisuals.FindRef(Prop.Id);
        if (AActor* Actor = Weak.Get()) { Actor->SetActorHiddenInGame(Prop.bDestroyed); }
    }
    for (const auto& Unit : Snapshot.Units)
    {
        auto* Actor = FindVisual(Unit.Id);        if (!Actor) { Actor = SpawnVisual(Unit); }
        if (!Actor) { continue; }
        Actor->SetActorHiddenInGame(!Unit.bAlive); Actor->SetActorEnableCollision(Unit.bAlive);
        // The simulation's position is the truth; the interpolated one is only what the guest is allowed to draw.
        // Everything below (rotation, ground height) works off the drawn position so the body never separates
        // from its own facing.
        FVector Drawn = Unit.Location;
        if (Interpolator.IsRunning())
        {
            FVector Smoothed;
            if (Interpolator.Sample(Unit.Id, Smoothed) != EAkUGCRpgInterpMode::Missing)
            {
                Drawn = Smoothed;
            }
        }
        const FVector Prev = PreviousLocations.FindRef(Unit.Id);
        const FVector Movement = Drawn - Prev;
        // Heightmap documents already carry the ground height in Location.Z; plateaus only raise the visual.
        const double StandingZ = FMath::Max(Drawn.Z, GroundHeightAt(Drawn));
        Actor->SetActorLocation(FVector(Drawn.X, Drawn.Y, StandingZ + 90.0 + VisualMeshOffsets.FindRef(Unit.Id)));
        // Locomotion: a skeletal unit walks while it is actually translating, and idles otherwise. Reading the drawn
        // movement keeps this in step with interpolation, so a guest and the host see the same state.
        if (const FAkUGCRpgAnimationSet* Clips = UnitClips.Find(Unit.Id))
        {
            if (auto* SkelActor = Cast<ASkeletalMeshActor>(Actor))
            {
                const bool bUnitMoving = Movement.SizeSquared2D() > 1.0;
                const FString& Wanted = Clips->ClipFor(bUnitMoving);
                UAnimSequence* Current = PlayingClip.FindRef(Unit.Id);
                if (!Wanted.IsEmpty() && (!Current || !Current->GetPathName().Equals(Wanted, ESearchCase::IgnoreCase)))
                {
                    if (UAnimSequence* Next = LoadObject<UAnimSequence>(nullptr, *Wanted))
                    {
                        if (USkeletalMeshComponent* Skel = SkelActor->GetSkeletalMeshComponent())
                        {
                            Skel->PlayAnimation(Next, true);
                            PlayingClip.Add(Unit.Id, Next);
                        }
                    }
                }
            }
        }
        if (Movement.SizeSquared2D() > 0.01) { Actor->SetActorRotation(FRotator(0,Movement.Rotation().Yaw,0)); }
        PreviousLocations.Add(Unit.Id,Drawn);
    }
}

FString UAkUGCRpgWorldSubsystem::PlayerFacing(const FString& RuntimeError)
{
    struct FPhrase { const TCHAR* Key; const TCHAR* Text; };
    static const FPhrase Phrases[] = {
        { TEXT("on cooldown"), TEXT("技能冷却中。") },
        { TEXT("Not enough mana"), TEXT("法力不足。") },
        { TEXT("No suitable target"), TEXT("施法范围内没有合适的目标。") },
        { TEXT("invalid for this ability or out of range"), TEXT("目标不适合这个技能，或超出了施法距离。") },
        { TEXT("stunned"), TEXT("处于眩晕状态，无法行动。") },
        { TEXT("caster is dead"), TEXT("施法者已经倒下。") },
        { TEXT("does not have this ability"), TEXT("该单位没有这个技能。") },
        { TEXT("No item in that slot"), TEXT("这一格物品栏是空的。") },
        { TEXT("cannot be used"), TEXT("这件物品不能使用。") },
        { TEXT("live Friendly source"), TEXT("只有存活的友方单位可以这样做。") },
        { TEXT("Interact requires a live"), TEXT("交互目标已不存在。") },
        { TEXT("operation budget"), TEXT("触发器执行超出预算，本次操作已撤销。") },
        { TEXT("depth exceeded"), TEXT("触发器嵌套过深，本次操作已撤销。") },
        { TEXT("firing budget"), TEXT("计时器在一帧内触发过多，本次时间推进已撤销。") },
        { TEXT("cap ("), TEXT("数量已达上限，本次操作已撤销。") },
        { TEXT("divides by zero"), TEXT("表达式除以零，本次操作已撤销。") },
        { TEXT("Repeat count"), TEXT("重复次数超出 0-1000 范围，本次操作已撤销。") },
        { TEXT("count must be"), TEXT("数量超出允许范围，本次操作已撤销。") },
        { TEXT("amount must be"), TEXT("数值超出允许范围，本次操作已撤销。") },
        { TEXT("damage must be"), TEXT("伤害数值无效。") },
        { TEXT("clock"), TEXT("游戏时钟异常，本次时间推进已撤销。") },
        { TEXT("precision"), TEXT("游戏时钟异常，本次时间推进已撤销。") },
        { TEXT("overflow"), TEXT("数值溢出，本次操作已撤销。") },
        { TEXT("spatial budget"), TEXT("单位移动超出了地图范围。") },
        { TEXT("blocked by terrain"), TEXT("前方被地形或装饰物挡住，换个方向。") },
        { TEXT("finite bounded coordinates"), TEXT("目标位置无效。") },
        { TEXT("time advance"), TEXT("时间推进数值无效。") },
        { TEXT("loaded and started"), TEXT("试玩尚未开始。") },
        { TEXT("live registered"), TEXT("单位已经倒下或不存在。") },
        { TEXT("dialog is not visible"), TEXT("这个对话当前没有显示。") },
        { TEXT("button is disabled"), TEXT("这个按钮现在不可点击。") },
        { TEXT("not registered on this dialog"), TEXT("对话里没有这个按钮。") },
        { TEXT("not registered"), TEXT("引用的对象不存在。") },
    };
    for (const FPhrase& Phrase : Phrases)
    {
        if (RuntimeError.Contains(Phrase.Key)) { return Phrase.Text; }
    }
    if (RuntimeError.IsEmpty()) { return FString(); }
    // Players never see raw English; developers find the original in the log.
    UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpg] Unmapped runtime error shown as a generic notice: %s"), *RuntimeError);
    return TEXT("操作未完成（详细原因已写入日志）。");
}
