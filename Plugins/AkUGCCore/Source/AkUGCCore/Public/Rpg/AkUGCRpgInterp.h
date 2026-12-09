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
}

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
     * Records a committed frame. Frames must arrive in release order; a duplicate or an older frame is refused so
     * the buffer can never be reordered into a wrong track.
     */
    bool Push(const FAkUGCRpgInterpTrack& Track, FString* Error = nullptr);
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

    TArray<FAkUGCRpgInterpTrack> Tracks;
    double DelaySeconds = AkUGCRpgInterpLimits::DefaultDelaySeconds;
    double RenderTime = 0.0;
    mutable int32 SnappedSamples = 0;
    mutable int32 TeleportSamples = 0;
    mutable int32 LinearSamples = 0;
};
