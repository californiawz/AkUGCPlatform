#pragma once

#include "CoreMinimal.h"

/**
 * Which animation clips a skeletal unit plays for its three visible states.
 *
 * The mapping lives in Core because it is a rule about our content, not about rendering: it can be unit tested without an
 * engine world, and a map author can see exactly which asset plays when. Paths are full object paths so a missing asset
 * fails loudly at load time instead of silently animating nothing.
 */
struct AKUGCCORE_API FAkUGCRpgAnimationSet
{
    FString Idle;
    FString Walk;
    FString Attack;

    bool IsValid() const { return !Idle.IsEmpty() || !Walk.IsEmpty() || !Attack.IsEmpty(); }

    /**
     * Resolves the clip set for a skeletal mesh model path.
     *
     * Matching is by model folder so a document only has to name the mesh: `/Game/WoWAuthorized/Creatures/Gnoll/...`
     * gets the gnoll clips. Unknown models return false and the unit keeps its bind pose rather than playing something
     * that belongs to a different creature.
     */
    static bool ResolveForModel(const FString& ModelPath, FAkUGCRpgAnimationSet& OutSet);

    /** The clip that should be playing right now; falls back from walk to idle when a set has no walk clip. */
    const FString& ClipFor(bool bMoving) const;
};
