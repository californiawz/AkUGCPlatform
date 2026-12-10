#include "Rpg/AkUGCRpgSpectator.h"

EAkUGCRpgSpectatorFollow FAkUGCRpgSpectatorPanel::NextFollow(EAkUGCRpgSpectatorFollow Current)
{
    switch (Current)
    {
    case EAkUGCRpgSpectatorFollow::All: return EAkUGCRpgSpectatorFollow::Friendly;
    case EAkUGCRpgSpectatorFollow::Friendly: return EAkUGCRpgSpectatorFollow::Hostile;
    case EAkUGCRpgSpectatorFollow::Hostile: return EAkUGCRpgSpectatorFollow::Neutral;
    default: return EAkUGCRpgSpectatorFollow::All;
    }
}

const TCHAR* FAkUGCRpgSpectatorPanel::FollowName(EAkUGCRpgSpectatorFollow Follow)
{
    switch (Follow)
    {
    case EAkUGCRpgSpectatorFollow::Friendly: return TEXT("友方");
    case EAkUGCRpgSpectatorFollow::Hostile: return TEXT("敌方");
    case EAkUGCRpgSpectatorFollow::Neutral: return TEXT("中立");
    default: return TEXT("全部");
    }
}

namespace
{
    bool Matches(EAkUGCRpgFaction Faction, EAkUGCRpgSpectatorFollow Follow)
    {
        switch (Follow)
        {
        case EAkUGCRpgSpectatorFollow::Friendly: return Faction == EAkUGCRpgFaction::Friendly;
        case EAkUGCRpgSpectatorFollow::Hostile: return Faction == EAkUGCRpgFaction::Hostile;
        case EAkUGCRpgSpectatorFollow::Neutral: return Faction == EAkUGCRpgFaction::Neutral;
        default: return true;
        }
    }
}

FAkUGCRpgSpectatorSummary FAkUGCRpgSpectatorPanel::Build(const FAkUGCRpgSnapshot& Snapshot,
    const FAkUGCRpgDocument& Document, int32 Frame, EAkUGCRpgSpectatorFollow Follow)
{
    FAkUGCRpgSpectatorSummary Summary;
    Summary.Frame = Frame;
    Summary.Follow = Follow;
    Summary.FocusName = FollowName(Follow);
    double Lowest = 1.0;
    for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
    {
        const FAkUGCRpgUnitDefinition* Definition = Document.Units.FindByPredicate(
            [&Unit](const FAkUGCRpgUnitDefinition& Candidate) { return Candidate.Id == Unit.UnitId; });
        // A unit whose definition is missing still exists in the world; counting it as neutral is the honest guess.
        const EAkUGCRpgFaction Faction = Definition ? Definition->Faction : EAkUGCRpgFaction::Neutral;
        int32* Alive = nullptr;
        int32* Total = nullptr;
        switch (Faction)
        {
        case EAkUGCRpgFaction::Friendly: Alive = &Summary.FriendlyAlive; Total = &Summary.FriendlyTotal; break;
        case EAkUGCRpgFaction::Hostile: Alive = &Summary.HostileAlive; Total = &Summary.HostileTotal; break;
        default: Alive = &Summary.NeutralAlive; Total = &Summary.NeutralTotal; break;
        }
        ++(*Total);
        if (Unit.bAlive)
        {
            ++(*Alive);
        }
        if (Matches(Faction, Follow))
        {
            ++Summary.FocusTotal;
            if (Unit.bAlive)
            {
                ++Summary.FocusAlive;
                if (Unit.MaximumHealth > KINDA_SMALL_NUMBER)
                {
                    Lowest = FMath::Min(Lowest, FMath::Clamp(Unit.CurrentHealth / Unit.MaximumHealth, 0.0, 1.0));
                }
            }
        }
    }
    Summary.FocusLowestHealth = Summary.FocusAlive > 0 ? Lowest : 1.0;
    return Summary;
}

FString FAkUGCRpgSpectatorPanel::Describe(const FAkUGCRpgSpectatorSummary& Summary)
{
    const FString Frame = Summary.Frame == INDEX_NONE
        ? FString(TEXT("未开始"))
        : FString::Printf(TEXT("第 %d 帧"), Summary.Frame);
    FString Text = FString::Printf(TEXT("%s · 友方 %d/%d · 敌方 %d/%d · 中立 %d/%d"), *Frame,
        static_cast<int32>(Summary.FriendlyAlive), static_cast<int32>(Summary.FriendlyTotal),
        static_cast<int32>(Summary.HostileAlive), static_cast<int32>(Summary.HostileTotal),
        static_cast<int32>(Summary.NeutralAlive), static_cast<int32>(Summary.NeutralTotal));
    if (Summary.Follow != EAkUGCRpgSpectatorFollow::All)
    {
        // Built by concatenation rather than a "%%" escape: the format checker is picky about literal percent signs,
        // and this line is read by humans and by the acceptance probe alike.
        const int32 Percent = static_cast<int32>(FMath::RoundToInt(Summary.FocusLowestHealth * 100.0));
        Text += FString::Printf(TEXT(" · 跟随：%s %d/%d（最低血量 %d"), *Summary.FocusName,
            static_cast<int32>(Summary.FocusAlive), static_cast<int32>(Summary.FocusTotal), Percent);
        Text += TEXT("％）");
    }
    return Text;
}

