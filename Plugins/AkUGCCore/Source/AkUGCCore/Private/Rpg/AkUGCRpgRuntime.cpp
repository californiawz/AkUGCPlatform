#include "Rpg/AkUGCRpgRuntime.h"

#include "Rpg/AkUGCRpgFormation.h"
#include "Misc/Crc.h"

namespace AkUGCRpgRuntimePrivate
{
    constexpr int32 DefaultRandomSeed = 20260101;

    bool Fail(FString* Error, const TCHAR* Message)
    {
        if (Error) { *Error = Message; }
        return false;
    }

    bool Succeed(FString* Error)
    {
        if (Error) { Error->Reset(); }
        return true;
    }

    bool Inside(FVector Location, const FAkUGCRpgRegionDefinition& Region)
    {
        const FVector Delta = Location - Region.Center;
        return FMath::Abs(Delta.X) <= Region.Extent.X
            && FMath::Abs(Delta.Y) <= Region.Extent.Y && FMath::Abs(Delta.Z) <= Region.Extent.Z;
    }

    bool ValidLocation(FVector Location)
    {
        return FMath::IsFinite(Location.X) && FMath::IsFinite(Location.Y) && FMath::IsFinite(Location.Z)
            && FMath::Abs(Location.X) <= AkUGCRpgLimits::MaxCoordinate
            && FMath::Abs(Location.Y) <= AkUGCRpgLimits::MaxCoordinate
            && FMath::Abs(Location.Z) <= AkUGCRpgLimits::MaxCoordinate;
    }

    bool Narrow(int64 Wide, int32& Result, FString* Error)
    {
        if (Wide < MIN_int32 || Wide > MAX_int32) { return Fail(Error, TEXT("RPG integer overflow; command rolled back.")); }
        Result = static_cast<int32>(Wide);
        return true;
    }

    bool Add(int32 Current, int32 Amount, int32& Result, FString* Error)
    {
        return Narrow(static_cast<int64>(Current) + static_cast<int64>(Amount), Result, Error);
    }

    bool Spend(int32& Budget, FString* Error)
    {
        if (Budget >= AkUGCRpgLimits::MaxEventOperations) { return Fail(Error, TEXT("RPG event operation budget exceeded; command rolled back.")); }
        ++Budget;
        return true;
    }

    FAkUGCRpgUnitState* Unit(FAkUGCRpgSnapshot& State, FName Id)
    {
        return State.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == Id; });
    }

    bool Compare(int32 Left, EAkUGCRpgConditionOperator Operator, int32 Right)
    {
        switch (Operator)
        {
        case EAkUGCRpgConditionOperator::Equal: return Left == Right;
        case EAkUGCRpgConditionOperator::NotEqual: return Left != Right;
        case EAkUGCRpgConditionOperator::Less: return Left < Right;
        case EAkUGCRpgConditionOperator::GreaterOrEqual: return Left >= Right;
        case EAkUGCRpgConditionOperator::Greater: return Left > Right;
        case EAkUGCRpgConditionOperator::LessOrEqual: return Left <= Right;
        default: return false;
        }
    }

    bool Enemies(EAkUGCRpgFaction A, EAkUGCRpgFaction B)
    {
        return (A == EAkUGCRpgFaction::Friendly && B == EAkUGCRpgFaction::Hostile) || (A == EAkUGCRpgFaction::Hostile && B == EAkUGCRpgFaction::Friendly);
    }

    /** Slot of an owner, or nullptr when the slot does not exist or is closed. */
    const FAkUGCRpgPlayerState* ActiveSlot(const TArray<FAkUGCRpgPlayerState>& Players, FName Owner)
    {
        if (Owner.IsNone()) { return nullptr; }
        const auto* Slot = Players.FindByPredicate([Owner](const FAkUGCRpgPlayerState& S) { return S.Id == Owner; });
        return (Slot && Slot->bActive) ? Slot : nullptr;
    }

    /** Handicap of an owner's active slot; closed and unknown owners keep 1.0. */
    double HandicapOfSlot(const TArray<FAkUGCRpgPlayerState>& Players, FName Owner)
    {
        const auto* Slot = ActiveSlot(Players, Owner);
        return Slot ? Slot->Handicap : 1.0;
    }

    TSet<FName> RegionsAt(const FAkUGCRpgDocument& Document, FVector Location)
    {
        TSet<FName> Result;
        for (const auto& R : Document.Regions) { if (Inside(Location, R)) { Result.Add(R.Id); } }
        return Result;
    }

    /** Locals never shadow globals (validation forbids it), so the innermost scope is searched first. */
    const int32* FindScalar(const FAkUGCRpgSnapshot& State, FName Id)
    {
        if (State.Scopes.Num() > 0)
        {
            for (const FAkUGCRpgVariableValues& Values : State.Scopes.Last().Locals)
            {
                if (Values.Id == Id) { return Values.Values.Num() > 0 ? &Values.Values[0] : nullptr; }
            }
        }
        return State.Variables.Find(Id);
    }

    const FAkUGCRpgVariableValues* FindArray(const FAkUGCRpgSnapshot& State, FName Id)
    {
        if (State.Scopes.Num() > 0)
        {
            for (const FAkUGCRpgVariableValues& Values : State.Scopes.Last().Locals)
            {
                if (Values.Id == Id) { return Values.Values.Num() > 1 ? &Values : nullptr; }
            }
        }
        for (const FAkUGCRpgVariableValues& Values : State.Arrays) { if (Values.Id == Id) { return &Values; } }
        return nullptr;
    }

    int32* FindMutableScalar(FAkUGCRpgSnapshot& State, FName Id)
    {
        if (State.Scopes.Num() > 0)
        {
            for (FAkUGCRpgVariableValues& Values : State.Scopes.Last().Locals)
            {
                if (Values.Id == Id && Values.Values.Num() > 0) { return &Values.Values[0]; }
            }
        }
        return State.Variables.Find(Id);
    }

    FAkUGCRpgVariableValues* FindMutableArray(FAkUGCRpgSnapshot& State, FName Id)
    {
        return const_cast<FAkUGCRpgVariableValues*>(FindArray(State, Id));
    }

    /** Every trigger call gets a fresh scope, so locals start at their declared values and never leak out. */
    void PushScope(FAkUGCRpgSnapshot& State, const FAkUGCRpgTriggerDefinition& T)
    {
        FAkUGCRpgScope Scope; Scope.TriggerId = T.Id;
        for (const FAkUGCRpgVariableDefinition& Local : T.Locals)
        {
            FAkUGCRpgVariableValues Values; Values.Id = Local.Id;
            Values.Values.Init(Local.InitialValue, Local.ArraySize > 0 ? Local.ArraySize : 1);
            Scope.Locals.Add(MoveTemp(Values));
        }
        State.Scopes.Add(MoveTemp(Scope));
    }

    /** Out-of-range array indices clamp into the declared bounds instead of failing the trigger. */
    int32 ClampIndex(int64 Index, int32 Count)
    {
        return Count <= 0 ? 0 : static_cast<int32>(FMath::Clamp<int64>(Index, 0, Count - 1));
    }

    FString Interpolate(const FAkUGCRpgSnapshot& State, const FString& Text)
    {
        FString Result;
        int32 Cursor = 0;
        FAkUGCRpgDocumentCodec::VisitPlaceholders(Text, [&](int32 Start, int32 Length, FName Id)
        {
            Result += Text.Mid(Cursor, Start - Cursor);
            const int32* Found = FindScalar(State, Id);
            Result += FString::FromInt(Found ? *Found : 0);
            Cursor = Start + Length;
        });
        Result += Text.Mid(Cursor);
        return Result;
    }
}

bool FAkUGCRpgRuntime::ImportState(const FAkUGCRpgSnapshot& In, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!bLoaded) { return Fail(Error, TEXT("no map is loaded; a state pack cannot be adopted onto nothing")); }
    if (!In.bStarted) { return Fail(Error, TEXT("state pack is not a started world")); }
    if (!FMath::IsFinite(In.ElapsedGameSeconds) || In.ElapsedGameSeconds < 0.0)
    {
        return Fail(Error, TEXT("state pack has an invalid game clock"));
    }
    Snapshot = In;
    // The debugger trace is local diagnostic output, not simulation: a peer must never adopt another machine's.
    Snapshot.DebugTrace.Reset();
    // Routing is derived, not stored: rebuilding it from the adopted doodads keeps the gaps the match already broke.
    if (bHasNavGrid || AkUGCRpgHasHeightmap(Document))
    {
        const TSet<FName> Broken = BrokenDoodads(Snapshot);
        bHasNavGrid = AkUGCRpgBuildNavGrid(Document, NavGrid, &Broken);
    }
    return true;
}

bool FAkUGCRpgRuntime::Load(const FAkUGCRpgDocument& InDocument, FString* Error)
{
    if (!FAkUGCRpgDocumentCodec::Validate(InDocument, Error)) { return false; }
    FAkUGCRpgSnapshot Candidate;
    for (const auto& V : InDocument.Variables)
    {
        if (V.ArraySize > 0)
        {
            FAkUGCRpgVariableValues Values; Values.Id = V.Id; Values.Values.Init(V.InitialValue, V.ArraySize);
            Candidate.Arrays.Add(MoveTemp(Values));
        }
        else { Candidate.Variables.Add(V.Id, V.InitialValue); }
    }
    for (const auto& I : InDocument.Items) { Candidate.Inventory.Add(I.Id, 0); }
    for (const auto& P : InDocument.Players)
    {
        FAkUGCRpgPlayerState Slot; Slot.Id = P.Id; Slot.Team = P.Team; Slot.Handicap = P.Handicap;
        // A closed slot (author closed it, or nobody controls it) never takes part in play.
        Slot.bActive = P.bActive && P.Control != EAkUGCRpgPlayerControl::None;
        Candidate.Players.Add(Slot);
    }
    for (const auto& P : InDocument.Players)
    {
        if (P.Control == EAkUGCRpgPlayerControl::Human && AkUGCRpgRuntimePrivate::ActiveSlot(Candidate.Players, P.Id))
        { Candidate.LocalPlayer = P.Id; break; }
    }
    if (Candidate.LocalPlayer.IsNone())
    {
        for (const auto& Slot : Candidate.Players) { if (Slot.bActive) { Candidate.LocalPlayer = Slot.Id; break; } }
    }
    for (const auto& E : InDocument.Entities)
    {
        const auto* Definition = InDocument.Units.FindByPredicate(
            [&E](const FAkUGCRpgUnitDefinition& U) { return U.Id == E.UnitId; });
        FAkUGCRpgUnitState U; U.Id = E.Id; U.UnitId = E.UnitId; U.Location = E.Location; U.HomeLocation = E.Location; U.Owner = E.Owner;
        // Handicap scales authored units' health, so a strong slot literally starts tougher.
        U.MaximumHealth = Definition->MaxHealth * AkUGCRpgRuntimePrivate::HandicapOfSlot(Candidate.Players, U.Owner);
        U.CurrentHealth = U.MaximumHealth; U.bAlive = true;
        U.Mana = U.MaximumMana = Definition->MaxMana;
        Candidate.Units.Add(U);
        Candidate.RegionMembership.Add(E.Id, AkUGCRpgRuntimePrivate::RegionsAt(InDocument, E.Location));
    }
    for (const auto& T : InDocument.Triggers) { if (!T.bEnabled) { Candidate.DisabledTriggers.Add(T.Id); } }
    for (const auto& Q : InDocument.Quests)
    {
        FAkUGCRpgQuestProgress Progress; Progress.QuestId = Q.Id;
        Progress.Objectives.Init(0, Q.Objectives.Num());
        Candidate.Quests.Add(MoveTemp(Progress));
    }
    Candidate.TimerDueTimes.Init(-1.0, InDocument.Triggers.Num());
    for (const auto& Dialog : InDocument.Dialogs)
    {
        FAkUGCRpgDialogState State;
        State.DialogId = Dialog.Id;
        for (const auto& Button : Dialog.Buttons)
        {
            FAkUGCRpgDialogButtonState ButtonState;
            ButtonState.ButtonId = Button.Id;
            ButtonState.bEnabled = Button.bEnabled;
            State.Buttons.Add(ButtonState);
        }
        Candidate.Dialogs.Add(MoveTemp(State));
    }
    for (const auto& Doodad : InDocument.Doodads)
    {
        FAkUGCRpgDoodadState State;
        State.Id = Doodad.Id;
        State.Health = Doodad.Health;
        Candidate.Doodads.Add(State);
    }
    Candidate.Random.Initialize(AkUGCRpgRuntimePrivate::DefaultRandomSeed);
    Document = InDocument;
    // Grid pathing needs authored height so units follow real terrain; patch-only documents keep sliding.
    bHasNavGrid = false;
    NavGrid = FAkUGCRpgNavGrid();
    if (AkUGCRpgHasHeightmap(InDocument)) { bHasNavGrid = AkUGCRpgBuildNavGrid(InDocument, NavGrid); }
    Snapshot = MoveTemp(Candidate);
    bLoaded = true;
    return AkUGCRpgRuntimePrivate::Succeed(Error);
}

bool FAkUGCRpgRuntime::SetRandomSeed(int32 Seed, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!bLoaded || Snapshot.bStarted) { return Fail(Error, TEXT("RPG random seed may only change between Load and Start.")); }
    Snapshot.Random.Initialize(Seed);
    return Succeed(Error);
}

int32 FAkUGCRpgRuntime::DocumentSeed(const FString& DocumentJson)
{
    // CRC32 rather than a random draw: the value has to be a pure function of the text both peers loaded. The mask
    // keeps it inside the positive int32 range the runtime's stream expects.
    return static_cast<int32>(FCrc::StrCrc32(*DocumentJson) & 0x7fffffff);
}

bool FAkUGCRpgRuntime::RequireStarted(FString* Error) const
{
    return (bLoaded && Snapshot.bStarted)
        || AkUGCRpgRuntimePrivate::Fail(Error, TEXT("RPG runtime must be loaded and started."));
}

const FAkUGCRpgUnitDefinition* FAkUGCRpgRuntime::Definition(FName UnitId) const
{
    return Document.Units.FindByPredicate([UnitId](const FAkUGCRpgUnitDefinition& U) { return U.Id == UnitId; });
}

EAkUGCRpgFaction FAkUGCRpgRuntime::FactionOf(const FAkUGCRpgUnitState& U) const
{
    const auto* Def = Definition(U.UnitId);
    return Def ? Def->Faction : EAkUGCRpgFaction::Neutral;
}

const FAkUGCRpgPlayerState* FAkUGCRpgRuntime::PlayerState(FName PlayerId) const
{
    if (PlayerId.IsNone()) { return nullptr; }
    return Snapshot.Players.FindByPredicate([PlayerId](const FAkUGCRpgPlayerState& S) { return S.Id == PlayerId; });
}

FName FAkUGCRpgRuntime::ActiveOwnerOf(const FAkUGCRpgUnitState& U) const
{
    return AkUGCRpgRuntimePrivate::ActiveSlot(Snapshot.Players, U.Owner) ? U.Owner : NAME_None;
}

double FAkUGCRpgRuntime::HandicapOf(const FAkUGCRpgUnitState& U) const
{
    return AkUGCRpgRuntimePrivate::HandicapOfSlot(Snapshot.Players, U.Owner);
}

FName FAkUGCRpgRuntime::GetUnitOwner(FName UnitId) const
{
    const auto* U = Snapshot.Units.FindByPredicate([UnitId](const FAkUGCRpgUnitState& S) { return S.Id == UnitId; });
    return U ? U->Owner : NAME_None;
}

