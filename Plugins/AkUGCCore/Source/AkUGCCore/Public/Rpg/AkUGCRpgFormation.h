#pragma once

#include "CoreMinimal.h"

namespace AkUGCRpgFormationLimits
{
    /** Tightest a formation is ever packed: below this units stand inside each other whatever the rules say. */
    inline constexpr double MinSpacing = 60.0;
    /** Widest a single step grows to, so one archer does not spread a squad across the map. */
    inline constexpr double MaxSpacing = 400.0;
    /** Default radius a formation may occupy when nothing better is known about the map. */
    inline constexpr double DefaultRadius = 480.0;
    /** Smallest step after shrinking to fit: any tighter and the block stops being a layout. */
    inline constexpr double MinShrunkSpacing = 20.0;
    /** Hard stop on how many slots are laid out; matches the per-command unit cap. */
    inline constexpr int32 MaxSlots = 64;
}

/**
 * Lays a group order out around one point.
 *
 * Every peer runs this on the same unit list in the same order, so the layout is part of the simulation rather than of
 * whoever clicked: no random jitter, no dependence on the selection UI.
 *
 * The step is not a constant: it comes from what the units are (a big body and a long range both need room) and it
 * shrinks when the ground around the target is smaller than the block would be, so a group ordered into a corner
 * crowds together instead of half of it landing outside the map.
 */
struct AKUGCCORE_API FAkUGCRpgFormation
{
    /** One step's worth of room for a unit: body first, then the range it needs to be useful in. */
    static double SpacingFor(double BodyRadius, double AttackRange);

    /**
     * Deterministic destination per unit, in the order given.
     *
     * `Step` is the distance between neighbouring slots before shrinking; `AvailableRadius` is how far the block may
     * reach from `Target`. Falls back to `Target` past the slot cap.
     */
    static void Spread(int32 UnitCount, const FVector& Target, double Step, double AvailableRadius,
        TArray<FVector>& OutPoints);

    /** Convenience for a group with no area limit: uniform spacing, no shrinking. */
    static void Spread(int32 UnitCount, const FVector& Target, TArray<FVector>& OutPoints,
        double Spacing = AkUGCRpgFormationLimits::MinSpacing);

    /** How far a run of `UnitCount` slots at `Step` would reach from its centre, before any shrinking. */
    static double RequiredRadius(int32 UnitCount, double Step);
};