void FAkUGCRpgSpectatorCamera::NoteEvent(FName UnitId, double Amount)
{
    if (UnitId.IsNone() || Amount <= 0.0)
    {
        return;
    }
    double& Boost = Boosts.FindOrAdd(UnitId);
    Boost = FMath::Min(Boost + Amount, 10.0);
}

double FAkUGCRpgSpectatorCamera::GetBoost(FName UnitId) const
{
    const double* Found = Boosts.Find(UnitId);
    return Found ? 1.0 + *Found : 1.0;
}

double FAkUGCRpgSpectatorCamera::ScoreFor(const FAkUGCRpgUnitState& Unit, const FAkUGCRpgDocument& Document) const
{
    const FAkUGCRpgUnitDefinition* Definition = Document.Units.FindByPredicate(
        [&Unit](const FAkUGCRpgUnitDefinition& Candidate) { return Candidate.Id == Unit.UnitId; });
    const double Weight = Definition ? FMath::Max(0.0, Definition->ThreatWeight) : 1.0;
    if (Weight <= 0.0)
    {
        // A zero weight means "never worth watching": a document's way of saying a unit is scenery.
        return 0.0;
    }
    // Linear falloff is deliberate: it is monotone, easy to explain in a HUD tooltip, and has no cliff at the edge.
    const double Distance = FVector::Dist(Unit.Location, Anchor);
    const double Falloff = 1.0 / (1.0 + Distance / FalloffRadius);
    return FMath::Max(0.0, Unit.CurrentHealth) * Weight * Falloff * GetBoost(Unit.Id);
}

void FAkUGCRpgSpectatorCamera::SetMode(EAkUGCRpgSpectatorMode InMode)
{
    if (Mode == InMode)
    {
        return;
    }
    Mode = InMode;
    // Looking somewhere else is a retarget, exactly like switching sides.
    Blend = 0.0;
    ++Retargets;
}

void FAkUGCRpgSpectatorCamera::CycleMode()
{
    SetMode(Mode == EAkUGCRpgSpectatorMode::Centroid ? EAkUGCRpgSpectatorMode::FocusUnit
                                                     : EAkUGCRpgSpectatorMode::Centroid);
}

const TCHAR* FAkUGCRpgSpectatorCamera::ModeName(EAkUGCRpgSpectatorMode InMode)
{
    return InMode == EAkUGCRpgSpectatorMode::FocusUnit ? TEXT("聚焦单位") : TEXT("质心");
}

FString FAkUGCRpgSpectatorCamera::Describe() const
{
    if (!bHasTarget)
    {
        return FString::Printf(TEXT("%s · 无可观察单位"), ModeName(Mode));
    }
    if (Mode == EAkUGCRpgSpectatorMode::FocusUnit)
    {
        return FString::Printf(TEXT("%s · %s（强度 %d）"), ModeName(Mode), *FocusUnit.ToString(),
            static_cast<int32>(FMath::RoundToInt(FocusScore)));
    }
    return FString::Printf(TEXT("%s · %d 个单位"), ModeName(Mode), TargetUnits);
}

void FAkUGCRpgSpectatorCamera::Reset()
{
    Follow = EAkUGCRpgSpectatorFollow::All;
    Target = FVector::ZeroVector;
    Focus = FVector::ZeroVector;
    Blend = 1.0;
    bHasTarget = false;
    Retargets = 0;
    TargetUnits = 0;
    Mode = EAkUGCRpgSpectatorMode::Centroid;
    FocusUnit = NAME_None;
    FocusScore = 0.0;
    Boosts.Reset();
    LastHealthShare.Reset();
    LastCombatSequence = 0;
    EventsIngested = 0;
}

void FAkUGCRpgSpectatorCamera::SetFollow(EAkUGCRpgSpectatorFollow InFollow)
{
    if (Follow == InFollow)
    {
        return;
    }
    Follow = InFollow;
    // A switch is a cut unless it is blended: restart the ramp from wherever the camera currently is.
    Blend = 0.0;
    ++Retargets;
}