bool FAkUGCRpgRuntime::SetUnitOwner(FName UnitId, FName Owner, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    auto* U = Snapshot.Units.FindByPredicate([UnitId](const FAkUGCRpgUnitState& S) { return S.Id == UnitId; });
    if (!U) { return Fail(Error, TEXT("RPG ownership change references an unknown unit.")); }
    if (!Owner.IsNone() && !PlayerState(Owner)) { return Fail(Error, TEXT("RPG ownership must name an authored player slot.")); }
    U->Owner = Owner;
    return Succeed(Error);
}

EAkUGCRpgRelation FAkUGCRpgRuntime::RelationBetween(const FAkUGCRpgUnitState& A, const FAkUGCRpgUnitState& B) const
{
    const FName OwnerA = ActiveOwnerOf(A), OwnerB = ActiveOwnerOf(B);
    const auto* SlotA = PlayerState(OwnerA);
    const auto* SlotB = PlayerState(OwnerB);
    if (SlotA && SlotB)
    {
        // Two live slots: the team decides, so teammates never fight and other teams always do.
        return SlotA->Team == SlotB->Team ? EAkUGCRpgRelation::Allied : EAkUGCRpgRelation::Hostile;
    }
    if (SlotA || SlotB)
    {
        // One owned unit against an authored unowned one: the definition faction still says who it fights.
        switch (FactionOf(SlotA ? B : A))
        {
        case EAkUGCRpgFaction::Hostile: return EAkUGCRpgRelation::Hostile;
        case EAkUGCRpgFaction::Friendly: return EAkUGCRpgRelation::Allied;
        default: return EAkUGCRpgRelation::Neutral;
        }
    }
    const EAkUGCRpgFaction SideA = FactionOf(A), SideB = FactionOf(B);
    if (AkUGCRpgRuntimePrivate::Enemies(SideA, SideB)) { return EAkUGCRpgRelation::Hostile; }
    return SideA == SideB ? EAkUGCRpgRelation::Allied : EAkUGCRpgRelation::Neutral;
}

double FAkUGCRpgRuntime::SpeedMultiplier(const FAkUGCRpgUnitState& U) const
{
    double Result = 1.0;
    for (const auto& B : U.Buffs)
    {
        if (const auto* Def = Document.Buffs.FindByPredicate([&B](const FAkUGCRpgBuffDefinition& D) { return D.Id == B.BuffId; })) { Result *= Def->MoveSpeedMultiplier; }
    }
    return Result;
}

double FAkUGCRpgRuntime::AttackBonus(const FAkUGCRpgUnitState& U) const
{
    double Result = 0.0;
    for (const auto& B : U.Buffs)
    {
        if (const auto* Def = Document.Buffs.FindByPredicate([&B](const FAkUGCRpgBuffDefinition& D) { return D.Id == B.BuffId; })) { Result += Def->AttackDamageBonus; }
    }
    for (const FName Item : U.Items) { if (const auto* Def = ItemDef(Item)) { Result += Def->AttackBonus; } }
    // Levelling is part of the weapon: a hero that climbed three levels hits harder with or without gear.
    if (const auto* Def = Definition(U.UnitId))
    {
        Result += Def->LevelDamageGrowth * FMath::Max(0, U.Level - 1);
    }
    return Result;
}

double FAkUGCRpgRuntime::RadiusOf(const FAkUGCRpgUnitState& Unit) const
{
    const auto* Def = Definition(Unit.UnitId);
    // A body radius is a footprint, not a hitbox: keep it usable even for a degenerate document value.
    return Def ? FMath::Max(1.0, Def->BodyRadius) : AkUGCRpgLimits::DefaultBodyRadius;
}

FVector FAkUGCRpgRuntime::ResolveSeparation(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit,
    const FVector& Desired, double MaxNudge) const
{
    FVector Resolved = Desired;
    const double MyRadius = RadiusOf(Unit);
    // Two passes let a unit squeeze between two neighbours instead of being pushed into the second one.
    for (int32 Pass = 0; Pass < 2; ++Pass)
    {
        for (const FAkUGCRpgUnitState& Other : State.Units)
        {
            if (Other.Id == Unit.Id || !Other.bAlive) { continue; }
            const double MinDistance = MyRadius + RadiusOf(Other);
            FVector Delta(Resolved.X - Other.Location.X, Resolved.Y - Other.Location.Y, 0.0);
            const double Distance = Delta.Size2D();
            if (Distance >= MinDistance) { continue; }
            if (Distance <= KINDA_SMALL_NUMBER)
            {
                // Exactly stacked: push along +X, which is the same tie-break on every peer.
                Resolved = FVector(Other.Location.X + MinDistance, Other.Location.Y, Resolved.Z);
                continue;
            }
            const double Overlap = MinDistance - Distance;
            const FVector Push = Delta / Distance * Overlap;
            Resolved = FVector(Resolved.X + Push.X, Resolved.Y + Push.Y, Resolved.Z);
        }
    }
    if (MaxNudge > 0.0)
    {
        // Idle units drift out of each other instead of teleporting: a big correction is spread over the steps.
        FVector Correction(Resolved.X - Desired.X, Resolved.Y - Desired.Y, 0.0);
        const double Length = Correction.Size2D();
        if (Length > MaxNudge)
        {
            Correction = Correction / Length * MaxNudge;
            Resolved = FVector(Desired.X + Correction.X, Desired.Y + Correction.Y, Desired.Z);
        }
    }
    return Resolved;
}

FVector FAkUGCRpgRuntime::AvoidCrowd(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit,
    const FVector& SteerGoal) const
{
    const double MyRadius = RadiusOf(Unit);
    FVector ToGoal(SteerGoal.X - Unit.Location.X, SteerGoal.Y - Unit.Location.Y, 0.0);
    const double GoalLength = ToGoal.Size2D();
    if (GoalLength <= KINDA_SMALL_NUMBER)
    {
        return SteerGoal;
    }
    ToGoal /= GoalLength;
    // Walk the neighbours that sit ahead of us, closest to our line first: that is the one to go around.
    const FAkUGCRpgUnitState* Blocker = nullptr;
    double BlockerAlong = TNumericLimits<double>::Max();
    double BlockerSide = 0.0;
    for (const FAkUGCRpgUnitState& Other : State.Units)
    {
        if (Other.Id == Unit.Id || !Other.bAlive) { continue; }
        const FVector Offset(Other.Location.X - Unit.Location.X, Other.Location.Y - Unit.Location.Y, 0.0);
        const double Along = FVector::DotProduct(Offset, ToGoal);
        if (Along <= 0.0 || Along > GoalLength) { continue; }
        const double Side = Offset.X * ToGoal.Y - Offset.Y * ToGoal.X;
        const double Clearance = FMath::Abs(Side);
        const double Needed = MyRadius + RadiusOf(Other);
        if (Clearance >= Needed) { continue; }
        if (Along < BlockerAlong)
        {
            Blocker = &Other;
            BlockerAlong = Along;
            BlockerSide = Side;
        }
    }
    if (!Blocker)
    {
        return SteerGoal;
    }
    // Step around it on the side it is already biased to; an exactly centred blocker is passed on the left, which is
    // the same choice on every peer.
    const double Needed = MyRadius + RadiusOf(*Blocker) + 20.0;
    const FVector Side(ToGoal.Y, -ToGoal.X, 0.0);
    const double Sign = BlockerSide >= 0.0 ? -1.0 : 1.0;
    return FVector(Blocker->Location.X + Side.X * Needed * Sign, Blocker->Location.Y + Side.Y * Needed * Sign,
        SteerGoal.Z);
}

FVector FAkUGCRpgRuntime::FindFreeDestination(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit,
    const FVector& Desired) const
{
    using namespace AkUGCRpgRuntimePrivate;
    const double MyRadius = RadiusOf(Unit);
    const auto IsFree = [this, &State, &Unit, MyRadius](const FVector& Point)
    {
        for (const FAkUGCRpgUnitState& Other : State.Units)
        {
            if (Other.Id == Unit.Id || !Other.bAlive) { continue; }
            if (FVector::Dist2D(Point, Other.Location) < MyRadius + RadiusOf(Other) - 0.01) { return false; }
        }
        return true;
    };
    if (IsFree(Desired)) { return Desired; }
    // Ring search with a fixed direction order: eight neighbours, four rings, first free point wins. Deterministic on
    // every peer, and it answers "somebody is standing there" with "stand next to them" instead of "keep pushing".
    static const double Directions[8][2] = { { 1.0, 0.0 }, { -1.0, 0.0 }, { 0.0, 1.0 }, { 0.0, -1.0 },
        { 0.7071, 0.7071 }, { -0.7071, 0.7071 }, { 0.7071, -0.7071 }, { -0.7071, -0.7071 } };
    // Every free slot of the first ring that has any, then the one closest to where this unit is standing: a slot on
    // the far side of the occupant would make it walk into the body that made the slot necessary in the first place.
    FVector Best = Desired;
    double BestDistance = TNumericLimits<double>::Max();
    bool bFound = false;
    for (int32 Ring = 1; Ring <= 4 && !bFound; ++Ring)
    {
        const double Distance = Ring * (MyRadius + AkUGCRpgLimits::DefaultBodyRadius);
        for (const auto& Direction : Directions)
        {
            const FVector Candidate(Desired.X + Direction[0] * Distance, Desired.Y + Direction[1] * Distance, Desired.Z);
            if (!ValidLocation(Candidate) || IsBlockedNow(State, Candidate) || !IsFree(Candidate)) { continue; }
            const double FromUnit = FVector::Dist2D(Candidate, Unit.Location);
            if (!bFound || FromUnit < BestDistance)
            {
                Best = Candidate;
                BestDistance = FromUnit;
                bFound = true;
            }
        }
    }
    // Nowhere free within the search: keep the requested point rather than inventing one outside the world. `Best` is
    // initialised to `Desired`, so this is the same answer.
    return Best;
}

void FAkUGCRpgRuntime::AwardExperience(FAkUGCRpgSnapshot& State, FName UnitId, double Amount) const
{
    using namespace AkUGCRpgRuntimePrivate;
    if (Amount <= 0.0 || !FMath::IsFinite(Amount)) { return; }
    auto* U = Unit(State, UnitId);
    if (!U || !U->bAlive) { return; }
    const auto* Def = Definition(U->UnitId);
    if (!Def || Def->LevelExperience <= 0.0 || Def->MaxLevel <= 1) { return; }
    U->Experience += Amount;
    // Level up while the bank covers the next step. The requirement grows with the level, so a hero's curve is
    // authored once (`levelExperience`) instead of a table nobody can keep in sync with the map.
    while (U->Level < Def->MaxLevel && U->Experience >= Def->LevelExperience * U->Level)
    {
        U->Experience -= Def->LevelExperience * U->Level;
        ++U->Level;
        const double Growth = FMath::Max(0.0, Def->LevelHealthGrowth);
        U->MaximumHealth += Growth;
        U->CurrentHealth = FMath::Min(U->MaximumHealth, U->CurrentHealth + Growth);
    }
    // At the level cap the bar stays full rather than hiding the rest: experience stops mattering there anyway.
    if (U->Level >= Def->MaxLevel)
    {
        U->Experience = FMath::Min(U->Experience, Def->LevelExperience * U->Level - 1.0);
    }
}

const FAkUGCRpgItemDefinition* FAkUGCRpgRuntime::ItemDef(FName ItemId) const
{
    return Document.Items.FindByPredicate([ItemId](const FAkUGCRpgItemDefinition& I) { return I.Id == ItemId; });
}

void FAkUGCRpgRuntime::RecomputeStats(FAkUGCRpgUnitState& U) const
{
    const auto* Def = Definition(U.UnitId);
    if (!Def) { return; }
    double Health = Def->MaxHealth * HandicapOf(U), Mana = Def->MaxMana;
    for (const FName Item : U.Items)
    {
        if (const auto* ItemInfo = ItemDef(Item)) { Health += ItemInfo->HealthBonus; Mana += ItemInfo->ManaBonus; }
    }
    const double HealthDelta = Health - U.MaximumHealth, ManaDelta = Mana - U.MaximumMana;
    U.MaximumHealth = Health;
    U.MaximumMana = Mana;
    // Gaining a bonus also grants it now; losing one never kills a living unit.
    if (U.bAlive) { U.CurrentHealth = FMath::Clamp(U.CurrentHealth + HealthDelta, 1.0, Health); }
    U.Mana = FMath::Clamp(U.Mana + ManaDelta, 0.0, Mana);
}

int32 FAkUGCRpgRuntime::GiveCarried(FAkUGCRpgSnapshot& State, FName UnitId, FName ItemId, int32 Count) const
{
    using namespace AkUGCRpgRuntimePrivate;
    auto* Holder = Unit(State, UnitId);
    const auto* Def = Holder ? Definition(Holder->UnitId) : nullptr;
    if (!Def) { return 0; }
    int32 Added = 0;
    while (Added < Count && Holder->Items.Num() < Def->InventorySlots) { Holder->Items.Add(ItemId); ++Added; }
    if (Added > 0) { RecomputeStats(*Holder); }
    return Added;
}

bool FAkUGCRpgRuntime::AddGroundItem(FAkUGCRpgSnapshot& State, FName ItemId, FVector Location) const
{
    if (State.GroundItems.Num() >= AkUGCRpgLimits::MaxGroundItems || State.GroundSerial == MAX_int32) { return false; }
    FAkUGCRpgGroundItem Item;
    // '@' never appears in authored IDs, so ground item IDs cannot collide with document references.
    Item.Id = FName(*FString::Printf(TEXT("%s@%d"), *ItemId.ToString(), ++State.GroundSerial));
    Item.ItemId = ItemId;
    Item.Location = Location;
    State.GroundItems.Add(Item);
    return true;
}

bool FAkUGCRpgRuntime::PickUp(FAkUGCRpgSnapshot& State, FName UnitId, int32& Budget, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    for (int32 Index = 0; Index < State.GroundItems.Num(); )
    {
        // Re-find every iteration: pickup events may create units (reallocating) or kill the picker.
        const auto* Picker = Unit(State, UnitId);
        if (!Picker || !IsFriendly(*Picker)) { return true; }
        const FAkUGCRpgGroundItem Ground = State.GroundItems[Index];
        const auto* ItemInfo = ItemDef(Ground.ItemId);
        if (!ItemInfo || FVector::DistSquared2D(Picker->Location, Ground.Location) > AkUGCRpgLimits::PickupRadius * AkUGCRpgLimits::PickupRadius)
        {
            ++Index;
            continue;
        }
        if (ItemInfo->Kind == EAkUGCRpgItemKind::Stash)
        {
            int32* Count = State.Inventory.Find(Ground.ItemId);
            if (!Count || !Add(*Count, 1, *Count, Error)) { return Count ? false : Fail(Error, TEXT("RPG stash item is not registered.")); }
        }
        else if (GiveCarried(State, UnitId, Ground.ItemId, 1) == 0) { ++Index; continue; }
        State.GroundItems.RemoveAt(Index);
        if (!Evaluate(State, EAkUGCRpgEventType::ItemPickedUp, Ground.ItemId, UnitId, Budget, 0, Error)) { return false; }
    }
    return true;
}

