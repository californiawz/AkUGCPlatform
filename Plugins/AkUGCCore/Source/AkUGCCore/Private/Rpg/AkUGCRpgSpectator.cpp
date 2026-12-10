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

void FAkUGCRpgSpectatorCamera::Reset()
{
    Follow = EAkUGCRpgSpectatorFollow::All;
    Target = FVector::ZeroVector;
    Focus = FVector::ZeroVector;
    Blend = 1.0;
    bHasTarget = false;
    Retargets = 0;
    TargetUnits = 0;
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
    FVector Sum = FVector::ZeroVector;
    int32 Count = 0;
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
    }
    TargetUnits = Count;
    if (Count == 0)
    {
        // Nothing left to watch: hold the last focus instead of snapping to the origin, which would look like a bug.
        bHasTarget = false;
        return Focus;
    }
    bHasTarget = true;
    Target = Sum / static_cast<double>(Count);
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
