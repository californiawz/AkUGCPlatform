#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgRuntime.h"

namespace AkUGCRpgSelectionLimits
{
    /** War3 gives every player ten control groups, bound to the number row. */
    inline constexpr int32 GroupSlots = 10;
    /** A selection is a player's hand, not a database: more than this is a box select that missed. */
    inline constexpr int32 MaxSelectedUnits = 64;
}

/**
 * What the player currently has selected, and the ten control groups.
 *
 * This is presentation-side state: it never reaches the simulation, so it is not in the snapshot and not in the hash.
 * It lives in Core anyway because the rules ("recalling a group drops what died", "double-click selects the same type")
 * are exactly the kind of thing that should be testable without an editor running.
 */
class AKUGCCORE_API FAkUGCRpgSelection
{
public:
    void Clear();

    /** Click-select: one unit, becoming the primary. */
    void SelectSingle(FName UnitId);
    /** Box select: many units, the first one going in becomes the primary. */
    void SelectMany(const TArray<FName>& UnitIds);
    /** Double-click on `UnitId`: every living unit that shares its definition. Returns how many were selected. */
    int32 SelectSameType(FName UnitId, const FAkUGCRpgSnapshot& Snapshot);

    bool IsEmpty() const { return Units.Num() == 0; }
    int32 Count() const { return Units.Num(); }
    /** The unit an order goes to: the first one selected. */
    FName GetPrimary() const { return Units.Num() > 0 ? Units[0] : NAME_None; }
    bool IsSelected(FName UnitId) const { return Units.Contains(UnitId); }
    const TArray<FName>& GetUnits() const { return Units; }

    /** Stores the current selection into a group slot; an empty selection empties the slot. */
    bool AssignGroup(int32 Slot);
    bool AssignGroup(int32 Slot, const TArray<FName>& UnitIds);
    /**
     * Selects what is left of a group after the match took its casualties away.
     *
     * A war3 group is a list of units, not of positions: recalling a group whose hero died selects the survivors (and
     * nothing at all when none are left), which is why the snapshot is needed here.
     */
    int32 RecallGroup(int32 Slot, const FAkUGCRpgSnapshot& Snapshot, TArray<FName>* OutMissing = nullptr);
    const TArray<FName>& GetGroup(int32 Slot) const;
    int32 GetGroupCount(int32 Slot) const;
    /** Dead or vanished units drop out of the stored groups; called before the HUD reads the counts. */
    void PruneGroups(const FAkUGCRpgSnapshot& Snapshot);

private:
    static bool IsValidSlot(int32 Slot) { return Slot >= 0 && Slot < AkUGCRpgSelectionLimits::GroupSlots; }

    TArray<FName> Units;
    TArray<FName> Groups[AkUGCRpgSelectionLimits::GroupSlots];
};