bool FAkUGCRpgRuntime::UseItem(FName UnitId, int32 Slot, FName Target, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    const auto* Holder = Unit(Candidate, UnitId);
    if (!Holder) { return Fail(Error, TEXT("RPG item user is not registered.")); }
    if (!Holder->Items.IsValidIndex(Slot)) { return Fail(Error, TEXT("No item in that slot.")); }
    const FName ItemId = Holder->Items[Slot];
    const auto* ItemInfo = ItemDef(ItemId);
    if (!ItemInfo || ItemInfo->UseAbility.IsNone()) { return Fail(Error, TEXT("This item cannot be used.")); }
    bool bCast = false;
    FString Reason;
    int32 Budget = 0;
    if (!TryCast(Candidate, UnitId, ItemInfo->UseAbility, Target, false, bCast, Reason, Budget, 0, Error, true)) { return false; }
    if (!bCast) { if (Error) { *Error = Reason; } return false; }
    if (ItemInfo->Kind == EAkUGCRpgItemKind::Consumable)
    {
        // The cast's events may have changed this unit's slots, so consume by slot only if it still holds the item.
        if (auto* After = Unit(Candidate, UnitId))
        {
            if (After->Items.IsValidIndex(Slot) && After->Items[Slot] == ItemId) { After->Items.RemoveAt(Slot); }
            else { After->Items.RemoveSingle(ItemId); }
            RecomputeStats(*After);
        }
    }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

double FAkUGCRpgRuntime::EffectiveAttackDamage(FName UnitId) const
{
    const auto* U = Snapshot.Units.FindByPredicate([UnitId](const FAkUGCRpgUnitState& S) { return S.Id == UnitId; });
    const auto* Def = U ? Definition(U->UnitId) : nullptr;
    // Handicap scales outgoing damage as well as health, so it is a fair strength dial.
    return Def ? FMath::Max(0.0, (Def->AttackDamage + AttackBonus(*U)) * HandicapOf(*U)) : 0.0;
}

bool FAkUGCRpgRuntime::IsStunned(const FAkUGCRpgUnitState& U) const
{
    return U.Buffs.ContainsByPredicate([this](const FAkUGCRpgBuffState& B)
    {
        const auto* Def = Document.Buffs.FindByPredicate([&B](const FAkUGCRpgBuffDefinition& D) { return D.Id == B.BuffId; });
        return Def && Def->bStun;
    });
}

bool FAkUGCRpgRuntime::DealDamage(FAkUGCRpgSnapshot& State, FName TargetId, double Amount, int32& Budget,
    int32 EventDepth, FString* Error, FName SourceId) const
{
    using namespace AkUGCRpgRuntimePrivate;
    auto* Target = Unit(State, TargetId);
    if (!Target) { return Fail(Error, TEXT("RPG damage target is not registered.")); }
    if (!Target->bAlive || Amount <= 0.0) { return true; }
    Target->CurrentHealth = FMath::Max(0.0, Target->CurrentHealth - Amount);
    return Target->CurrentHealth > 0.0 || Kill(State, TargetId, Budget, EventDepth, Error, SourceId);
}

void FAkUGCRpgRuntime::ApplyBuff(FAkUGCRpgSnapshot& State, FName UnitId, FName BuffId) const
{
    using namespace AkUGCRpgRuntimePrivate;
    auto* Target = Unit(State, UnitId);
    const auto* Def = Document.Buffs.FindByPredicate([BuffId](const FAkUGCRpgBuffDefinition& D) { return D.Id == BuffId; });
    if (!Target || !Target->bAlive || !Def) { return; }
    if (auto* Existing = Target->Buffs.FindByPredicate([BuffId](const FAkUGCRpgBuffState& B) { return B.BuffId == BuffId; }))
    {
        Existing->Remaining = Def->Duration;
    }
    else if (Target->Buffs.Num() < AkUGCRpgLimits::MaxBuffsPerUnit)
    {
        FAkUGCRpgBuffState Added; Added.BuffId = BuffId; Added.Remaining = Def->Duration;
        Target->Buffs.Add(Added);
    }
}

bool FAkUGCRpgRuntime::TryCast(FAkUGCRpgSnapshot& State, FName CasterId, FName AbilityId, FName ExplicitTarget, bool bAI,
    bool& bCast, FString& Reason, int32& Budget, int32 Depth, FString* Error, bool bFromItem) const
{
    using namespace AkUGCRpgRuntimePrivate;
    bCast = false;
    const auto* Ability = Document.Abilities.FindByPredicate([AbilityId](const FAkUGCRpgAbilityDefinition& A) { return A.Id == AbilityId; });
    const auto* Caster = Unit(State, CasterId);
    const auto* CasterDef = Caster ? Definition(Caster->UnitId) : nullptr;
    if (!Ability || !Caster || !CasterDef) { return Fail(Error, TEXT("RPG cast references are not registered.")); }
    if (Depth > AkUGCRpgLimits::MaxEventDepth) { return Fail(Error, TEXT("RPG nested event depth exceeded; command rolled back.")); }
    if (!Caster->bAlive) { Reason = TEXT("The caster is dead."); return true; }
    if (!bFromItem && !CasterDef->Abilities.Contains(AbilityId)) { Reason = TEXT("The caster does not have this ability."); return true; }
    if (IsStunned(*Caster)) { Reason = TEXT("The caster is stunned."); return true; }
    if (Caster->AbilityCooldowns.FindRef(AbilityId) > 0.0) { Reason = TEXT("The ability is on cooldown."); return true; }
    const double ManaCost = bFromItem ? 0.0 : Ability->ManaCost;
    if (Caster->Mana < ManaCost) { Reason = TEXT("Not enough mana."); return true; }
    const double Range2 = Ability->Range * Ability->Range;
    const auto Ratio = [](const FAkUGCRpgUnitState& U) { return U.MaximumHealth > 0.0 ? U.CurrentHealth / U.MaximumHealth : 1.0; };
    const auto HasBuff = [](const FAkUGCRpgUnitState& U, FName Buff) { return U.Buffs.ContainsByPredicate([Buff](const FAkUGCRpgBuffState& B) { return B.BuffId == Buff; }); };
    const auto Suits = [&](const FAkUGCRpgUnitState& U)
    {
        const bool bRelation = Ability->Target == EAkUGCRpgAbilityTarget::Enemy
            ? IsHostile(*Caster, U) : RelationBetween(*Caster, U) == EAkUGCRpgRelation::Allied;
        return U.bAlive && bRelation && FVector::DistSquared2D(Caster->Location, U.Location) <= Range2;
    };
    FName TargetId;
    switch (Ability->Target)
    {
    case EAkUGCRpgAbilityTarget::Enemy:
    case EAkUGCRpgAbilityTarget::Ally:
        if (!ExplicitTarget.IsNone())
        {
            const auto* Chosen = Unit(State, ExplicitTarget);
            if (!Chosen || !Suits(*Chosen)) { Reason = TEXT("The target is invalid for this ability or out of range."); return true; }
            TargetId = Chosen->Id;
            break;
        }
        {
            double Best = TNumericLimits<double>::Max();
            for (const auto& U : State.Units)
            {
                if (!Suits(U)) { continue; }
                // Enemies: nearest. Allies: most wounded, skipping full-health allies for heals and holders of the buff.
                double Score = FVector::DistSquared2D(Caster->Location, U.Location);
                if (Ability->Target == EAkUGCRpgAbilityTarget::Ally)
                {
                    if ((Ability->Heal > 0.0 && Ratio(U) >= (bAI ? 0.7 : 1.0)) || (Ability->Heal <= 0.0 && !Ability->Buff.IsNone() && HasBuff(U, Ability->Buff))) { continue; }
                    Score = Ratio(U);
                }
                if (Score < Best) { Best = Score; TargetId = U.Id; }
            }
        }
        if (TargetId.IsNone()) { Reason = TEXT("No suitable target in range."); return true; }
        break;
    case EAkUGCRpgAbilityTarget::Self:
        TargetId = CasterId;
        break;
    default:
        break;
    }
    const auto* TargetUnit = TargetId.IsNone() ? nullptr : Unit(State, TargetId);
    const FVector Center = TargetUnit ? TargetUnit->Location : Caster->Location;
    const bool bHostileEffect = Ability->Target == EAkUGCRpgAbilityTarget::Enemy || Ability->Target == EAkUGCRpgAbilityTarget::NoTarget;
    TArray<FName> Affected;
    if (Ability->Radius > 0.0)
    {
        for (const auto& U : State.Units)
        {
            const bool bRelation = bHostileEffect
                ? IsHostile(*Caster, U) : RelationBetween(*Caster, U) == EAkUGCRpgRelation::Allied;
            if (U.bAlive && bRelation && FVector::DistSquared2D(Center, U.Location) <= Ability->Radius * Ability->Radius) { Affected.Add(U.Id); }
        }
    }
    else if (!TargetId.IsNone()) { Affected.Add(TargetId); }
    if (bAI)
    {
        // AI only casts when it changes something: area spells need victims, self spells need a reason.
        const bool bSelfWorth = (Ability->Heal > 0.0 && Ratio(*Caster) < 0.5)
            || (!Ability->Buff.IsNone() && !HasBuff(*Caster, Ability->Buff)
                && State.Units.ContainsByPredicate([&](const FAkUGCRpgUnitState& U)
                    { return U.bAlive && IsHostile(*Caster, U) && FVector::DistSquared2D(Caster->Location, U.Location) <= CasterDef->AcquireRange * CasterDef->AcquireRange; }));
        if ((Ability->Target == EAkUGCRpgAbilityTarget::NoTarget && Affected.IsEmpty())
            || (Ability->Target == EAkUGCRpgAbilityTarget::Self && !bSelfWorth && !(Ability->Radius > 0.0 && bHostileEffect && !Affected.IsEmpty())))
        {
            Reason = TEXT("Not worth casting now.");
            return true;
        }
    }
    auto* Paying = Unit(State, CasterId);
    Paying->Mana -= ManaCost;
    Paying->AbilityCooldowns.Add(AbilityId, Ability->Cooldown);
    bCast = true;
    NoteCombatEvent(State, EAkUGCRpgCombatEventType::AbilityCast, CasterId, TargetId, AbilityId);
    for (const FName Id : Affected)
    {
        if (Ability->Heal > 0.0)
        {
            if (auto* Healed = Unit(State, Id); Healed && Healed->bAlive) { Healed->CurrentHealth = FMath::Min(Healed->MaximumHealth, Healed->CurrentHealth + Ability->Heal); }
        }
        if (!Ability->Buff.IsNone()) { ApplyBuff(State, Id, Ability->Buff); }
        if (Ability->Damage > 0.0 && !DealDamage(State, Id, Ability->Damage, Budget, Depth, Error, CasterId)) { return false; }
    }
    return Evaluate(State, EAkUGCRpgEventType::AbilityCast, AbilityId, CasterId, Budget, Depth, Error);
}

bool FAkUGCRpgRuntime::CastAbility(FName Caster, FName Ability, FName Target, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    if (!Unit(Candidate, Caster)) { return Fail(Error, TEXT("RPG caster is not registered.")); }
    bool bCast = false;
    FString Reason;
    int32 Budget = 0;
    if (!TryCast(Candidate, Caster, Ability, Target, false, bCast, Reason, Budget, 0, Error)) { return false; }
    if (!bCast) { if (Error) { *Error = Reason; } return false; }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

bool FAkUGCRpgRuntime::IsFriendly(const FAkUGCRpgUnitState& Unit) const
{
    if (!Unit.bAlive) { return false; }
    // Owned units follow the local player's team; unowned ones keep the authored definition faction.
    const auto* Local = PlayerState(Snapshot.LocalPlayer);
    const auto* Slot = AkUGCRpgRuntimePrivate::ActiveSlot(Snapshot.Players, Unit.Owner);
    if (Local && Slot) { return Slot->Team == Local->Team; }
    const auto* Definition = Document.Units.FindByPredicate(
        [&Unit](const FAkUGCRpgUnitDefinition& U) { return U.Id == Unit.UnitId; });
    return Definition && Definition->Faction == EAkUGCRpgFaction::Friendly;
}

bool FAkUGCRpgRuntime::ResolveOperand(FAkUGCRpgSnapshot& State, const FAkUGCRpgOperand& O, FName Triggering, int64& Out, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    switch (O.Type)
    {
    case EAkUGCRpgOperandType::Literal: Out = O.Value; return true;
    case EAkUGCRpgOperandType::Variable:
    {
        const int32* Value = FindScalar(State, O.Key);
        if (!Value) { return Fail(Error, TEXT("RPG expression variable is not registered.")); }
        Out = *Value; return true;
    }
    case EAkUGCRpgOperandType::IndexedVariable:
    {
        const FAkUGCRpgVariableValues* Values = FindArray(State, O.Key);
        if (!Values || Values->Values.IsEmpty()) { return Fail(Error, TEXT("RPG indexed variable is not a declared array.")); }
        int64 Index = O.Value;
        if (!O.IndexKey.IsNone())
        {
            const int32* IndexVariable = FindScalar(State, O.IndexKey);
            if (!IndexVariable) { return Fail(Error, TEXT("RPG array index variable is not registered.")); }
            Index = *IndexVariable;
        }
        Out = Values->Values[ClampIndex(Index, Values->Values.Num())];
        return true;
    }
    case EAkUGCRpgOperandType::Random: Out = State.Random.RandRange(O.Value, O.MaxValue); return true;
    case EAkUGCRpgOperandType::ItemCount:
    {
        const int32* Value = State.Inventory.Find(O.Key);
        if (!Value) { return Fail(Error, TEXT("RPG expression item is not registered.")); }
        Out = *Value; return true;
    }
    case EAkUGCRpgOperandType::UnitHealth:
    {
        const auto* Target = Unit(State, O.Key.IsNone() ? Triggering : O.Key);
        if (!Target) { return Fail(Error, TEXT("RPG expression unit is not registered.")); }
        Out = static_cast<int64>(FMath::TruncToDouble(Target->CurrentHealth)); return true;
    }
    case EAkUGCRpgOperandType::DoodadHealth:
    {
        const auto* Prop = State.Doodads.FindByPredicate([&O](const FAkUGCRpgDoodadState& D) { return D.Id == O.Key; });
        if (!Prop) { return Fail(Error, TEXT("RPG expression doodad is not registered.")); }
        Out = Prop->Health; return true;
    }
    case EAkUGCRpgOperandType::AliveUnits:
        Out = State.Units.FilterByPredicate([&O](const FAkUGCRpgUnitState& U) { return U.bAlive && U.UnitId == O.Key; }).Num();
        return true;
    case EAkUGCRpgOperandType::ElapsedSeconds: Out = static_cast<int64>(FMath::FloorToDouble(State.ElapsedGameSeconds)); return true;
    case EAkUGCRpgOperandType::KillCount: Out = State.KillCount; return true;
    case EAkUGCRpgOperandType::UnitMana:
    {
        const auto* Target = Unit(State, O.Key.IsNone() ? Triggering : O.Key);
        if (!Target) { return Fail(Error, TEXT("RPG expression unit is not registered.")); }
        Out = static_cast<int64>(FMath::TruncToDouble(Target->Mana)); return true;
    }
    case EAkUGCRpgOperandType::UnitHasBuff:
    {
        const auto* Target = Unit(State, Triggering);
        if (!Target) { return Fail(Error, TEXT("RPG buff check has no current unit.")); }
        Out = Target->Buffs.ContainsByPredicate([&O](const FAkUGCRpgBuffState& B) { return B.BuffId == O.Key; }) ? 1 : 0;
        return true;
    }
    case EAkUGCRpgOperandType::UnitItemCount:
    {
        const auto* Target = Unit(State, Triggering);
        if (!Target) { return Fail(Error, TEXT("RPG item count has no current unit.")); }
        Out = Target->Items.FilterByPredicate([&O](FName Item) { return Item == O.Key; }).Num();
        return true;
    }
    case EAkUGCRpgOperandType::UnitFreeSlots:
    {
        const auto* Target = Unit(State, O.Key.IsNone() ? Triggering : O.Key);
        const auto* Def = Target ? Definition(Target->UnitId) : nullptr;
        if (!Def) { return Fail(Error, TEXT("RPG expression unit is not registered.")); }
        Out = FMath::Max(0, Def->InventorySlots - Target->Items.Num());
        return true;
    }
    case EAkUGCRpgOperandType::QuestState:
    {
        const auto* Quest = QuestState(State, O.Key);
        if (!Quest) { return Fail(Error, TEXT("RPG expression quest is not registered.")); }
        Out = static_cast<int64>(Quest->State); return true;
    }
    case EAkUGCRpgOperandType::QuestProgress:
    {
        for (int32 Index = 0; Index < Document.Quests.Num(); ++Index)
        {
            const FAkUGCRpgQuestDefinition& Quest = Document.Quests[Index];
            const int32 Slot = Quest.Objectives.IndexOfByPredicate(
                [&O](const FAkUGCRpgObjectiveDefinition& Objective) { return Objective.Id == O.Key; });
            if (Slot == INDEX_NONE) { continue; }
            const auto* Progress = QuestState(State, Quest.Id);
            Out = Progress && Progress->Objectives.IsValidIndex(Slot) ? Progress->Objectives[Slot] : 0;
            return true;
        }
        return Fail(Error, TEXT("RPG expression objective is not registered."));
    }
    case EAkUGCRpgOperandType::DialogVisible:
    {
        const auto* Dialog = DialogState(State, O.Key);
        if (!Dialog) { return Fail(Error, TEXT("RPG expression dialog is not registered.")); }
        Out = Dialog->bVisible ? 1 : 0; return true;
    }
    case EAkUGCRpgOperandType::DialogButtonClicks:
    {
        for (const FAkUGCRpgDialogState& Dialog : State.Dialogs)
        {
            const auto* Button = Dialog.Buttons.FindByPredicate(
                [&O](const FAkUGCRpgDialogButtonState& B) { return B.ButtonId == O.Key; });
            if (Button) { Out = Button->Clicks; return true; }
        }
        return Fail(Error, TEXT("RPG expression dialog button is not registered."));
    }
    default: return Fail(Error, TEXT("Unknown RPG operand type."));
    }
}

bool FAkUGCRpgRuntime::Resolve(FAkUGCRpgSnapshot& State, const FAkUGCRpgExpression& X, int32 Literal, FName Triggering, int32& Out, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    if (X.IsUnused()) { Out = Literal; return true; }
    int64 Left = 0, Right = 0;
    if (!ResolveOperand(State, X.Left, Triggering, Left, Error)) { return false; }
    if (X.Operator == EAkUGCRpgArithmetic::None) { return Narrow(Left, Out, Error); }
    if (!ResolveOperand(State, X.Right, Triggering, Right, Error)) { return false; }
    // Operands are int32-ranged, so every int64 result below is exact before narrowing.
    switch (X.Operator)
    {
    case EAkUGCRpgArithmetic::Add: return Narrow(Left + Right, Out, Error);
    case EAkUGCRpgArithmetic::Subtract: return Narrow(Left - Right, Out, Error);
    case EAkUGCRpgArithmetic::Multiply: return Narrow(Left * Right, Out, Error);
    case EAkUGCRpgArithmetic::Divide:
    case EAkUGCRpgArithmetic::Modulo:
        if (Right == 0) { return Fail(Error, TEXT("RPG expression divides by zero; command rolled back.")); }
        return Narrow(X.Operator == EAkUGCRpgArithmetic::Divide ? Left / Right : Left % Right, Out, Error);
    case EAkUGCRpgArithmetic::Min: return Narrow(FMath::Min(Left, Right), Out, Error);
    case EAkUGCRpgArithmetic::Max: return Narrow(FMath::Max(Left, Right), Out, Error);
    default: return Fail(Error, TEXT("Unknown RPG arithmetic operator."));
    }
}

FAkUGCRpgQuestProgress* FAkUGCRpgRuntime::QuestState(FAkUGCRpgSnapshot& State, FName QuestId) const
{
    return State.Quests.FindByPredicate([QuestId](const FAkUGCRpgQuestProgress& Q) { return Q.QuestId == QuestId; });
}

FAkUGCRpgDialogState* FAkUGCRpgRuntime::DialogState(FAkUGCRpgSnapshot& State, FName DialogId) const
{
    return State.Dialogs.FindByPredicate([DialogId](const FAkUGCRpgDialogState& D) { return D.DialogId == DialogId; });
}

const FAkUGCRpgQuestProgress* FAkUGCRpgRuntime::QuestState(const FAkUGCRpgSnapshot& State, FName QuestId) const
{
    return State.Quests.FindByPredicate([QuestId](const FAkUGCRpgQuestProgress& Q) { return Q.QuestId == QuestId; });
}

bool FAkUGCRpgRuntime::AdvanceObjective(FAkUGCRpgSnapshot& State, FName ObjectiveId, int32 Delta, int32& Budget, int32 Depth,
    bool& bAdvanced, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    bAdvanced = false;
    for (const FAkUGCRpgQuestDefinition& Quest : Document.Quests)
    {
        const int32 Index = Quest.Objectives.IndexOfByPredicate(
            [ObjectiveId](const FAkUGCRpgObjectiveDefinition& O) { return O.Id == ObjectiveId; });
        if (Index == INDEX_NONE) { continue; }
        auto* Progress = QuestState(State, Quest.Id);
        if (!Progress || Progress->State != EAkUGCRpgQuestState::Active) { return Succeed(Error); }
        const int32 Required = Quest.Objectives[Index].Required;
        const int32* Current = Progress->Objectives.IsValidIndex(Index) ? &Progress->Objectives[Index] : nullptr;
        if (!Current) { return Fail(Error, TEXT("RPG quest progress is out of sync with its objectives.")); }
        const int64 Target = FMath::Min<int64>(static_cast<int64>(*Current) + FMath::Max(0, Delta), Required);
        bAdvanced = Target != *Current;
        Progress->Objectives[Index] = static_cast<int32>(Target);
        // Every objective full? Then the quest completes itself and raises QuestCompleted (no triggering unit).
        bool bAll = true;
        for (int32 Slot = 0; Slot < Quest.Objectives.Num(); ++Slot)
        {
            bAll &= Progress->Objectives.IsValidIndex(Slot) && Progress->Objectives[Slot] >= Quest.Objectives[Slot].Required;
        }
        if (!bAll) { return Succeed(Error); }
        Progress->State = EAkUGCRpgQuestState::Complete;
        return Evaluate(State, EAkUGCRpgEventType::QuestCompleted, Quest.Id, NAME_None, Budget, Depth + 1, Error);
    }
    return Fail(Error, TEXT("RPG action objective is not registered."));
}

bool FAkUGCRpgRuntime::RecordKillForQuests(FAkUGCRpgSnapshot& State, FName UnitDefinitionId, int32& Budget, int32 Depth, FString* Error) const
{
    for (const FAkUGCRpgQuestDefinition& Quest : Document.Quests)
    {
        for (const FAkUGCRpgObjectiveDefinition& Objective : Quest.Objectives)
        {
            if (Objective.Kind != EAkUGCRpgObjectiveKind::Kill || Objective.Target != UnitDefinitionId) { continue; }
            bool bAdvanced = false;
            if (!AdvanceObjective(State, Objective.Id, 1, Budget, Depth, bAdvanced, Error)) { return false; }
        }
    }
    return true;
}

void FAkUGCRpgRuntime::NoteCombatEvent(FAkUGCRpgSnapshot& State, EAkUGCRpgCombatEventType Type, FName Source,
    FName Target, FName Ability) const
{
    if (State.CombatEvents.Num() >= AkUGCRpgLimits::MaxCombatEvents)
    {
        State.CombatEvents.RemoveAt(0);
    }
    FAkUGCRpgCombatEvent Event;
    Event.Type = Type;
    Event.Source = Source;
    Event.Target = Target;
    Event.Ability = Ability;
    Event.Sequence = ++State.CombatEventSequence;
    Event.TimeSeconds = State.ElapsedGameSeconds;
    State.CombatEvents.Add(Event);
}

bool FAkUGCRpgRuntime::Kill(FAkUGCRpgSnapshot& State, FName EntityId, int32& Budget, int32 EventDepth, FString* Error,
    FName Killer) const
{
    using namespace AkUGCRpgRuntimePrivate;
    auto* Target = Unit(State, EntityId);
    if (!Target || !Target->bAlive) { return Fail(Error, TEXT("RPG kill requires a live registered entity.")); }
    if (EventDepth > AkUGCRpgLimits::MaxEventDepth) { return Fail(Error, TEXT("RPG nested event depth exceeded; command rolled back.")); }
    Target->CurrentHealth = 0.0;
    Target->bAlive = false;
    // The killer is what makes a kill event useful to an observer: "somebody died" is noise, "this unit killed it"
    // is the moment the camera should find.
    NoteCombatEvent(State, EAkUGCRpgCombatEventType::Kill, Killer, EntityId, NAME_None);
    Target->DeathTime = State.ElapsedGameSeconds;
    Target->Order = EAkUGCRpgUnitOrder::None;
    Target->bAutoOrder = false;
    Target->Buffs.Reset();
    if (State.KillCount == MAX_int32) { return Fail(Error, TEXT("RPG kill counter overflow.")); }
    ++State.KillCount;
    // The bounty is paid to the killer, not to "the player": whoever lands the last hit levels, and a kill with no
    // source (a script, falling damage) pays nobody.
    const FName DeadType = Target->UnitId;
    const FVector DeathLocation = Target->Location;
    if (!Killer.IsNone())
    {
        if (const auto* DeadDef = Definition(DeadType)) { AwardExperience(State, Killer, DeadDef->ExperienceBounty); }
    }
    // Each drop rolls independently from the seeded stream, so loot is reproducible per seed.
    if (const auto* Def = Definition(DeadType))
    {
        for (const auto& Drop : Def->Drops)
        {
            if (State.Random.FRand() < Drop.Chance)
            {
                const FVector Scatter(State.Random.FRandRange(-60.0, 60.0), State.Random.FRandRange(-60.0, 60.0), 0.0);
                AddGroundItem(State, Drop.Item, DeathLocation + Scatter);
            }
        }
    }
    // Quest objectives that count this unit definition advance before the death trigger runs.
    if (!RecordKillForQuests(State, DeadType, Budget, EventDepth, Error)) { return false; }
    return Evaluate(State, EAkUGCRpgEventType::UnitKilled, DeadType, EntityId, Budget, EventDepth, Error);
}

bool FAkUGCRpgRuntime::RunAction(FAkUGCRpgSnapshot& State, const FAkUGCRpgAction& A, FName Triggering, int32& Budget, int32 Depth, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    int32 Amount = 0;
    if (!Resolve(State, A.AmountExpression, A.Amount, Triggering, Amount, Error)) { return false; }
    const FName EntityId = A.Key.IsNone() ? Triggering : A.Key;
    switch (A.Type)
    {
    case EAkUGCRpgActionType::SetVariable:
    case EAkUGCRpgActionType::AddVariable:
    {
        // A declared array always writes through an index; scalars keep the plain path.
        if (FAkUGCRpgVariableValues* Values = FindMutableArray(State, A.Key))
        {
            if (Values->Values.IsEmpty()) { return Fail(Error, TEXT("RPG array variable has no elements.")); }
            int64 Index = A.Index.Value;
            if (A.Index.Type == EAkUGCRpgOperandType::Variable)
            {
                const int32* IndexVariable = FindScalar(State, A.Index.Key);
                if (!IndexVariable) { return Fail(Error, TEXT("RPG array index variable is not registered.")); }
                Index = *IndexVariable;
            }
            int32& Element = Values->Values[ClampIndex(Index, Values->Values.Num())];
            if (A.Type == EAkUGCRpgActionType::SetVariable) { Element = Amount; return true; }
            return Add(Element, Amount, Element, Error);
        }
        int32* Current = FindMutableScalar(State, A.Key);
        if (!Current) { return Fail(Error, TEXT("RPG action variable is not registered.")); }
        if (A.Type == EAkUGCRpgActionType::SetVariable) { *Current = Amount; return true; }
        return Add(*Current, Amount, *Current, Error);
    }
    case EAkUGCRpgActionType::GiveItem:
    case EAkUGCRpgActionType::RemoveItem:
    {
        int32* Current = State.Inventory.Find(A.Key);
        if (!Current || Amount < 0) { return Fail(Error, TEXT("RPG item action needs a registered item and a nonnegative amount.")); }
        if (A.Type == EAkUGCRpgActionType::RemoveItem) { *Current -= FMath::Min(*Current, Amount); return true; }
        return Add(*Current, Amount, *Current, Error);
    }
    case EAkUGCRpgActionType::Message:
        if (State.Messages.Num() >= AkUGCRpgLimits::MaxMessages) { State.Messages.RemoveAt(0); }
        State.Messages.Add(Interpolate(State, A.Text));
        return true;
    case EAkUGCRpgActionType::PlaySound:
    {
        const FAkUGCRpgSoundDefinition* Sound = AkUGCRpgFindSound(Document, A.Key);
        if (!Sound) { return Fail(Error, TEXT("RPG sound action references an unregistered sound.")); }
        FAkUGCRpgSoundEvent Event;
        Event.Id = Sound->Id;
        Event.Volume = Sound->Volume;
        Event.Pitch = Sound->Pitch;
        Event.bLoop = Sound->bLoop;
        // The source is the explicit target, else the current unit; a cue with no unit is 2D.
        const FName SourceId = A.Target.IsNone() ? Triggering : A.Target;
        if (const auto* Source = Unit(State, SourceId))
        {
            Event.Source = SourceId;
            Event.Location = Source->Location;
            Event.b3D = Sound->b3D;
        }
        if (State.SoundEvents.Num() >= AkUGCRpgLimits::MaxSoundEvents) { State.SoundEvents.RemoveAt(0); }
        State.SoundEvents.Add(Event);
        return true;
    }
    case EAkUGCRpgActionType::DamageUnit:
    case EAkUGCRpgActionType::HealUnit:
    {
        if (Amount < 0 || Amount > AkUGCRpgLimits::MaxDamage) { return Fail(Error, TEXT("RPG damage/heal amount must be 0..100000.")); }
        auto* Target = Unit(State, EntityId);
        if (!Target) { return Fail(Error, TEXT("RPG unit action target is not registered.")); }
        if (!Target->bAlive) { return true; }
        if (A.Type == EAkUGCRpgActionType::HealUnit)
        {
            Target->CurrentHealth = FMath::Min(Target->MaximumHealth, Target->CurrentHealth + Amount);
            return true;
        }
        Target->CurrentHealth = FMath::Max(0.0, Target->CurrentHealth - Amount);
        return Target->CurrentHealth > 0.0 || Kill(State, EntityId, Budget, Depth + 1, Error);
    }
    case EAkUGCRpgActionType::DamageDoodad:
    {
        if (Amount < 1 || Amount > AkUGCRpgLimits::MaxDamage) { return Fail(Error, TEXT("RPG doodad damage must be 1..100000.")); }
        return DealDoodadDamage(State, EntityId, Amount, Triggering, Budget, Depth + 1, Error);
    }
    case EAkUGCRpgActionType::KillUnit:
    {
        const auto* Target = Unit(State, EntityId);
        if (!Target) { return Fail(Error, TEXT("RPG unit action target is not registered.")); }
        return !Target->bAlive || Kill(State, EntityId, Budget, Depth + 1, Error);
    }
    case EAkUGCRpgActionType::ReviveUnit:
    {
        auto* Target = Unit(State, EntityId);
        if (!Target) { return Fail(Error, TEXT("RPG unit action target is not registered.")); }
        if (Target->bAlive) { return true; }
        Target->bAlive = true;
        Target->CurrentHealth = Target->MaximumHealth;
        Target->Location = Target->HomeLocation;
        Target->Order = EAkUGCRpgUnitOrder::None;
        Target->AttackCooldownRemaining = 0.0;
        Target->Mana = Target->MaximumMana;
        Target->AbilityCooldowns.Reset();
        // Like Load, appearing inside a region is not an enter edge.
        State.RegionMembership.Add(EntityId, RegionsAt(Document, Target->HomeLocation));
        return true;
    }
    case EAkUGCRpgActionType::EnableTrigger:
    case EAkUGCRpgActionType::DisableTrigger:
    {
        const int32 Index = Document.Triggers.IndexOfByPredicate([&A](const FAkUGCRpgTriggerDefinition& T) { return T.Id == A.Key; });
        if (!Document.Triggers.IsValidIndex(Index)) { return Fail(Error, TEXT("RPG trigger reference is not registered.")); }
        const auto& T = Document.Triggers[Index];
        const bool bTimer = T.Event == EAkUGCRpgEventType::Timer;
        if (A.Type == EAkUGCRpgActionType::DisableTrigger)
        {
            State.DisabledTriggers.Add(T.Id);
            if (bTimer) { State.TimerDueTimes[Index] = -1.0; }
        }
        else
        {
            State.DisabledTriggers.Remove(T.Id);
            if (bTimer && State.TimerDueTimes[Index] < 0.0) { State.TimerDueTimes[Index] = State.ElapsedGameSeconds + T.TimerPeriodSeconds; }
        }
        return true;
    }
    case EAkUGCRpgActionType::CreateUnit:
    {
        const auto* Def = Definition(A.Key);
        const auto* Region = Document.Regions.FindByPredicate([&A](const FAkUGCRpgRegionDefinition& R) { return R.Id == A.Target; });
        if (!Def || !Region) { return Fail(Error, TEXT("RPG CreateUnit references are not registered.")); }
        if (Amount < 1 || Amount > AkUGCRpgLimits::MaxSpawnPerAction) { return Fail(Error, TEXT("RPG CreateUnit count must be 1..16.")); }
        if (State.Units.Num() + Amount > AkUGCRpgLimits::MaxRuntimeUnits) { return Fail(Error, TEXT("RPG unit cap (512) reached; command rolled back.")); }
        for (int32 Index = 0; Index < Amount; ++Index)
        {
            if (State.SpawnSerial == MAX_int32) { return Fail(Error, TEXT("RPG spawn serial overflow.")); }
            FAkUGCRpgUnitState U;
            // '#' never appears in authored IDs, so created IDs cannot collide with document references.
            U.Id = FName(*FString::Printf(TEXT("%s#%d"), *Def->Id.ToString(), ++State.SpawnSerial));
            U.UnitId = Def->Id;
            U.Location = Region->Center + FVector(State.Random.FRandRange(-Region->Extent.X, Region->Extent.X),
                State.Random.FRandRange(-Region->Extent.Y, Region->Extent.Y), 0.0);
            U.HomeLocation = U.Location;
            // Spawned units inherit the triggering unit's slot, so a slot summons its own troops.
            if (const auto* Summoner = Unit(State, Triggering)) { U.Owner = Summoner->Owner; }
            U.CurrentHealth = U.MaximumHealth = Def->MaxHealth * AkUGCRpgRuntimePrivate::HandicapOfSlot(State.Players, U.Owner);
            U.Mana = U.MaximumMana = Def->MaxMana;
            U.bAlive = true;
            U.bSpawned = true;
            State.RegionMembership.Add(U.Id, RegionsAt(Document, U.Location));
            State.Units.Add(MoveTemp(U));
        }
        return true;
    }
    case EAkUGCRpgActionType::OrderMove:
    case EAkUGCRpgActionType::OrderAttack:
    case EAkUGCRpgActionType::OrderStop:
    {
        const FName TargetId = A.Target.IsNone() ? Triggering : A.Target;
        FVector Destination = FVector::ZeroVector;
        if (A.Type == EAkUGCRpgActionType::OrderMove)
        {
            const auto* Region = Document.Regions.FindByPredicate([&A](const FAkUGCRpgRegionDefinition& R) { return R.Id == A.Target; });
            const auto* Goal = Region ? nullptr : Unit(State, TargetId);
            if (!Region && !Goal) { return Fail(Error, TEXT("RPG OrderMove target is not registered.")); }
            Destination = Region ? Region->Center : Goal->Location;
        }
        const auto* Victim = A.Type == EAkUGCRpgActionType::OrderAttack ? Unit(State, TargetId) : nullptr;
        if (A.Type == EAkUGCRpgActionType::OrderAttack && !Victim) { return Fail(Error, TEXT("RPG OrderAttack target is not registered.")); }
        auto* Ordered = Unit(State, EntityId);
        if (!Ordered) { return Fail(Error, TEXT("RPG ordered unit is not registered.")); }
        // Orders to dead units, at dead targets, or to attack oneself are no-ops, like other unit actions.
        if (!Ordered->bAlive || (Victim && (!Victim->bAlive || Victim->Id == Ordered->Id))) { return true; }
        Ordered->bAutoOrder = false;
        Ordered->bAttackMove = A.Type == EAkUGCRpgActionType::OrderMove && A.Amount == 1;
        Ordered->OrderTarget = Victim ? Victim->Id : NAME_None;
        Ordered->OrderLocation = Destination;
        Ordered->Order = A.Type == EAkUGCRpgActionType::OrderMove ? EAkUGCRpgUnitOrder::Move
            : A.Type == EAkUGCRpgActionType::OrderAttack ? EAkUGCRpgUnitOrder::Attack : EAkUGCRpgUnitOrder::None;
        return true;
    }
    case EAkUGCRpgActionType::CastAbility:
    {
        if (!Unit(State, EntityId)) { return Fail(Error, TEXT("RPG caster is not registered.")); }
        bool bCast = false;
        FString Reason;
        // Not ready / no target is a no-op, so repeating timers keep working.
        return TryCast(State, EntityId, A.Target, NAME_None, false, bCast, Reason, Budget, Depth + 1, Error);
    }
    case EAkUGCRpgActionType::ApplyBuff:
    case EAkUGCRpgActionType::RemoveBuff:
    {
        auto* Target = Unit(State, EntityId);
        if (!Target) { return Fail(Error, TEXT("RPG buff target is not registered.")); }
        if (A.Type == EAkUGCRpgActionType::ApplyBuff) { ApplyBuff(State, EntityId, A.Target); }
        else { Target->Buffs.RemoveAll([&A](const FAkUGCRpgBuffState& B) { return B.BuffId == A.Target; }); }
        return true;
    }
    case EAkUGCRpgActionType::GiveUnitItem:
    case EAkUGCRpgActionType::TakeUnitItem:
    {
        auto* Holder = Unit(State, EntityId);
        if (!Holder) { return Fail(Error, TEXT("RPG item holder is not registered.")); }
        if (Amount < 1 || Amount > AkUGCRpgLimits::MaxInventorySlots) { return Fail(Error, TEXT("RPG unit item count must be 1..6.")); }
        // Full inventories and missing copies are no-ops, like other unit actions.
        if (A.Type == EAkUGCRpgActionType::GiveUnitItem) { GiveCarried(State, EntityId, A.Target, Amount); return true; }
        for (int32 Removed = 0; Removed < Amount; ++Removed) { if (Holder->Items.RemoveSingle(A.Target) == 0) { break; } }
        RecomputeStats(*Holder);
        return true;
    }
    case EAkUGCRpgActionType::CreateGroundItem:
    {
        const auto* Region = Document.Regions.FindByPredicate([&A](const FAkUGCRpgRegionDefinition& R) { return R.Id == A.Target; });
        if (!Region || !ItemDef(A.Key)) { return Fail(Error, TEXT("RPG CreateGroundItem references are not registered.")); }
        if (Amount < 1 || Amount > AkUGCRpgLimits::MaxSpawnPerAction) { return Fail(Error, TEXT("RPG CreateGroundItem count must be 1..16.")); }
        if (State.GroundItems.Num() + Amount > AkUGCRpgLimits::MaxGroundItems) { return Fail(Error, TEXT("RPG ground item cap (256) reached; command rolled back.")); }
        for (int32 Index = 0; Index < Amount; ++Index)
        {
            AddGroundItem(State, A.Key, Region->Center + FVector(State.Random.FRandRange(-Region->Extent.X, Region->Extent.X),
                State.Random.FRandRange(-Region->Extent.Y, Region->Extent.Y), 0.0));
        }
        return true;
    }
    case EAkUGCRpgActionType::AcceptQuest:
    {
        auto* Quest = QuestState(State, A.Key);
        if (!Quest) { return Fail(Error, TEXT("RPG quest is not registered.")); }
        // Accepting always restarts the quest, so repeatable quests work.
        Quest->State = EAkUGCRpgQuestState::Active;
        Quest->Objectives.Init(0, Quest->Objectives.Num());
        return Evaluate(State, EAkUGCRpgEventType::QuestAccepted, A.Key, NAME_None, Budget, Depth + 1, Error);
    }
    case EAkUGCRpgActionType::CompleteQuest:
    {
        auto* Quest = QuestState(State, A.Key);
        if (!Quest) { return Fail(Error, TEXT("RPG quest is not registered.")); }
        // Only an active quest can finish; repeat calls are harmless no-ops.
        if (Quest->State != EAkUGCRpgQuestState::Active) { return true; }
        const auto* Definition = Document.Quests.FindByPredicate([&A](const FAkUGCRpgQuestDefinition& Q) { return Q.Id == A.Key; });
        for (int32 Slot = 0; Definition && Slot < Definition->Objectives.Num(); ++Slot)
        {
            if (Quest->Objectives.IsValidIndex(Slot)) { Quest->Objectives[Slot] = Definition->Objectives[Slot].Required; }
        }
        Quest->State = EAkUGCRpgQuestState::Complete;
        return Evaluate(State, EAkUGCRpgEventType::QuestCompleted, A.Key, NAME_None, Budget, Depth + 1, Error);
    }
    case EAkUGCRpgActionType::FailQuest:
    {
        auto* Quest = QuestState(State, A.Key);
        if (!Quest) { return Fail(Error, TEXT("RPG quest is not registered.")); }
        if (Quest->State == EAkUGCRpgQuestState::Active) { Quest->State = EAkUGCRpgQuestState::Failed; }
        return true;
    }
    case EAkUGCRpgActionType::AdvanceObjective:
    {
        if (Amount < 1 || Amount > AkUGCRpgLimits::MaxObjectiveRequired) { return Fail(Error, TEXT("RPG objective progress must be 1..999.")); }
        bool bAdvanced = false;
        return AdvanceObjective(State, A.Key, Amount, Budget, Depth, bAdvanced, Error);
    }
    case EAkUGCRpgActionType::ShowDialog:
    case EAkUGCRpgActionType::HideDialog:
    {
        auto* Dialog = DialogState(State, A.Key);
        if (!Dialog) { return Fail(Error, TEXT("RPG dialog is not registered.")); }
        Dialog->bVisible = A.Type == EAkUGCRpgActionType::ShowDialog;
        return true;
    }
    case EAkUGCRpgActionType::SetDialogButtonEnabled:
    {
        auto* Dialog = DialogState(State, A.Key);
        if (!Dialog) { return Fail(Error, TEXT("RPG dialog is not registered.")); }
        auto* Button = Dialog->Buttons.FindByPredicate(
            [&A](const FAkUGCRpgDialogButtonState& B) { return B.ButtonId == A.Target; });
        if (!Button) { return Fail(Error, TEXT("RPG dialog button is not registered on this dialog.")); }
        // Amount has no expression form, so 0/1 is all a validated document can carry.
        Button->bEnabled = A.Amount != 0;
        return true;
    }
    default: return Fail(Error, TEXT("Unknown RPG action type."));
    }
}

bool FAkUGCRpgRuntime::Evaluate(FAkUGCRpgSnapshot& State, EAkUGCRpgEventType Event, FName Key, FName Triggering,
    int32& Budget, int32 Depth, FString* Error, FName OnlyTrigger) const
{
    using namespace AkUGCRpgRuntimePrivate;
    for (const auto& T : Document.Triggers)
    {
        // Include scans and condition evaluations, not just rewarded actions, in the budget.
        if (!Spend(Budget, Error)) { return false; }
        if (T.Event != Event || T.EventKey != Key || (!OnlyTrigger.IsNone() && T.Id != OnlyTrigger)
            || State.DisabledTriggers.Contains(T.Id)) { continue; }
        if (!ExecuteTrigger(State, T, Triggering, Budget, Depth, true, Error)) { return false; }
    }
    return true;
}

bool FAkUGCRpgRuntime::Check(FAkUGCRpgSnapshot& State, const FAkUGCRpgCondition& C, FName Unit, bool& bPass, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    int32 Left = 0, Right = 0;
    if (C.LeftExpression.IsUnused())
    {
        const int32* Current = FindScalar(State, C.Variable);
        if (!Current) { return Fail(Error, TEXT("RPG condition variable is not registered.")); }
        Left = *Current;
    }
    else if (!Resolve(State, C.LeftExpression, 0, Unit, Left, Error)) { return false; }
    if (!Resolve(State, C.ValueExpression, C.Value, Unit, Right, Error)) { return false; }
    bPass = Compare(Left, C.Operator, Right);
    return true;
}

bool FAkUGCRpgRuntime::ExecuteTrigger(FAkUGCRpgSnapshot& State, const FAkUGCRpgTriggerDefinition& T, FName Unit,
    int32& Budget, int32 Depth, bool bCheckConditions, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    if (bCheckConditions)
    {
        for (const auto& C : T.Conditions)
        {
            bool bPass = false;
            if (!Spend(Budget, Error) || !Check(State, C, Unit, bPass, Error)) { return false; }
            if (!bPass) { return true; }
        }
    }
    TArray<int32> Match;
    if (!FAkUGCRpgDocumentCodec::MatchBlocks(T.Actions, Match, Error)) { return false; }
    PushScope(State, T);
    const bool bExecuted = RunBlock(State, T, Match, 0, T.Actions.Num(), Unit, Budget, Depth, Error);
    State.Scopes.Pop();
    return bExecuted;
}

bool FAkUGCRpgRuntime::ExecuteFunction(FAkUGCRpgSnapshot& State, const FAkUGCRpgTriggerDefinition& T,
    const TArray<int32>& Arguments, FName Unit, int32& Budget, int32 Depth, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    if (Arguments.Num() != T.Parameters.Num())
    {
        return Fail(Error, TEXT("RPG function call passes the wrong number of arguments."));
    }
    if (Depth + 1 > AkUGCRpgLimits::MaxEventDepth)
    {
        return Fail(Error, TEXT("RPG nested event depth exceeded; command rolled back."));
    }
    TArray<int32> Match;
    if (!FAkUGCRpgDocumentCodec::MatchBlocks(T.Actions, Match, Error)) { return false; }
    PushScope(State, T);
    for (int32 Index = 0; Index < T.Parameters.Num(); ++Index)
    {
        int32* Slot = FindMutableScalar(State, T.Parameters[Index]);
        if (!Slot)
        {
            State.Scopes.Pop();
            return Fail(Error, TEXT("RPG function parameter is not a declared scalar local."));
        }
        *Slot = Arguments[Index];
    }
    // Conditions are never checked: a function body runs exactly as written.
    const bool bExecuted = RunBlock(State, T, Match, 0, T.Actions.Num(), Unit, Budget, Depth + 1, Error);
    State.Scopes.Pop();
    return bExecuted;
}

void FAkUGCRpgRuntime::RecordDebugStep(FAkUGCRpgSnapshot& State, FName TriggerId, int32 ActionIndex,
    EAkUGCRpgActionType ActionType, int32 Depth) const
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!bDebugTraceEnabled) { return; }
    FAkUGCRpgDebugStep Step;
    Step.TriggerId = TriggerId;
    Step.ActionIndex = ActionIndex;
    Step.ActionType = ActionType;
    Step.Depth = Depth;
    // Globals in document order keep the panel/overlay listing stable between runs.
    for (const FAkUGCRpgVariableDefinition& Variable : Document.Variables)
    {
        if (Step.Watch.Num() >= AkUGCRpgLimits::MaxDebugWatchValues) { break; }
        if (const int32* Found = FindScalar(State, Variable.Id))
        {
            FAkUGCRpgWatchValue Watch;
            Watch.Id = Variable.Id;
            Watch.Value = *Found;
            Step.Watch.Add(Watch);
        }
    }
    // The running trigger's locals follow, so a loop counter shows up next to the globals it drives.
    if (State.Scopes.Num() > 0)
    {
        for (const FAkUGCRpgVariableValues& Values : State.Scopes.Last().Locals)
        {
            if (Step.Watch.Num() >= AkUGCRpgLimits::MaxDebugWatchValues) { break; }
            FAkUGCRpgWatchValue Watch;
            Watch.Id = Values.Id;
            Watch.Value = Values.Values.Num() > 0 ? Values.Values[0] : 0;
            Step.Watch.Add(Watch);
        }
    }
    State.DebugTrace.Add(MoveTemp(Step));
    if (State.DebugTrace.Num() > AkUGCRpgLimits::MaxDebugTraceSteps)
    {
        State.DebugTrace.RemoveAt(0, State.DebugTrace.Num() - AkUGCRpgLimits::MaxDebugTraceSteps, EAllowShrinking::No);
    }
}

