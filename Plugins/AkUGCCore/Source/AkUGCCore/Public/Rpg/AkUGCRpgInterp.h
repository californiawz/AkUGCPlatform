#pragma once

#include "CoreMinimal.h"

namespace AkUGCRpgInterpLimits
{
    /** A queue deeper than this means the guest is behind by seconds; the oldest samples are dropped. */
    inline constexpr int32 MaxSamples = 16;
    /**
     * A gap larger than this in one frame is a teleport, a respawn or a new map - smoothing across it would make a
     * unit visibly slide through walls, so the sample snaps instead.
     */
    inline constexpr double TeleportDistance = 1200.0;
    /** How far behind the newest committed frame the guest draws, in seconds (two frames at the 50 ms cadence). */
    inline constexpr double DefaultDelaySeconds = 0.1;
    /** The delay is allowed to move inside this range when it adapts to a jittery transport. */
    inline constexpr double MinDelaySeconds = 0.05;
    inline constexpr double MaxDelaySeconds = 0.35;
    /** How many arrival intervals the jitter estimate looks at. */
    inline constexpr int32 JitterWindow = 8;
    /** Jitter is multiplied by this before it is added to the delay: one frame of slack is not enough. */
    inline constexpr double JitterSafety = 2.0;
    /** How fast the delay chases its target, in units of the full distance per second. */
    inline constexpr double DelayAdaptRate = 6.0;
    /**
     * A simulation-time jump larger than this between two committed frames means frames were lost: at the 50 ms
     * cadence it is three frames. The unknown stretch is never smoothed over, because the path through it was never
     * observed.
     */
    inline constexpr double GapSeconds = 0.15;
    /** No frame for this long means the stream stopped, not that it wobbled: drawing freezes and says so. */
    inline constexpr double StallSeconds = 0.5;
}

/** What the guest's visual pipeline is currently doing, in the words a bug report needs. */
enum class EAkUGCRpgInterpState : uint8
{
    /** Fewer than two frames: nothing to interpolate between, draw the committed positions. */
    Idle,
    /** Two or more contiguous frames: smooth motion, lagging by the delay. */
    Running,
    /** The newest pair of frames has a hole in it; the unknown stretch is held, not invented. */
    Gapped,
    /** No frame has arrived for StallSeconds: the picture is frozen where it was. */
    Stalled
};

/** Where one unit was in one committed frame. */
struct AKUGCCORE_API FAkUGCRpgInterpSample
{
    FName UnitId;
    FVector Location = FVector::ZeroVector;
};

/** One committed frame's worth of positions. */
struct AKUGCCORE_API FAkUGCRpgInterpTrack
{
    int32 Frame = 0;
    double TimeSeconds = 0.0;
    TArray<FAkUGCRpgInterpSample> Units;
    /**
     * True when this frame is not the immediate successor of the one before it in simulation time: frames were lost
     * in between. Set by the interpolator, never by the caller.
     */
    bool bGapBefore = false;
};

/** How a sample was produced, so a bug report can tell "smooth" from "snapped". */
enum class EAkUGCRpgInterpMode : uint8
{
    /** Nothing to draw from yet: the unit has no sample in the buffered frames. */
    Missing,
    /** Only one frame known, or the unit appeared/disappeared: draw it where that frame put it. */
    Snap,
    /** Between two known positions. */
    Linear,
    /** The two frames disagree too much to be movement: draw the newer one. */
    Teleport
};

/**
 * Guest-side visual smoothing.
 *
 * The room commits commands 20 times a second. Drawing those positions directly is correct and stuttery: the guest
 * sees a unit stand still for three frames and then jump. This class keeps the last two committed frames and answers
 * "where should this unit be drawn at render time T", which is deliberately *behind* the newest frame by
 * DefaultDelaySeconds - that lag is what turns 20 steps into 60 smooth ones.
 *
 * It is pure logic over plain structs and never touches the simulation: the runtime's own state, the frame hashes
 * and the desync check all keep using the committed positions. Rendering is the only consumer.
 */
class AKUGCCORE_API FAkUGCRpgVisualInterpolator
{
public:
    void Reset();

    /** Seconds of lag between the newest committed frame and what is drawn. */
    void SetDelaySeconds(double InDelaySeconds);
    double GetDelaySeconds() const { return DelaySeconds; }
    /**
     * Adaptive delay: watch how evenly the frames actually arrive and grow or shrink the lag to cover the wobble.
     * Off by default (a fixed delay is predictable and easier to reason about); the guest turns it on because a
     * real transport is not a metronome. Growth and shrink are both gradual - a jumping delay would rewind or
     * fast-forward everything on screen.
     */
    void SetAdaptive(bool bEnabled);
    bool IsAdaptive() const { return bAdaptive; }
    /** Mean absolute deviation of the recent arrival intervals, in seconds. */
    double GetArrivalJitter() const { return ArrivalJitter; }
    /** What the jitter says the delay should be, before the clamp and the gradual approach. */
    double GetTargetDelay() const { return TargetDelay; }
    int32 GetJitterSamples() const { return ArrivalDeltas.Num(); }

