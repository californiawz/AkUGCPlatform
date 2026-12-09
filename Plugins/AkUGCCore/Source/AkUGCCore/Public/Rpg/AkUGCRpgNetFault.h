#pragma once

#include "CoreMinimal.h"

namespace AkUGCRpgNetFaultLimits
{
    /** Sanity ceiling for the switches: "drop 150%" is a typo, not a scenario. */
    inline constexpr double MaxPercent = 100.0;
    /** Extra latency a single frame may be given, and the jitter around it. */
    inline constexpr double MaxDelaySeconds = 2.0;
    inline constexpr double MaxJitterSeconds = 1.0;
    /** A stall longer than this would stop being a stall test and start being a wedged process. */
    inline constexpr double MaxStallSeconds = 5.0;
}

/** What the injector says to do with one frame of the visual feed. */
enum class EAkUGCRpgNetFaultDecision : uint8
{
    /** Hand it over now. */
    Emit,
    /** Never hand it over: the picture loses a frame that the simulation still had. */
    Drop,
    /** Hand it over later, at DeliverAt (wall clock). */
    Hold
};

struct AKUGCCORE_API FAkUGCRpgNetFaultResult
{
    EAkUGCRpgNetFaultDecision Decision = EAkUGCRpgNetFaultDecision::Emit;
    /** Wall-clock instant to deliver at; equals the caller's "now" for Emit. */
    double DeliverAt = 0.0;
};

/**
 * Picture-path fault injection.
 *
 * The lockstep transport deliberately has no retransmission: a committed frame that never arrives ends the room, so
 * it would be dishonest to test packet loss by actually forgetting frames. What *can* be broken without touching
 * correctness is the visual feed - the samples the interpolator draws from - and that is exactly where the gap and
 * stall handling lives. Dropping a sample makes the picture skip a frame, stalling the feed makes it freeze, and
 * delaying samples makes them arrive late and unevenly, which is what the adaptive delay is supposed to survive.
 *
 * Everything here is deterministic given the seed, so a failing run can be replayed exactly.
 */
class AKUGCCORE_API FAkUGCRpgNetFaultInjector
{
public:
    /** `DropPercent` 0..100, `DelaySeconds` and `JitterSeconds` in seconds, `Seed` fixes the random sequence. */
    void Configure(double InDropPercent, double InDelaySeconds, double InJitterSeconds, int32 Seed);
    /** Turns everything off and clears the counters. */
    void Reset();
    bool IsEnabled() const { return bEnabled; }

    /**
     * Arms one stall: starting at the next call, every frame is held until `DurationSeconds` has passed, then the
     * backlog is released at once. One shot by design - a repeating stall would test the harness, not the code.
     */
    void ArmStall(double NowSeconds, double DurationSeconds);
    bool IsStalling(double NowSeconds) const { return bStallArmed && NowSeconds < StallEndSeconds; }
    bool HasStalled() const { return bStallFired; }

    /** Decides what happens to one frame that arrived at `NowSeconds`. */
    FAkUGCRpgNetFaultResult Decide(double NowSeconds);

    double GetDropPercent() const { return DropPercent; }
    double GetDelaySeconds() const { return DelaySeconds; }
    double GetJitterSeconds() const { return Jitter; }
    int32 GetSeen() const { return Seen; }
    int32 GetDropped() const { return Dropped; }
    int32 GetHeld() const { return Held; }
    int32 GetDelayed() const { return Delayed; }

private:
    bool bEnabled = false;
    double DropPercent = 0.0;
    double DelaySeconds = 0.0;
    double Jitter = 0.0;
    FRandomStream Random;
    bool bStallArmed = false;
    bool bStallFired = false;
    double StallEndSeconds = 0.0;
    int32 Seen = 0;
    int32 Dropped = 0;
    int32 Held = 0;
    int32 Delayed = 0;
};