void FAkUGCRpgRuntime::ClearDebugTrace()
{
    Snapshot.DebugTrace.Reset();
}

FString FAkUGCRpgRuntime::DescribeDebugStep(const FAkUGCRpgDebugStep& Step) const
{
    return FString::Printf(TEXT("%s #%d %s (depth %d)"), *Step.TriggerId.ToString(), Step.ActionIndex + 1,
        *FAkUGCRpgDocumentCodec::ActionTypeToString(Step.ActionType), Step.Depth);
}

bool FAkUGCRpgRuntime::RunBlock(FAkUGCRpgSnapshot& State, const FAkUGCRpgTriggerDefinition& T, const TArray<int32>& Match,
    int32 Begin, int32 End, FName Unit, int32& Budget, int32 Depth, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    for (int32 I = Begin; I < End; )
    {
        const auto& A = T.Actions[I];
        if (!Spend(Budget, Error)) { return false; }
        if (State.ExecutedActions == MAX_int32) { return Fail(Error, TEXT("RPG executed-action counter overflow.")); }
        ++State.ExecutedActions;
        // Recorded before the action runs: a debugger should show what the action is about to see.
        RecordDebugStep(State, T.Id, I, A.Type, Depth);
        switch (A.Type)
        {
        case EAkUGCRpgActionType::If:
        {
            bool bPass = false;
            if (!Check(State, A.Condition, Unit, bPass, Error)) { return false; }
            const int32 Middle = Match[I];
            const int32 Close = T.Actions[Middle].Type == EAkUGCRpgActionType::Else ? Match[Middle] : Middle;
            const bool bOk = bPass ? RunBlock(State, T, Match, I + 1, Middle, Unit, Budget, Depth, Error)
                : Middle == Close || RunBlock(State, T, Match, Middle + 1, Close, Unit, Budget, Depth, Error);
            if (!bOk) { return false; }
            I = Close + 1;
            continue;
        }
        case EAkUGCRpgActionType::Repeat:
        {
            int32 Count = 0;
            if (!Resolve(State, A.AmountExpression, A.Amount, Unit, Count, Error)) { return false; }
            if (Count < 0 || Count > AkUGCRpgLimits::MaxRepeatCount) { return Fail(Error, TEXT("RPG Repeat count must be 0..1000.")); }
            for (int32 Iteration = 1; Iteration <= Count; ++Iteration)
            {
                if (!A.Key.IsNone())
                {
                    int32* Index = FindMutableScalar(State, A.Key);
                    if (!Index) { return Fail(Error, TEXT("RPG Repeat index variable is not registered.")); }
                    *Index = Iteration;
                }
                if (!RunBlock(State, T, Match, I + 1, Match[I], Unit, Budget, Depth, Error)) { return false; }
            }
            I = Match[I] + 1;
            continue;
        }
        case EAkUGCRpgActionType::ForEachUnitOfType:
        case EAkUGCRpgActionType::ForEachUnitInRegion:
        {
            const auto* Region = Document.Regions.FindByPredicate([&A](const FAkUGCRpgRegionDefinition& R) { return R.Id == A.Key; });
            const bool bByType = A.Type == EAkUGCRpgActionType::ForEachUnitOfType;
            if (!bByType && !Region) { return Fail(Error, TEXT("RPG ForEach region is not registered.")); }
            // The group is fixed when the loop starts, like a War3 unit group.
            TArray<FName> Group;
            for (const auto& U : State.Units)
            {
                if (U.bAlive && (bByType ? U.UnitId == A.Key : Inside(U.Location, *Region))) { Group.Add(U.Id); }
            }
            for (const FName Picked : Group)
            {
                if (!RunBlock(State, T, Match, I + 1, Match[I], Picked, Budget, Depth, Error)) { return false; }
            }
            I = Match[I] + 1;
            continue;
        }
        case EAkUGCRpgActionType::RunFunction:
        {
            const auto* Target = Document.Triggers.FindByPredicate([&A](const FAkUGCRpgTriggerDefinition& Other) { return Other.Id == A.Key; });
            if (!Target || Target->Event != EAkUGCRpgEventType::Function)
            {
                return Fail(Error, TEXT("RPG RunFunction target is not a Function trigger."));
            }
            TArray<int32> Arguments;
            for (const FAkUGCRpgExpression& Argument : A.Arguments)
            {
                int32 Value = 0;
                if (!Resolve(State, Argument, 0, Unit, Value, Error)) { return false; }
                Arguments.Add(Value);
            }
            if (!ExecuteFunction(State, *Target, Arguments, Unit, Budget, Depth, Error)) { return false; }
            break;
        }
        case EAkUGCRpgActionType::RunTrigger:
        {
            const auto* Target = Document.Triggers.FindByPredicate([&A](const FAkUGCRpgTriggerDefinition& Other) { return Other.Id == A.Key; });
            if (!Target) { return Fail(Error, TEXT("RPG RunTrigger target is not registered.")); }
            if (Depth + 1 > AkUGCRpgLimits::MaxEventDepth) { return Fail(Error, TEXT("RPG nested event depth exceeded; command rolled back.")); }
            if (!ExecuteTrigger(State, *Target, Unit, Budget, Depth + 1, A.Amount == 1, Error)) { return false; }
            break;
        }
        default:
            if (!RunAction(State, A, Unit, Budget, Depth, Error)) { return false; }
            break;
        }
        ++I;
    }
    return true;
}

