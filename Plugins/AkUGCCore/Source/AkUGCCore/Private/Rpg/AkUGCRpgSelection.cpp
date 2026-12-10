#include "Rpg/AkUGCRpgSelection.h"

namespace
{
    /** Adds a unit once, in order, and never past the cap: a selection is a hand, not a database. */
    void AddUnique(TArray<FName>& Units, FName UnitId)
    {
        if (UnitId.IsNone() || Units.Contains(UnitId) || Units.Num() >= AkUGCRpgSelectionLimits::MaxSelectedUnits)
        {
            return;
        }
        Units.Add(UnitId);
    }

    const FAkUGCRpgUnitState* FindUnit(const FAkUGCRpgSnapshot& Snapshot, FName UnitId)
    {
        return Snapshot.Units.FindByPredicate([UnitId](const FAkUGCRpgUnitState& U) { return U.Id == UnitId; });
    }
}

void FAkUGCRpgSelection::Clear()
{
    Units.Reset();
}

void FAkUGCRpgSelection::SelectSingle(FName UnitId)
{
    Units.Reset();
    AddUnique(Units, UnitId);
}

void FAkUGCRpgSelection::SelectMany(const TArray<FName>& UnitIds)
{
    Units.Reset();
    for (const FName& UnitId : UnitIds)
    {
        AddUnique(Units, UnitId);
    }
}

int32 FAkUGCRpgSelection::SelectSameType(FName UnitId, const FAkUGCRpgSnapshot& Snapshot)
{
    const FAkUGCRpgUnitState* Anchor = FindUnit(Snapshot, UnitId);
    if (!Anchor)
    {
        SelectSingle(UnitId);
        return Count();
    }
    TArray<FName> Same;
    for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
    {
        if (Unit.bAlive && Unit.UnitId == Anchor->UnitId)
        {
            Same.Add(Unit.Id);
        }
    }
    SelectMany(Same);
    return Count();
}

bool FAkUGCRpgSelection::AssignGroup(int32 Slot)
{
    return AssignGroup(Slot, Units);
}

bool FAkUGCRpgSelection::AssignGroup(int32 Slot, const TArray<FName>& UnitIds)
{
    if (!IsValidSlot(Slot))
    {
        return false;
    }
    Groups[Slot].Reset();
    for (const FName& UnitId : UnitIds)
    {
        // Groups keep the same unique, ordered, bounded rule as the live selection.
        AddUnique(Groups[Slot], UnitId);
    }
    return true;
}

int32 FAkUGCRpgSelection::RecallGroup(int32 Slot, const FAkUGCRpgSnapshot& Snapshot, TArray<FName>* OutMissing)
{
    if (!IsValidSlot(Slot))
    {
        return 0;
    }
    if (OutMissing)
    {
        OutMissing->Reset();
    }
    TArray<FName> Survivors;
    for (const FName& UnitId : Groups[Slot])
    {
        const FAkUGCRpgUnitState* Unit = FindUnit(Snapshot, UnitId);
        if (Unit && Unit->bAlive)
        {
            Survivors.Add(UnitId);
        }
        else if (OutMissing)
        {
            OutMissing->Add(UnitId);
        }
    }
    // The group itself follows the match: what died is gone, and recalling twice does not resurrect anything.
    Groups[Slot] = Survivors;
    SelectMany(Survivors);
    return Count();
}

const TArray<FName>& FAkUGCRpgSelection::GetGroup(int32 Slot) const
{
    static const TArray<FName> Empty;
    return IsValidSlot(Slot) ? Groups[Slot] : Empty;
}

int32 FAkUGCRpgSelection::GetGroupCount(int32 Slot) const
{
    return GetGroup(Slot).Num();
}

void FAkUGCRpgSelection::PruneGroups(const FAkUGCRpgSnapshot& Snapshot)
{
    for (TArray<FName>& Group : Groups)
    {
        Group.RemoveAll([&Snapshot](const FName& UnitId)
        {
            const FAkUGCRpgUnitState* Unit = FindUnit(Snapshot, UnitId);
            return !Unit || !Unit->bAlive;
        });
    }
    // The live selection prunes itself the same way, so the HUD never shows a corpse as selected.
    Units.RemoveAll([&Snapshot](const FName& UnitId)
    {
        const FAkUGCRpgUnitState* Unit = FindUnit(Snapshot, UnitId);
        return !Unit || !Unit->bAlive;
    });
}
