#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"

/** Which side a spectator is looking at; `All` is the neutral overview. */
enum class EAkUGCRpgSpectatorFollow : uint8
{
    All,
    Friendly,
    Hostile,
    Neutral
};

/** Everything a spectator panel shows, computed once per refresh from the snapshot. */
struct AKUGCCORE_API FAkUGCRpgSpectatorSummary
{
    /** Frame the host last committed, or INDEX_NONE when the panel is not looking at a running match. */
    int32 Frame = INDEX_NONE;
    int32 FriendlyAlive = 0;
    int32 FriendlyTotal = 0;
    int32 HostileAlive = 0;
    int32 HostileTotal = 0;
    int32 NeutralAlive = 0;
    int32 NeutralTotal = 0;
    /** How many units the followed side has left, and how many it started with. */
    int32 FocusAlive = 0;
    int32 FocusTotal = 0;
    EAkUGCRpgSpectatorFollow Follow = EAkUGCRpgSpectatorFollow::All;
    /** Lowest health share on the followed side, 0..1; 1 when that side has nothing left to look at. */
    double FocusLowestHealth = 1.0;
    FString FocusName;
};

/**
 * Spectator panel math.
 *
 * A spectator sees the same snapshot the players do, but it owns no seat: it cannot act, so the only thing it can be
 * given is a reading of the match. Counting is kept here - pure, testable, no Slate, no JSON - so the panel is a
 * rendering of one struct and the numbers cannot drift between the HUD and a probe log.
 */
class AKUGCCORE_API FAkUGCRpgSpectatorPanel
{
public:
    /** Cycles All -> Friendly -> Hostile -> Neutral -> All; the panel's one control. */
    static EAkUGCRpgSpectatorFollow NextFollow(EAkUGCRpgSpectatorFollow Current);
    static const TCHAR* FollowName(EAkUGCRpgSpectatorFollow Follow);

    /**
     * Counts the snapshot; `Frame` is whatever the net layer knows (the panel does not invent it). The document is
     * needed because a unit's side lives in its definition, not in its runtime state.
     */
    static FAkUGCRpgSpectatorSummary Build(const FAkUGCRpgSnapshot& Snapshot, const FAkUGCRpgDocument& Document,
        int32 Frame, EAkUGCRpgSpectatorFollow Follow);

    /** "第 120 帧 · 友方 3/4 · 敌方 2 · 中立 1 · 跟随：友方（最低血量 42%）" */
    static FString Describe(const FAkUGCRpgSpectatorSummary& Summary);
};