bool FAkUGCRpgRuntime::Start(FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!bLoaded) { return Fail(Error, TEXT("RPG runtime must be loaded before Start.")); }
    if (Snapshot.bStarted) { return Fail(Error, TEXT("RPG GameStart has already run.")); }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    Candidate.bStarted = true;
    // Schedule before GameStart so its actions may enable or disable timers.
    for (int32 I = 0; I < Document.Triggers.Num(); ++I)
    {
        const auto& T = Document.Triggers[I];
        Candidate.TimerDueTimes[I] = T.Event == EAkUGCRpgEventType::Timer && !Candidate.DisabledTriggers.Contains(T.Id)
            ? T.TimerPeriodSeconds : -1.0;
    }
    int32 Budget = 0;
    if (!Evaluate(Candidate, EAkUGCRpgEventType::GameStart, NAME_None, NAME_None, Budget, 0, Error)) { return false; }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

bool FAkUGCRpgRuntime::AdvanceTime(double DeltaSeconds, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds < 0.0 || DeltaSeconds > AkUGCRpgLimits::MaxTimerPeriod)
    { return Fail(Error, TEXT("RPG time advance requires finite 0..3600 game seconds.")); }
    if (DeltaSeconds == 0.0) { return Succeed(Error); }
    const double End = Snapshot.ElapsedGameSeconds + DeltaSeconds;
    if (!FMath::IsFinite(End) || End <= Snapshot.ElapsedGameSeconds)
    { return Fail(Error, TEXT("RPG game clock overflow or loss of precision.")); }
    auto Candidate = Snapshot;
    int32 Firings = 0, Budget = 0;
    for (double Now = Snapshot.ElapsedGameSeconds; Now < End; )
    {
        const double SliceEnd = FMath::Min(End, Now + AkUGCRpgLimits::SimulationStep);
        if (SliceEnd <= Now) { return Fail(Error, TEXT("RPG game clock lost precision.")); }
        while (true)
        {
            int32 DueIndex = INDEX_NONE;
            double DueTime = SliceEnd;
            for (int32 I = 0; I < Candidate.TimerDueTimes.Num(); ++I)
            {
                const double Due = Candidate.TimerDueTimes[I];
                // Strict comparison preserves document order for equal deadlines.
                if (Due >= 0.0 && Due <= SliceEnd && (DueIndex == INDEX_NONE || Due < DueTime)) { DueIndex = I; DueTime = Due; }
            }
            if (DueIndex == INDEX_NONE) { break; }
            if (++Firings > AkUGCRpgLimits::MaxTimerFiringsPerAdvance || Candidate.TimerFirings == MAX_int32)
            { return Fail(Error, TEXT("RPG timer firing budget exceeded; time and actions rolled back.")); }
            const auto& T = Document.Triggers[DueIndex];
            Candidate.ElapsedGameSeconds = DueTime;
            if (!Evaluate(Candidate, EAkUGCRpgEventType::Timer, NAME_None, NAME_None, Budget, 0, Error, T.Id)) { return false; }
            ++Candidate.TimerFirings;
            // An Enable/DisableTrigger action on this timer already chose its next deadline.
            if (Candidate.TimerDueTimes[DueIndex] != DueTime) { continue; }
            if (T.bTimerRepeating)
            {
                const double Next = DueTime + T.TimerPeriodSeconds;
                if (!FMath::IsFinite(Next) || Next <= DueTime) { return Fail(Error, TEXT("RPG timer clock cannot progress.")); }
                Candidate.TimerDueTimes[DueIndex] = Next;
            }
            else { Candidate.TimerDueTimes[DueIndex] = -1.0; }
        }
        Candidate.ElapsedGameSeconds = SliceEnd;
        if (!Simulate(Candidate, SliceEnd - Now, Budget, Error)) { return false; }
        Now = SliceEnd;
    }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

