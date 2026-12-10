#pragma once

#include "CoreMinimal.h"

namespace AkUGCRpgFormationLimits
{
    /** Distance between two neighbouring units of one order. Small enough to read as a formation, wide enough to walk. */
    inline constexpr double Spacing = 120.0;
    /** Hard stop on how many slots are laid out; matches the per-command unit cap. */
    inline constexpr int32 MaxSlots = 64;
}

/**
 * Lays a group order out around one point.
 *
 * Every peer runs this on the same unit list in the same order, so the layout is part of the simulation rather than of
 * whoever clicked: no random jitter, no dependence on the selection UI. The result is a centred grid - one unit gets
 * the point itself, more get a block around it - which is enough to stop a group from standing inside itself.
 */
struct AKUGCCORE_API FAkUGCRpgFormation
{
    /** Deterministic destination per unit, in the order given. Falls back to `Target` past the slot cap. */
    static void Spread(int32 UnitCount, const FVector& Target, TArray<FVector>& OutPoints,
        double Spacing = AkUGCRpgFormationLimits::Spacing);
};
