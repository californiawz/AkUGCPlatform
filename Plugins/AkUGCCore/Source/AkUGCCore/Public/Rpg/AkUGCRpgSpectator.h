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

/** How a spectator's camera decides what to look at. */
enum class EAkUGCRpgSpectatorMode : uint8
{
    /** The centre of mass of the followed side: good for reading a battle line. */
    Centroid,
    /** One unit: good for following a hero through a fight. */
    FocusUnit
};

/**
 * Where a spectator's camera should look.
 *
 * Following a side means looking at its centre of mass, not at a fixed point: as the fight moves, the view moves with
 * it. The blend after a switch is part of the contract - snapping to a new side reads as a cut, and a camera that
 * cuts is a camera nobody trusts during a fight. The player controller still smooths the result again; this class
 * only decides *what* it should look at and how far along the switch it is.
 */
class AKUGCCORE_API FAkUGCRpgSpectatorCamera
{
public:
    /** Seconds of blend after the followed side changes. */
    static constexpr double SwitchBlendSeconds = 0.8;

    void Reset();
    /** Changes the followed side; the blend restarts only when the side actually changes. */
    void SetFollow(EAkUGCRpgSpectatorFollow InFollow);
    /** Centroid or single-unit; switching restarts the blend for the same reason a side switch does. */
    void SetMode(EAkUGCRpgSpectatorMode InMode);
    void CycleMode();
    EAkUGCRpgSpectatorMode GetMode() const { return Mode; }
    static const TCHAR* ModeName(EAkUGCRpgSpectatorMode InMode);
    /** The unit being followed in FocusUnit mode; None in centroid mode or when nothing is alive. */
    FName GetFocusUnit() const { return FocusUnit; }
    /** Why that unit: the score it won with, 0 when no unit is followed. */
    double GetFocusScore() const { return FocusScore; }
    /**
     * Where distance falloff is measured from - normally the camera target the spectators are already looking at.
     * Further units score lower, so a fight in front of the viewer wins over an equally strong one across the map.
     */
    void SetFocusAnchor(const FVector& InAnchor) { Anchor = InAnchor; }
    const FVector& GetFocusAnchor() const { return Anchor; }
    /** Health x threat weight x distance falloff; exposed so a panel can explain the choice. */
    double ScoreFor(const FAkUGCRpgUnitState& Unit, const FAkUGCRpgDocument& Document) const;
    /** Radius at which the distance falloff halves. */
    static constexpr double FalloffRadius = 2000.0;
    /**
     * Temporary extra weight for one unit: a big cast, a near-death moment or a kill makes a unit the thing to watch
     * for a few seconds, then it fades. `Amount` is added to a multiplier, so 2.0 more than triples the score.
     */
    void NoteEvent(FName UnitId, double Amount);
    /** Current boost multiplier on top of the static weight; 1.0 means no boost. */
    double GetBoost(FName UnitId) const;
    int32 GetBoostedUnits() const { return Boosts.Num(); }
    /** Boosts applied per event type: a kill is a bigger moment than a cast. */
    static constexpr double AbilityCastBoost = 2.0;
    static constexpr double KillBoost = 3.0;
    /** How fast a boost fades, in e-folds per second. */
    static constexpr double BoostDecayPerSecond = 0.5;
    /** Boosts below this are dropped so the map does not grow without bound. */
    static constexpr double MinBoost = 0.01;
    /** One line for the HUD and the probe: mode, unit and score, or the centroid reading. */
    FString Describe() const;
    EAkUGCRpgSpectatorFollow GetFollow() const { return Follow; }

    /**
     * Advances one frame: `DeltaSeconds` of blend, and the centroid of the followed side's living units. Returns the
     * point the camera should aim at.
     */
    FVector Tick(double DeltaSeconds, const FAkUGCRpgSnapshot& Snapshot, const FAkUGCRpgDocument& Document);

    /** True once there is something alive to look at in the followed side. */
    bool HasTarget() const { return bHasTarget; }
    const FVector& GetTarget() const { return Target; }
    const FVector& GetFocus() const { return Focus; }
    double GetBlend() const { return Blend; }
    int32 GetRetargets() const { return Retargets; }
    /** How many simulation events have been turned into boosts so far. */
    int32 GetEventsIngested() const { return EventsIngested; }
    /** Living units of the followed side, i.e. how many things the camera is averaging over. */
    int32 GetTargetUnits() const { return TargetUnits; }

private:
    EAkUGCRpgSpectatorFollow Follow = EAkUGCRpgSpectatorFollow::All;
    FVector Target = FVector::ZeroVector;
    FVector Focus = FVector::ZeroVector;
    double Blend = 1.0;
    bool bHasTarget = false;
    int32 Retargets = 0;
    int32 TargetUnits = 0;
    EAkUGCRpgSpectatorMode Mode = EAkUGCRpgSpectatorMode::Centroid;
    FName FocusUnit;
    double FocusScore = 0.0;
    FVector Anchor = FVector::ZeroVector;
    /** Unit id -> extra weight, decaying every tick. */
    TMap<FName, double> Boosts;
    /** Highest combat-event sequence already turned into a boost. */
    int32 LastCombatSequence = 0;
    int32 EventsIngested = 0;
    /** Health share per unit last tick, so a unit crossing into "near death" can be noticed exactly once. */
    TMap<FName, double> LastHealthShare;
};