bool FAkUGCRpgRuntime::Dispatch(EAkUGCRpgEventType Event, FName Key, FName SourceEntity, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    if (Event != EAkUGCRpgEventType::Interact && Event != EAkUGCRpgEventType::RegionEnter)
    {
        return Fail(Error, TEXT("Only Interact and authoritative RegionEnter may be dispatched publicly."));
    }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    const auto* Source = Unit(Candidate, SourceEntity);
    if (!Source || !IsFriendly(*Source)) { return Fail(Error, TEXT("RPG event requires a live Friendly source entity.")); }
    if (Event == EAkUGCRpgEventType::Interact)
    {
        const auto* Target = Unit(Candidate, Key);
        if (!Target || !Target->bAlive) { return Fail(Error, TEXT("Interact requires a live registered target entity.")); }
    }
    else
    {
        const auto* Region = Document.Regions.FindByPredicate([Key](const FAkUGCRpgRegionDefinition& R) { return R.Id == Key; });
        const TSet<FName>* Membership = Candidate.RegionMembership.Find(SourceEntity);
        if (!Region || !Membership || Membership->Contains(Key) || !Inside(Source->Location, *Region))
        {
            return Fail(Error, TEXT("RegionEnter requires an unconsumed authoritative outside-to-inside edge; use Move."));
        }
        Candidate.RegionMembership.FindChecked(SourceEntity).Add(Key);
    }
    const FName Triggering = Event == EAkUGCRpgEventType::Interact ? Key : SourceEntity;
    int32 Budget = 0;
    if (!Evaluate(Candidate, Event, Key, Triggering, Budget, 0, Error)) { return false; }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

FString FAkUGCRpgRuntime::DialogMessage(FName DialogId) const
{
    const auto* Dialog = Document.Dialogs.FindByPredicate(
        [DialogId](const FAkUGCRpgDialogDefinition& D) { return D.Id == DialogId; });
    return Dialog ? AkUGCRpgRuntimePrivate::Interpolate(Snapshot, Dialog->Message) : FString();
}

bool FAkUGCRpgRuntime::ClickDialogButton(FName DialogId, FName ButtonId, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    auto* Dialog = DialogState(Candidate, DialogId);
    if (!Dialog) { return Fail(Error, TEXT("RPG dialog is not registered.")); }
    if (!Dialog->bVisible) { return Fail(Error, TEXT("RPG dialog is not visible; clicks are rejected.")); }
    auto* Button = Dialog->Buttons.FindByPredicate(
        [ButtonId](const FAkUGCRpgDialogButtonState& B) { return B.ButtonId == ButtonId; });
    if (!Button) { return Fail(Error, TEXT("RPG dialog button is not registered on this dialog.")); }
    if (!Button->bEnabled) { return Fail(Error, TEXT("RPG dialog button is disabled; clicks are rejected.")); }
    ++Button->Clicks;
    int32 Budget = 0;
    if (!Evaluate(Candidate, EAkUGCRpgEventType::DialogButtonClicked, ButtonId, NAME_None, Budget, 0, Error)) { return false; }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

bool FAkUGCRpgRuntime::Damage(FName SourceEntity, FName TargetEntity, double Amount, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    if (!FMath::IsFinite(Amount) || Amount < 0.0 || Amount > AkUGCRpgLimits::MaxDamage)
    {
        return Fail(Error, TEXT("RPG damage must be finite and in 0..100000."));
    }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    const auto* Source = Unit(Candidate, SourceEntity);
    auto* Target = Unit(Candidate, TargetEntity);
    if (!Source || !Target || !Source->bAlive || !Target->bAlive)
    {
        return Fail(Error, TEXT("RPG damage requires live registered source and target entities."));
    }
    Target->CurrentHealth = FMath::Max(0.0, Target->CurrentHealth - Amount);
    int32 Budget = 0;
    if (Target->CurrentHealth == 0.0 && !Kill(Candidate, TargetEntity, Budget, 0, Error, SourceEntity)) { return false; }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

bool FAkUGCRpgRuntime::DamageDoodad(FName DoodadId, double Amount, FName SourceEntity, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    if (!FMath::IsFinite(Amount) || Amount <= 0.0 || Amount > AkUGCRpgLimits::MaxDamage)
    {
        return Fail(Error, TEXT("RPG doodad damage must be finite and in 1..100000."));
    }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    if (!SourceEntity.IsNone())
    {
        const auto* Source = Unit(Candidate, SourceEntity);
        if (!Source || !Source->bAlive) { return Fail(Error, TEXT("RPG doodad damage source is not a live entity.")); }
    }
    int32 Budget = 0;
    if (!DealDoodadDamage(Candidate, DoodadId, Amount, SourceEntity, Budget, 0, Error)) { return false; }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

bool FAkUGCRpgRuntime::Attack(FName Attacker, FName Victim, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    const auto* Source = Unit(Snapshot, Attacker);
    if (!Source || !Source->bAlive) { return Fail(Error, TEXT("RPG attack requires a live attacker.")); }
    const FAkUGCRpgUnitDefinition* Def = Definition(Source->UnitId);
    if (!Def) { return Fail(Error, TEXT("RPG attack requires an authored attacker.")); }
    if (Source->AttackCooldownRemaining > 0.0) { return Fail(Error, TEXT("RPG attack is on cooldown.")); }
    const double Swing = EffectiveAttackDamage(Attacker);
    if (Swing <= 0.0) { return Fail(Error, TEXT("RPG attacker deals no damage.")); }
    // Copy the parts we need: damage may raise events that grow (or reallocate) the unit array.
    const FVector Origin = Source->Location;

    if (const FAkUGCRpgDoodadDefinition* Prop = AkUGCRpgFindDoodad(Document, Victim))
    {
        const auto* PropState = Snapshot.Doodads.FindByPredicate([Victim](const FAkUGCRpgDoodadState& D) { return D.Id == Victim; });
        if (Prop->Health <= 0 || (PropState && PropState->bDestroyed))
        {
            return Fail(Error, TEXT("RPG attack target is already destroyed."));
        }
        // A prop is hit at its surface, so its blocking radius is part of the attacker's reach.
        const double Reach = Def->AttackRange + AkUGCRpgDoodadBlockingRadius(Prop->Kind) * Prop->Scale;
        if (FVector::Dist2D(Origin, Prop->Location) > Reach)
        {
            return Fail(Error, TEXT("RPG attack target is out of range."));
        }
        if (!DamageDoodad(Victim, Swing, Attacker, Error)) { return false; }
        if (auto* Self = Unit(Snapshot, Attacker)) { Self->AttackCooldownRemaining = Def->AttackCooldown; }
        return Succeed(Error);
    }

    const auto* Target = Unit(Snapshot, Victim);
    if (!Target || !Target->bAlive) { return Fail(Error, TEXT("RPG attack requires a live target.")); }
    if (!IsHostile(*Source, *Target)) { return Fail(Error, TEXT("RPG attack target is not hostile.")); }
    if (FVector::Dist2D(Origin, Target->Location) > Def->AttackRange)
    {
        return Fail(Error, TEXT("RPG attack target is out of range."));
    }
    if (!Damage(Attacker, Victim, Swing, Error)) { return false; }
    if (auto* Self = Unit(Snapshot, Attacker)) { Self->AttackCooldownRemaining = Def->AttackCooldown; }
    return Succeed(Error);
}

TSet<FName> FAkUGCRpgRuntime::BrokenDoodads(const FAkUGCRpgSnapshot& State) const
{
    TSet<FName> Result;
    for (const FAkUGCRpgDoodadState& D : State.Doodads) { if (D.bDestroyed) { Result.Add(D.Id); } }
    return Result;
}

bool FAkUGCRpgRuntime::IsBlockedNow(const FAkUGCRpgSnapshot& State, FVector Location, FName* OutObstacle) const
{
    const TSet<FName> Broken = BrokenDoodads(State);
    return AkUGCRpgIsBlockedAt(Document, Location, OutObstacle, Broken.IsEmpty() ? nullptr : &Broken);
}

bool FAkUGCRpgRuntime::BreakDoodad(FAkUGCRpgSnapshot& State, FName DoodadId, FName SourceEntity, int32& Budget,
    int32 EventDepth, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    if (EventDepth > AkUGCRpgLimits::MaxEventDepth) { return Fail(Error, TEXT("RPG nested event depth exceeded; command rolled back.")); }
    auto* Prop = State.Doodads.FindByPredicate([DoodadId](const FAkUGCRpgDoodadState& D) { return D.Id == DoodadId; });
    if (!Prop || Prop->bDestroyed) { return true; }
    Prop->Health = 0;
    Prop->bDestroyed = true;
    // Breaking a blocking prop opens its cells; plan future paths through the gap. In-flight paths stay
    // valid because destruction only ever removes obstacles.
    if (bHasNavGrid)
    {
        const TSet<FName> Broken = BrokenDoodads(State);
        bHasNavGrid = AkUGCRpgBuildNavGrid(Document, NavGrid, &Broken);
    }
    const FAkUGCRpgDoodadDefinition* Def = AkUGCRpgFindDoodad(Document, DoodadId);
    const FVector Location = Def ? Def->Location : FVector::ZeroVector;
    if (Def && !Def->YieldItem.IsNone())
    {
        // A full ground-item table skips the drop instead of failing the command, like unit loot.
        for (int32 Copy = 0; Copy < Def->YieldCount; ++Copy) { AddGroundItem(State, Def->YieldItem, Location); }
    }
    return Evaluate(State, EAkUGCRpgEventType::DoodadDestroyed, DoodadId, SourceEntity, Budget, EventDepth, Error);
}

bool FAkUGCRpgRuntime::DealDoodadDamage(FAkUGCRpgSnapshot& State, FName DoodadId, double Amount, FName SourceEntity,
    int32& Budget, int32 EventDepth, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    const FAkUGCRpgDoodadDefinition* Def = AkUGCRpgFindDoodad(Document, DoodadId);
    if (!Def) { return Fail(Error, TEXT("RPG doodad is not registered.")); }
    if (Def->Health == 0) { return Fail(Error, TEXT("RPG doodad is not destructible.")); }
    auto* Prop = State.Doodads.FindByPredicate([DoodadId](const FAkUGCRpgDoodadState& D) { return D.Id == DoodadId; });
    if (!Prop) { return Fail(Error, TEXT("RPG doodad state is missing.")); }
    // A destroyed prop is a no-op: repeat hits from a loop or a stale order must not re-fire the event.
    if (Prop->bDestroyed) { return true; }
    if (Amount > 0.0) { Prop->Health = FMath::Max(0, Prop->Health - static_cast<int32>(FMath::RoundToDouble(Amount))); }
    return Prop->Health > 0 || BreakDoodad(State, DoodadId, SourceEntity, Budget, EventDepth, Error);
}

bool FAkUGCRpgRuntime::Move(FName EntityId, FVector Location, FString* Error)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    if (!ValidLocation(Location)) { return Fail(Error, TEXT("RPG move requires finite bounded coordinates.")); }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    const auto* Moving = Unit(Candidate, EntityId);
    if (!Moving || !Moving->bAlive) { return Fail(Error, TEXT("RPG move requires a live registered entity.")); }
    // Blocking is 2D; a unit already standing inside an obstacle may still step out of it below.
    if (IsBlockedNow(Candidate, Location) && !IsBlockedNow(Candidate, Moving->Location))
    {
        // With a nav grid a blocked click becomes "walk as close as you can" instead of a hard refusal.
        TArray<FVector2D> Points;
        const FVector2D Goal2D(Location.X, Location.Y);
        if (!bHasNavGrid || !NavGrid.FindPath(FVector2D(Moving->Location.X, Moving->Location.Y), Goal2D, Points)
            || Points.IsEmpty())
        {
            return Fail(Error, TEXT("RPG move destination is blocked by terrain or a doodad."));
        }
        auto* Ordered = Unit(Candidate, EntityId);
        if (!Ordered || !Ordered->bAlive) { return Fail(Error, TEXT("RPG move requires a live registered entity.")); }
        const FVector2D Last = Points.Last();
        Ordered->Order = EAkUGCRpgUnitOrder::Move;
        Ordered->OrderTarget = NAME_None;
        Ordered->OrderLocation = FVector(Last.X, Last.Y, AkUGCRpgGroundHeight(Document, Last));
        Ordered->bAttackMove = false;
        Ordered->bAutoOrder = false;
        Ordered->Path.Reset();
        for (const FVector2D& Point : Points)
        {
            Ordered->Path.Add(FVector(Point.X, Point.Y, AkUGCRpgGroundHeight(Document, Point)));
        }
        // The final waypoint is the standing spot, so the leftover leg to the blocked click is dropped.
        if (!Ordered->Path.IsEmpty()) { Ordered->Path.Pop(); }
        Ordered->PathGoal = FVector(Ordered->OrderLocation.X, Ordered->OrderLocation.Y, 0.0);
        Ordered->bPathPlanned = true;
        Snapshot = MoveTemp(Candidate);
        return Succeed(Error);
    }
    int32 Budget = 0; // Shared by ALL enter events caused by this atomic Move.
    if (!Relocate(Candidate, EntityId, Location, Budget, Error)) { return false; }
    // A teleport supersedes any planned route.
    if (auto* Moved = Unit(Candidate, EntityId)) { Moved->Path.Reset(); Moved->bPathPlanned = false; Moved->PathGoal = FVector::ZeroVector; }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

FVector FAkUGCRpgRuntime::FollowPoint(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit,
    const FAkUGCRpgUnitState& Leader) const
{
    const double Gap = RadiusOf(Unit) + RadiusOf(Leader) + AkUGCRpgLimits::FollowGap;
    FVector Away(Unit.Location.X - Leader.Location.X, Unit.Location.Y - Leader.Location.Y, 0.0);
    const double Distance = Away.Size2D();
    if (Distance <= KINDA_SMALL_NUMBER)
    {
        // Stacked on the leader: aim one gap behind it along the direction it is travelling.
        FVector Heading(Unit.OrderLocation.X - Leader.Location.X, Unit.OrderLocation.Y - Leader.Location.Y, 0.0);
        if (Heading.Size2D() <= KINDA_SMALL_NUMBER) { Heading = FVector(-1.0, 0.0, 0.0); }
        Heading /= Heading.Size2D();
        Away = -Heading;
    }
    else
    {
        Away /= Distance;
    }
    return FVector(Leader.Location.X + Away.X * Gap, Leader.Location.Y + Away.Y * Gap, Leader.Location.Z);
}

bool FAkUGCRpgRuntime::OrderMoveGroup(const TArray<FName>& Units, FVector Location, FString* Error,
    bool bAttackMove)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (Units.IsEmpty()) { return true; }
    // The formation decides where each unit stands; the queue decides how they get there.
    TArray<FVector> Points;
    {
        TArray<double> Steps;
        Steps.Reserve(Units.Num());
        for (const FName& UnitId : Units)
        {
            const auto* Unit = Snapshot.Units.FindByPredicate([UnitId](const FAkUGCRpgUnitState& U)
            {
                return U.Id == UnitId;
            });
            const auto* Def = Unit ? Definition(Unit->UnitId) : nullptr;
            Steps.Add(Def ? FAkUGCRpgFormation::SpacingFor(Def->BodyRadius, Def->AttackRange)
                          : AkUGCRpgFormationLimits::MinSpacing);
        }
        double Step = AkUGCRpgFormationLimits::MinSpacing;
        for (const double Candidate : Steps) { Step = FMath::Max(Step, Candidate); }
        FAkUGCRpgFormation::Spread(Units.Num(), Location, Step, AkUGCRpgFormationLimits::DefaultRadius, Points);
    }
    for (int32 Index = 0; Index < Units.Num(); ++Index)
    {
        const FVector Destination = Points.IsValidIndex(Index) ? Points[Index] : Location;
        if (!OrderMove(Units[Index], Destination, Error, bAttackMove))
        {
            if (!OrderMove(Units[Index], Location, Error, bAttackMove)) { return false; }
        }
    }
    // Only after the destinations land: the queue is expressed on the units the orders just touched.
    for (int32 Index = 0; Index < Units.Num(); ++Index)
    {
        auto* Ordered = Unit(Snapshot, Units[Index]);
        if (!Ordered) { continue; }
        Ordered->FollowTarget = Index > 0 ? Units[Index - 1] : NAME_None;
    }
    return true;
}

bool FAkUGCRpgRuntime::OrderMove(FName EntityId, FVector Location, FString* Error, bool bAttackMove)
{
    using namespace AkUGCRpgRuntimePrivate;
    if (!RequireStarted(Error)) { return false; }
    if (!ValidLocation(Location)) { return Fail(Error, TEXT("RPG move requires finite bounded coordinates.")); }
    FAkUGCRpgSnapshot Candidate = Snapshot;
    const auto* Moving = Unit(Candidate, EntityId);
    if (!Moving || !Moving->bAlive) { return Fail(Error, TEXT("RPG move requires a live registered entity.")); }
    // Blocking is 2D; a unit already standing inside an obstacle may still walk out of it.
    const bool bBlockedGoal = IsBlockedNow(Candidate, Location) && !IsBlockedNow(Candidate, Moving->Location);
    FVector Goal = Location;
    TArray<FVector2D> Detour;
    if (bBlockedGoal)
    {
        // Walk as close as the nav grid allows; without one the click is refused like before.
        if (!bHasNavGrid || !NavGrid.FindPath(FVector2D(Moving->Location.X, Moving->Location.Y),
            FVector2D(Location.X, Location.Y), Detour) || Detour.IsEmpty())
        {
            return Fail(Error, TEXT("RPG move destination is blocked by terrain or a doodad."));
        }
        const FVector2D Last = Detour.Last();
        Detour.Pop();
        Goal = FVector(Last.X, Last.Y, 0.0);
    }
    Goal = FindFreeDestination(Candidate, *Moving, FVector(Goal.X, Goal.Y, Goal.Z));
    auto* Ordered = Unit(Candidate, EntityId);
    if (!Ordered || !Ordered->bAlive) { return Fail(Error, TEXT("RPG move requires a live registered entity.")); }
    Ordered->Order = EAkUGCRpgUnitOrder::Move;
    Ordered->OrderTarget = NAME_None;
    Ordered->OrderLocation = FVector(Goal.X, Goal.Y, AkUGCRpgGroundHeight(Document, FVector2D(Goal.X, Goal.Y)));
    // An attack-move is the same walk, with the standing instruction "fight anything hostile on the way".
    Ordered->bAttackMove = bAttackMove;
    // A lone order breaks the file: only OrderMoveGroup links units to each other.
    Ordered->FollowTarget = NAME_None;
    Ordered->bAutoOrder = false;
    if (bBlockedGoal)
    {
        Ordered->Path.Reset();
        for (const FVector2D& Point : Detour) { Ordered->Path.Add(FVector(Point.X, Point.Y, AkUGCRpgGroundHeight(Document, Point))); }
        Ordered->PathGoal = Ordered->OrderLocation;
        Ordered->bPathPlanned = true;
    }
    else { PlanPath(*Ordered, FVector2D(Goal.X, Goal.Y)); }
    Snapshot = MoveTemp(Candidate);
    return Succeed(Error);
}

void FAkUGCRpgRuntime::PlanPath(FAkUGCRpgUnitState& Unit, const FVector2D& Goal) const
{
    Unit.Path.Reset();
    Unit.PathGoal = FVector(Goal.X, Goal.Y, AkUGCRpgGroundHeight(Document, Goal));
    Unit.bPathPlanned = true;
    if (!bHasNavGrid) { return; }
    TArray<FVector2D> Points;
    if (!NavGrid.FindPath(FVector2D(Unit.Location.X, Unit.Location.Y), Goal, Points)) { return; }
    for (const FVector2D& Point : Points)
    {
        Unit.Path.Add(FVector(Point.X, Point.Y, AkUGCRpgGroundHeight(Document, Point)));
    }
}

bool FAkUGCRpgRuntime::Relocate(FAkUGCRpgSnapshot& State, FName EntityId, FVector Location, int32& Budget, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    auto* Moving = Unit(State, EntityId);
    const TSet<FName>* PreviousPtr = State.RegionMembership.Find(EntityId);
    if (!Moving || !Moving->bAlive || !PreviousPtr) { return Fail(Error, TEXT("RPG relocation requires a live registered entity.")); }
    const TSet<FName> Previous = *PreviousPtr;
    Moving->Location = Location;
    TSet<FName> Next;
    for (const auto& Region : Document.Regions)
    {
        if (!Inside(Location, Region)) { continue; }
        Next.Add(Region.Id);
        // Re-find each time: an enter event may kill this unit or create units (reallocating the array).
        const auto* Now = Unit(State, EntityId);
        if (!Previous.Contains(Region.Id) && Now && IsFriendly(*Now)
            && !Evaluate(State, EAkUGCRpgEventType::RegionEnter, Region.Id, EntityId, Budget, 0, Error)) { return false; }
    }
    State.RegionMembership.Add(EntityId, MoveTemp(Next));
    return PickUp(State, EntityId, Budget, Error);
}

bool FAkUGCRpgRuntime::Simulate(FAkUGCRpgSnapshot& State, double DeltaSeconds, int32& Budget, FString* Error) const
{
    using namespace AkUGCRpgRuntimePrivate;
    // Index loop: units created by events during this step are appended and simulated in the same step.
    for (int32 Index = 0; Index < State.Units.Num(); ++Index)
    {
        const auto* Def = Definition(State.Units[Index].UnitId);
        if (!State.Units[Index].bAlive || !Def) { continue; }
        {
            FAkUGCRpgUnitState& Ticking = State.Units[Index];
            Ticking.AttackCooldownRemaining = FMath::Max(0.0, Ticking.AttackCooldownRemaining - DeltaSeconds);
            Ticking.Mana = FMath::Min(Ticking.MaximumMana, Ticking.Mana + Def->ManaRegen * DeltaSeconds);
            for (auto& Cooldown : Ticking.AbilityCooldowns) { Cooldown.Value = FMath::Max(0.0, Cooldown.Value - DeltaSeconds); }
            double Harm = 0.0, Mend = 0.0;
            for (auto& B : Ticking.Buffs)
            {
                const auto* BuffDef = Document.Buffs.FindByPredicate([&B](const FAkUGCRpgBuffDefinition& D) { return D.Id == B.BuffId; });
                const double Active = FMath::Min(DeltaSeconds, B.Remaining);
                if (BuffDef) { Harm += BuffDef->DamagePerSecond * Active; Mend += BuffDef->HealPerSecond * Active; }
                B.Remaining -= DeltaSeconds;
            }
            Ticking.Buffs.RemoveAll([](const FAkUGCRpgBuffState& B) { return B.Remaining <= 0.0; });
            Ticking.CurrentHealth = FMath::Min(Ticking.MaximumHealth, Ticking.CurrentHealth + Mend);
            if (Harm > 0.0)
            {
                // Lethal damage-over-time raises UnitKilled; the array may grow, so re-read by index afterwards.
                const FName Id = Ticking.Id;
                if (!DealDamage(State, Id, Harm, Budget, 0, Error)) { return false; }
                if (!State.Units[Index].bAlive) { continue; }
            }
        }
        FAkUGCRpgUnitState& U = State.Units[Index];
        if (IsStunned(U)) { continue; }
        const bool bAttackMoving = U.Order == EAkUGCRpgUnitOrder::Move && U.bAttackMove;
        // Idle acquisition is opt-in; an attack-move is an order the player gave and still engages on the way.
        const bool bAcquires = bAttackMoving || (U.Order == EAkUGCRpgUnitOrder::None && Def->bAutoAcquireIdle);
        if (bAcquires && Def->AcquireRange > 0.0)
        {
            double Best = Def->AcquireRange * Def->AcquireRange;
            FName Chosen;
            for (const auto& Other : State.Units)
            {
                const double D2 = FVector::DistSquared2D(U.Location, Other.Location);
                // Strict comparison keeps unit order on ties, so acquisition is deterministic.
                if (Other.bAlive && IsHostile(U, Other) && (D2 < Best || (Chosen.IsNone() && D2 == Best))) { Best = D2; Chosen = Other.Id; }
            }
            if (!Chosen.IsNone())
            {
                // OrderLocation is kept as the attack-move goal to resume after this fight.
                U.bAttackMove = bAttackMoving;
                U.LeashAnchor = U.Location;
                U.Order = EAkUGCRpgUnitOrder::Attack; U.OrderTarget = Chosen; U.bAutoOrder = true;
            }
        }
        if (Def->AcquireRange > 0.0)
        {
            // AI units spend their step on the first ability that is ready and worth casting.
            const FName Id = U.Id;
            bool bCast = false;
            for (const FName Ability : Def->Abilities)
            {
                FString Reason;
                if (!TryCast(State, Id, Ability, NAME_None, true, bCast, Reason, Budget, 0, Error)) { return false; }
                if (bCast) { break; }
            }
            // A cast may raise events that grow the array, so U must not be used after one.
            if (bCast) { continue; }
        }
        if (U.Order == EAkUGCRpgUnitOrder::None)
        {
            // Standing bodies still keep their distance: an idle unit drifts out of an overlap, capped per step so it
            // reads as a shuffle rather than a teleport - and so a group that was ordered into each other settles.
            const FName IdleId = U.Id;
            const FVector Settled = ResolveSeparation(State, U, U.Location, AkUGCRpgLimits::IdleSeparationPerStep);
            if (!Settled.Equals(U.Location, 0.01) && !IsBlockedNow(State, Settled) && ValidLocation(Settled))
            {
                State.Units[Index].Location = Settled;
            }
            continue;
        }
        FVector Goal = U.OrderLocation;
        double Stop = 0.0;
        if (U.Order == EAkUGCRpgUnitOrder::Attack)
        {
            auto* Target = Unit(State, U.OrderTarget);
            if (!Target || !Target->bAlive)
            {
                // Auto attacks resume their attack-move, or walk back to where the unit was standing.
                if (U.bAutoOrder)
                {
                    U.Order = EAkUGCRpgUnitOrder::Move;
                    if (!U.bAttackMove) { U.OrderLocation = U.LeashAnchor; }
                }
                else { U.Order = EAkUGCRpgUnitOrder::None; U.bAttackMove = false; }
                U.bAutoOrder = false;
                continue;
            }
            const double Leash = Def->AcquireRange * 1.5 + Def->AttackRange;
            // Attack-move fights commit; idle acquisitions give up beyond the leash.
            if (U.bAutoOrder && !U.bAttackMove && FVector::DistSquared2D(U.Location, U.LeashAnchor) > Leash * Leash)
            {
                U.Order = EAkUGCRpgUnitOrder::Move; U.OrderLocation = U.LeashAnchor; U.bAutoOrder = false;
                Goal = U.LeashAnchor;
            }
            else if (FVector::DistSquared2D(U.Location, Target->Location) <= Def->AttackRange * Def->AttackRange)
            {
                const double Damage = FMath::Max(0.0, (Def->AttackDamage + AttackBonus(U)) * HandicapOf(U));
                if (U.AttackCooldownRemaining > 0.0 || Damage <= 0.0) { continue; }
                U.AttackCooldownRemaining = Def->AttackCooldown;
                // Kill may create units; U and Target must not be used afterwards.
                // The attacker is named, not anonymous: the kill event and the experience bounty both depend on
                // knowing who swung, and an AI unit's swing is the same hit as a player's.
                if (!DealDamage(State, Target->Id, Damage, Budget, 0, Error, U.Id)) { return false; }
                continue;
            }
            else { Goal = Target->Location; Stop = Def->AttackRange * 0.9; }
        }
        // Grid navigation: with a heightmap the unit walks A* waypoints, so walls and rivers are routed around.
        FVector SteerGoal = Goal;
        if (bHasNavGrid)
        {
            const FVector2D Goal2D(Goal.X, Goal.Y);
            const double GoalDrift = FVector2D::DistSquared(FVector2D(U.PathGoal.X, U.PathGoal.Y), Goal2D);
            if (U.Path.IsEmpty() && (!U.bPathPlanned || GoalDrift > FMath::Square(NavGrid.CellSize))) { PlanPath(U, Goal2D); }
            while (!U.Path.IsEmpty()
                && FVector::DistSquared2D(U.Location, U.Path[0]) <= FMath::Square(AkUGCRpgLimits::PathArrivalRadius))
            {
                U.Path.RemoveAt(0);
            }
            if (!U.Path.IsEmpty()) { SteerGoal = U.Path[0]; }
        }
        // A queue: follow the unit ahead at one body-gap, so a squad files through a gap instead of piling into it.
        // The link drops itself when the leader dies or gets more than MaxFollowDistance ahead - which is exactly the
        // "catch up on my own, then rejoin the file" behaviour, with no extra state to keep in sync.
        if (!U.FollowTarget.IsNone())
        {
            const FAkUGCRpgUnitState* Leader = Unit(State, U.FollowTarget);
            const double LeaderDistance = Leader ? FVector::Dist2D(U.Location, Leader->Location) : -1.0;
            // Near its own slot the follower leaves the file and takes its place: a queue is how the group travels,
            // a formation is where it ends up. Without this the tail would hold position behind the leader for ever.
            const bool bAtDestination = FVector::Dist2D(U.Location, U.OrderLocation)
                <= AkUGCRpgLimits::FollowReleaseRadius;
            if (bAtDestination || !Leader || !Leader->bAlive
                || LeaderDistance > AkUGCRpgLimits::MaxFollowDistance)
            {
                State.Units[Index].FollowTarget = NAME_None;
            }
            else
            {
                const FVector Behind = FollowPoint(State, U, *Leader);
                // Standing right where the file wants us is arrival for this leg; the goal itself only matters to the
                // unit at the head of the queue.
                SteerGoal = Behind;
                if (FVector::Dist2D(U.Location, Behind) <= AkUGCRpgLimits::PathArrivalRadius * 0.5
                    && FVector::Dist2D(Leader->Location, U.OrderLocation) > AkUGCRpgLimits::PathArrivalRadius)
                {
                    // Hold position: the queue is waiting for the leader to move on.
                    continue;
                }
            }
        }
        // A body on the line is walked around, not pushed through: the steer goal becomes a point beside it. Once the
        // unit passes it the geometry stops matching, so the unit is back on its own route without any bookkeeping.
        SteerGoal = AvoidCrowd(State, U, SteerGoal);
        const FVector Delta = SteerGoal - U.Location;
        const double Distance = Delta.Size();
        const double GoalDistance = FVector::Dist2D(U.Location, Goal);
        double ItemSpeed = 0.0;
        for (const FName Item : U.Items) { if (const auto* ItemInfo = ItemDef(Item)) { ItemSpeed += ItemInfo->SpeedBonus; } }
        // Somebody else standing on the goal makes it unreachable, so "at arm's length from it" is arrival: without
        // this the unit would orbit the occupant forever and the HUD would keep claiming it is on its way.
        if (U.Order == EAkUGCRpgUnitOrder::Move)
        {
            bool bGoalOccupied = false;
            double ClosestApproach = TNumericLimits<double>::Max();
            for (const FAkUGCRpgUnitState& Other : State.Units)
            {
                if (Other.Id == U.Id || !Other.bAlive) { continue; }
                if (FVector::Dist2D(Goal, Other.Location) < RadiusOf(U) + RadiusOf(Other) - 0.01)
                {
                    bGoalOccupied = true;
                    ClosestApproach = FMath::Min(ClosestApproach, RadiusOf(U) + RadiusOf(Other));
                }
            }
            // The body on the goal is the wall: standing at exactly touching distance from it is as close as the unit
            // can ever get, so that is where it stops.
            // A step rarely lands exactly on the touching distance: allow a small margin so the unit does not orbit
            // the occupant for ever because it is half a step short.
            if (bGoalOccupied && GoalDistance <= ClosestApproach + 5.0)
            {
                State.Units[Index].Order = EAkUGCRpgUnitOrder::None;
                State.Units[Index].bAttackMove = false;
                State.Units[Index].Path.Reset();
                State.Units[Index].bPathPlanned = false;
                continue;
            }
        }
        // Close enough to the goal counts as arrived: another body standing on it can keep a unit one radius away
        // forever, and "still walking" would then be a lie the HUD repeats every frame.
        if (U.Order == EAkUGCRpgUnitOrder::Move && GoalDistance <= AkUGCRpgLimits::PathArrivalRadius)
        {
            U.Order = EAkUGCRpgUnitOrder::None;
            U.bAttackMove = false;
            U.Path.Reset();
            U.bPathPlanned = false;
            continue;
        }
        const double Step = (Def->MoveSpeed + ItemSpeed) * SpeedMultiplier(U) * DeltaSeconds;
        if (Step <= 0.0) { continue; }
        FVector Next;
        if (U.Order == EAkUGCRpgUnitOrder::Move && GoalDistance <= Step)
        {
            Next = Goal; U.Order = EAkUGCRpgUnitOrder::None; U.bAttackMove = false;
            U.Path.Reset(); U.bPathPlanned = false;
        }
        else
        {
            // Stop short only on the final leg; intermediate waypoints are walked through.
            const double Allowance = FVector::DistSquared2D(SteerGoal, Goal) <= 1.0 ? Stop : 0.0;
            const double Travel = FMath::Min(Step, Distance - Allowance);
            if (Travel <= 0.0) { continue; }
            Next = U.Location + Delta / Distance * Travel;
        }
        const FName Id = U.Id;
        // Heightmap documents keep every unit on the ground it is walking over.
        if (bHasNavGrid) { Next.Z = AkUGCRpgGroundHeight(Document, FVector2D(Next.X, Next.Y)); }
        if (!ValidLocation(Next)) { return Fail(Error, TEXT("RPG unit simulation left the spatial budget.")); }
        // 2D obstacles stop the straight step; axis-aligned sliding keeps moving units rounding corners.
        if (!IsBlockedNow(State, U.Location) && IsBlockedNow(State, Next))
        {
            const FVector SlideX(Next.X, U.Location.Y, U.Location.Z);
            const FVector SlideY(U.Location.X, Next.Y, U.Location.Z);
            if (!IsBlockedNow(State, SlideX)) { Next = SlideX; }
            else if (!IsBlockedNow(State, SlideY)) { Next = SlideY; }
            else { continue; }
        }
        // Walking into a neighbour is resolved before the step lands: the unit slides around the body in its way.
        Next = ResolveSeparation(State, U, Next, 0.0);
        const bool bNoProgress = FVector::Dist2D(Next, U.Location) <= 0.5;
        if (IsBlockedNow(State, Next) || !ValidLocation(Next)) { continue; }
        if (bNoProgress && U.Order == EAkUGCRpgUnitOrder::Move
            && GoalDistance <= AkUGCRpgLimits::PathArrivalRadius + RadiusOf(U) + AkUGCRpgLimits::DefaultBodyRadius)
        {
            // Somebody is standing on the spot and the unit cannot get any closer: that is "arrived beside it".
            // Without this the unit would push against a body worth one radius forever and never look idle.
            State.Units[Index].Order = EAkUGCRpgUnitOrder::None;
            State.Units[Index].bAttackMove = false;
            State.Units[Index].Path.Reset();
            State.Units[Index].bPathPlanned = false;
            continue;
        }
        if (!Relocate(State, Id, Next, Budget, Error)) { return false; }
    }
    // Corpses of created units decay; document units stay so they can be revived and referenced.
    State.Units.RemoveAll([&State](const FAkUGCRpgUnitState& U)
    {
        const bool bDecayed = U.bSpawned && !U.bAlive && State.ElapsedGameSeconds - U.DeathTime >= AkUGCRpgLimits::CorpseSeconds;
        if (bDecayed) { State.RegionMembership.Remove(U.Id); }
        return bDecayed;
    });
    return true;
}