    /**
     * Records a committed frame. Frames must arrive in release order; a duplicate or an older frame is refused so
     * the buffer can never be reordered into a wrong track.
     */
    bool Push(const FAkUGCRpgInterpTrack& Track, FString* Error = nullptr);
    /**
     * Same, but with the wall-clock instant the frame actually arrived. Arrival times are what jitter is made of;
     * the track's own TimeSeconds is the simulation's timeline and never wobbles.
     */
    bool PushAt(const FAkUGCRpgInterpTrack& Track, double ArrivalWallSeconds, FString* Error = nullptr);
    /** Convenience: push the state of one runtime snapshot at a known frame index. */
    bool PushFrame(int32 Frame, double TimeSeconds, const TArray<FAkUGCRpgInterpSample>& Units, FString* Error = nullptr);

    /**
     * Moves the render clock forward. It never runs past `newest - Delay` (drawing the future would be extrapolation)
     * and never backwards; when it falls behind the older sample it is pulled up to it, which is what happens after
     * a stall or a burst of catch-up frames.
     */
    void Advance(double DeltaSeconds);

    /** Where this unit should be drawn at the current render time. */
    EAkUGCRpgInterpMode Sample(FName UnitId, FVector& OutLocation) const;
    /** Same, for an explicit render time (tests and tools); the render clock is not used. */
    EAkUGCRpgInterpMode SampleAt(FName UnitId, double RenderTime, FVector& OutLocation) const;

    int32 GetBufferedFrames() const { return Tracks.Num(); }
    /** True once two frames are known: below that there is nothing to interpolate between. */
    bool IsRunning() const { return Tracks.Num() >= 2; }
    /** Idle / Running / Gapped / Stalled: what the picture is doing right now. */
    EAkUGCRpgInterpState GetState() const;
    /** How many times a simulation-time hole was detected since the last Reset. */
    int32 GetGapCount() const { return GapCount; }
    /** How many times the stream went quiet long enough to freeze. */
    int32 GetStallCount() const { return StallCount; }
    /** Wall-clock seconds since the last frame arrived. */
    double GetSecondsSinceArrival() const { return SecondsSinceArrival; }
    /** True while the newest pair of frames has a hole in it. */
    bool IsNewestPairGapped() const;
    double GetRenderTime() const { return RenderTime; }
    /** Wall-clock seconds the render clock trails the newest committed frame by. */
    double GetLagSeconds() const;
    int32 GetSnappedSamples() const { return SnappedSamples; }
    int32 GetTeleportSamples() const { return TeleportSamples; }
    int32 GetLinearSamples() const { return LinearSamples; }
    int32 GetNewestFrame() const;

private:
    const FAkUGCRpgInterpSample* Find(const FAkUGCRpgInterpTrack& Track, FName UnitId) const;
    /** Picks the pair that brackets `RenderTime`, or clamps to the ends. */
    void Bracket(double RenderTime, const FAkUGCRpgInterpTrack*& OutOlder,
        const FAkUGCRpgInterpTrack*& OutNewer, double& OutAlpha) const;
    /** Updates the jitter estimate and the target delay from one arrival interval. */
    void NoteArrival(double ArrivalWallSeconds);
    /** Moves DelaySeconds toward TargetDelay; `DeltaSeconds` is the frame time that has actually elapsed. */
    void AdaptDelay(double DeltaSeconds);

    TArray<FAkUGCRpgInterpTrack> Tracks;
    double DelaySeconds = AkUGCRpgInterpLimits::DefaultDelaySeconds;
    double RenderTime = 0.0;
    /** Wall-clock instant of the previous arrival; negative until the first frame lands. */
    double LastArrivalWall = -1.0;
    TArray<double> ArrivalDeltas;
    double ArrivalJitter = 0.0;
    double TargetDelay = AkUGCRpgInterpLimits::DefaultDelaySeconds;
    bool bAdaptive = false;
    /** Wall-clock seconds since the last arrival, accumulated by Advance. */
    double SecondsSinceArrival = 0.0;
    int32 GapCount = 0;
    int32 StallCount = 0;
    mutable int32 SnappedSamples = 0;
    mutable int32 TeleportSamples = 0;
    mutable int32 LinearSamples = 0;
};