FVector FAkUGCRpgSpectatorCamera::Tick(double DeltaSeconds, const FAkUGCRpgSnapshot& Snapshot,
    const FAkUGCRpgDocument& Document)
{
    // Boosts fade every tick, and a unit crossing into "near death" earns one exactly once - the crossing is what
    // makes it interesting, not the state, otherwise a unit at 1% health would be boosted forever.
    if (DeltaSeconds > 0.0)
    {
        const double Decay = FMath::Exp(-BoostDecayPerSecond * DeltaSeconds);
        for (auto It = Boosts.CreateIterator(); It; ++It)
        {
            It.Value() *= Decay;
            if (It.Value() < MinBoost)
            {
                It.RemoveCurrent();
            }
        }
    }
    for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
    {
        if (!Unit.bAlive || Unit.MaximumHealth <= KINDA_SMALL_NUMBER)
        {
            continue;
        }
        const double Share = FMath::Clamp(Unit.CurrentHealth / Unit.MaximumHealth, 0.0, 1.0);
        const double* Before = LastHealthShare.Find(Unit.Id);
        if (Share < 0.25 && (!Before || *Before >= 0.25))
        {
            NoteEvent(Unit.Id, 3.0);
        }
        LastHealthShare.Add(Unit.Id, Share);
    }

    // Caster and killer boosts: the simulation publishes ordered events, so "what is new" is a sequence compare. The
    // sequence is monotonic, which means a bounded event ring cannot make this replay an old event as a new one.
    for (const FAkUGCRpgCombatEvent& Event : Snapshot.CombatEvents)
    {
        if (Event.Sequence <= LastCombatSequence)
        {
            continue;
        }
        LastCombatSequence = Event.Sequence;
        ++EventsIngested;
        const double Amount = Event.Type == EAkUGCRpgCombatEventType::Kill ? KillBoost : AbilityCastBoost;
        NoteEvent(Event.Source, Amount);
    }

    FVector Sum = FVector::ZeroVector;
    int32 Count = 0;
    FName BestUnit = NAME_None;
    double BestScore = -1.0;
    FVector BestLocation = FVector::ZeroVector;
    for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
    {
        if (!Unit.bAlive)
        {
            continue;
        }
        const FAkUGCRpgUnitDefinition* Definition = Document.Units.FindByPredicate(
            [&Unit](const FAkUGCRpgUnitDefinition& Candidate) { return Candidate.Id == Unit.UnitId; });
        const EAkUGCRpgFaction Faction = Definition ? Definition->Faction : EAkUGCRpgFaction::Neutral;
        const bool bMatches = Follow == EAkUGCRpgSpectatorFollow::All
            ? true
            : (Follow == EAkUGCRpgSpectatorFollow::Friendly && Faction == EAkUGCRpgFaction::Friendly)
                || (Follow == EAkUGCRpgSpectatorFollow::Hostile && Faction == EAkUGCRpgFaction::Hostile)
                || (Follow == EAkUGCRpgSpectatorFollow::Neutral && Faction == EAkUGCRpgFaction::Neutral);
        if (!bMatches)
        {
            continue;
        }
        Sum += Unit.Location;
        ++Count;
        // Strength is health x the document's threat weight x distance falloff: the document says what matters, the
        // geometry says what is in front of the viewer. Ties break by id so two spectators pick the same unit.
        const double Score = ScoreFor(Unit, Document);
        if (Score > BestScore || (FMath::IsNearlyEqual(Score, BestScore) && Unit.Id.LexicalLess(BestUnit)))
        {
            BestScore = Score;
            BestUnit = Unit.Id;
            BestLocation = Unit.Location;
        }
    }
    FocusScore = Count > 0 ? FMath::Max(0.0, BestScore) : 0.0;
    FocusUnit = Mode == EAkUGCRpgSpectatorMode::FocusUnit && Count > 0 ? BestUnit : NAME_None;
    TargetUnits = Count;
    if (Count == 0)
    {
        // Nothing left to watch: hold the last focus instead of snapping to the origin, which would look like a bug.
        bHasTarget = false;
        return Focus;
    }
    bHasTarget = true;
    Target = Mode == EAkUGCRpgSpectatorMode::FocusUnit
        ? BestLocation
        : Sum / static_cast<double>(Count);
    if (DeltaSeconds > 0.0)
    {
        Blend = FMath::Min(1.0, Blend + DeltaSeconds / SwitchBlendSeconds);
    }
    else
    {
        Blend = FMath::Max(Blend, KINDA_SMALL_NUMBER);
    }
    Focus = FMath::Lerp(Focus, Target, static_cast<double>(Blend));
    return Focus;
}
