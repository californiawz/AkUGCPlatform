#include "Rpg/AkUGCRpgInterp.h"
#include "Rpg/AkUGCRpgNet.h"

void FAkUGCRpgVisualInterpolator::Reset()
{
    Tracks.Reset();
    RenderTime = 0.0;
    LastArrivalWall = -1.0;
    SecondsSinceArrival = 0.0;
    GapCount = 0;
    StallCount = 0;
    ArrivalDeltas.Reset();
    ArrivalJitter = 0.0;
    TargetDelay = DelaySeconds;
    SnappedSamples = 0;
    TeleportSamples = 0;
    LinearSamples = 0;
}

void FAkUGCRpgVisualInterpolator::SetAdaptive(bool bEnabled)
{
    bAdaptive = bEnabled;
    if (!bEnabled)
    {
        // Back to a fixed delay: forget the wobble, keep whatever delay the caller last set.
        ArrivalDeltas.Reset();
        ArrivalJitter = 0.0;
        TargetDelay = DelaySeconds;
    }
}

void FAkUGCRpgVisualInterpolator::SetDelaySeconds(double InDelaySeconds)
{
    DelaySeconds = FMath::Max(0.0, InDelaySeconds);
}

bool FAkUGCRpgVisualInterpolator::Push(const FAkUGCRpgInterpTrack& Track, FString* Error)
{
    // No arrival time given: treat the simulation's own timeline as the arrival, which is what the tests and any
    // caller that only cares about interpolation want.
    return PushAt(Track, Track.TimeSeconds, Error);
}

bool FAkUGCRpgVisualInterpolator::PushAt(const FAkUGCRpgInterpTrack& Track, double ArrivalWallSeconds, FString* Error)
{
    if (Tracks.Num() > 0 && Track.Frame <= Tracks.Last().Frame)
    {
        if (Error)
        {
            // Reordered or duplicated frames are ignored rather than folded in: interpolating across a wrong order
            // would draw units sliding backwards, which is far worse than one stutter.
            *Error = FString::Printf(TEXT("interpolation frame %d is not newer than %d"), Track.Frame,
                Tracks.Last().Frame);
        }
        return false;
    }
    // A hole in simulation time means frames were lost in transit. The stretched interval is recorded on the newer
    // frame so nothing downstream can pretend to know the path through it.
    bool bGapped = false;
    if (Tracks.Num() > 0)
    {
        bGapped = Track.TimeSeconds - Tracks.Last().TimeSeconds > AkUGCRpgInterpLimits::GapSeconds;
        if (bGapped)
        {
            ++GapCount;
        }
    }
    NoteArrival(ArrivalWallSeconds);
    SecondsSinceArrival = 0.0;
    FAkUGCRpgInterpTrack Stored = Track;
    Stored.bGapBefore = bGapped;
    Tracks.Add(Stored);
    while (Tracks.Num() > AkUGCRpgInterpLimits::MaxSamples)
    {
        Tracks.RemoveAt(0);
    }
    if (Tracks.Num() == 1)
    {
        // First frame: start the clock where the data is, so the very first draw is exact instead of dragging.
        RenderTime = Tracks[0].TimeSeconds;
    }
    return true;
}

bool FAkUGCRpgVisualInterpolator::PushFrame(int32 Frame, double TimeSeconds,
    const TArray<FAkUGCRpgInterpSample>& Units, FString* Error)
{
    FAkUGCRpgInterpTrack Track;
    Track.Frame = Frame;
    Track.TimeSeconds = TimeSeconds;
    Track.Units = Units;
    return Push(Track, Error);
}

void FAkUGCRpgVisualInterpolator::NoteArrival(double ArrivalWallSeconds)
{
    if (LastArrivalWall >= 0.0)
    {
        const double Delta = ArrivalWallSeconds - LastArrivalWall;
        if (Delta > KINDA_SMALL_NUMBER)
        {
            ArrivalDeltas.Add(Delta);
            while (ArrivalDeltas.Num() > AkUGCRpgInterpLimits::JitterWindow)
            {
                ArrivalDeltas.RemoveAt(0);
            }
        }
    }
    LastArrivalWall = ArrivalWallSeconds;
    if (!bAdaptive || ArrivalDeltas.Num() < 2)
    {
        return;
    }
    // Jitter is the *spread* of the arrival intervals, not how late they are: a transport that is uniformly slow
    // still delivers smooth motion, and inflating the delay for it would trade a stutter for a permanent lag.
    double Mean = 0.0;
    for (const double Delta : ArrivalDeltas)
    {
        Mean += Delta;
    }
    Mean /= ArrivalDeltas.Num();
    double Deviation = 0.0;
    for (const double Delta : ArrivalDeltas)
    {
        Deviation += FMath::Abs(Delta - Mean);
    }
    ArrivalJitter = Deviation / ArrivalDeltas.Num();
    // The nominal cadence is what the committed frames themselves say: 50 ms in a healthy room.
    double Nominal = AkUGCRpgNetLimits::DefaultFrameMilliseconds / 1000.0;
    if (Tracks.Num() >= 2)
    {
        const double Span = Tracks.Last().TimeSeconds - Tracks[Tracks.Num() - 2].TimeSeconds;
        if (Span > KINDA_SMALL_NUMBER)
        {
            Nominal = Span;
        }
    }
    TargetDelay = FMath::Clamp(Nominal + AkUGCRpgInterpLimits::JitterSafety * ArrivalJitter,
        AkUGCRpgInterpLimits::MinDelaySeconds, AkUGCRpgInterpLimits::MaxDelaySeconds);
}

void FAkUGCRpgVisualInterpolator::AdaptDelay(double DeltaSeconds)
{
    if (!bAdaptive)
    {
        return;
    }
    const double Step = FMath::Clamp(DeltaSeconds * AkUGCRpgInterpLimits::DelayAdaptRate, 0.0, 1.0);
    DelaySeconds += (TargetDelay - DelaySeconds) * Step;
    DelaySeconds = FMath::Clamp(DelaySeconds, AkUGCRpgInterpLimits::MinDelaySeconds,
        AkUGCRpgInterpLimits::MaxDelaySeconds);
}

void FAkUGCRpgVisualInterpolator::Advance(double DeltaSeconds)
{
    if (Tracks.Num() == 0)
    {
        return;
    }
    const double Step = FMath::Max(0.0, DeltaSeconds);
    const bool bWasStalled = SecondsSinceArrival > AkUGCRpgInterpLimits::StallSeconds;
    SecondsSinceArrival += Step;
    if (SecondsSinceArrival > AkUGCRpgInterpLimits::StallSeconds)
    {
        if (!bWasStalled)
        {
            ++StallCount;
        }
        // The stream stopped. Freezing is the honest picture: moving the render clock would drag every unit through
        // a stretch nobody described, and extrapolating would be pure invention.
        return;
    }
    AdaptDelay(DeltaSeconds);
    const FAkUGCRpgInterpTrack& Newest = Tracks.Last();
    // Never draw the future: the newest committed frame is the last thing that actually happened.
    const double Target = Newest.TimeSeconds - DelaySeconds;
    if (Tracks.Num() == 1)
    {
        RenderTime = Target;
        return;
    }
    const FAkUGCRpgInterpTrack& Oldest = Tracks[0];
    RenderTime = FMath::Max(RenderTime + FMath::Max(0.0, DeltaSeconds), Oldest.TimeSeconds);
    // A burst of frames can leave the render clock far behind; catching up faster than real time would look like
    // fast-forward, so it is capped at the newest drawable instant and left to catch up at normal speed.
    RenderTime = FMath::Min(RenderTime, Target);
    RenderTime = FMath::Max(RenderTime, Oldest.TimeSeconds);
}

double FAkUGCRpgVisualInterpolator::GetLagSeconds() const
{
    if (Tracks.Num() == 0)
    {
        return 0.0;
    }
    return FMath::Max(0.0, Tracks.Last().TimeSeconds - RenderTime);
}

int32 FAkUGCRpgVisualInterpolator::GetNewestFrame() const
{
    return Tracks.Num() > 0 ? Tracks.Last().Frame : INDEX_NONE;
}

const FAkUGCRpgInterpSample* FAkUGCRpgVisualInterpolator::Find(const FAkUGCRpgInterpTrack& Track, FName UnitId) const
{
    return Track.Units.FindByPredicate([UnitId](const FAkUGCRpgInterpSample& Sample)
    {
        return Sample.UnitId == UnitId;
    });
}

void FAkUGCRpgVisualInterpolator::Bracket(double InRenderTime, const FAkUGCRpgInterpTrack*& OutOlder,
    const FAkUGCRpgInterpTrack*& OutNewer, double& OutAlpha) const
{
    OutOlder = nullptr;
    OutNewer = nullptr;
    OutAlpha = 1.0;
    if (Tracks.Num() == 0)
    {
        return;
    }
    for (int32 Index = 0; Index + 1 < Tracks.Num(); ++Index)
    {
        const FAkUGCRpgInterpTrack& A = Tracks[Index];
        const FAkUGCRpgInterpTrack& B = Tracks[Index + 1];
        if (InRenderTime < B.TimeSeconds)
        {
            if (B.bGapBefore)
            {
                // Frames were lost between A and B: the path through the hole was never observed, so the picture
                // holds A until the render clock reaches B and then steps. Inventing the middle would draw units
                // walking through walls at whatever speed the hole happened to be.
                OutOlder = &A;
                OutNewer = &A;
                OutAlpha = 0.0;
                return;
            }
            OutOlder = &A;
            OutNewer = &B;
            const double Span = B.TimeSeconds - A.TimeSeconds;
            OutAlpha = Span > KINDA_SMALL_NUMBER
                ? FMath::Clamp((InRenderTime - A.TimeSeconds) / Span, 0.0, 1.0)
                : 1.0;
            return;
        }
    }
    // Past the newest frame: hold the newest position instead of extrapolating into a wall.
    OutOlder = &Tracks.Last();
    OutNewer = &Tracks.Last();
    OutAlpha = 1.0;
}

EAkUGCRpgInterpMode FAkUGCRpgVisualInterpolator::Sample(FName UnitId, FVector& OutLocation) const
{
    return SampleAt(UnitId, RenderTime, OutLocation);
}

EAkUGCRpgInterpMode FAkUGCRpgVisualInterpolator::SampleAt(FName UnitId, double InRenderTime,
    FVector& OutLocation) const
{
    const FAkUGCRpgInterpTrack* Older = nullptr;
    const FAkUGCRpgInterpTrack* Newer = nullptr;
    double Alpha = 1.0;
    Bracket(InRenderTime, Older, Newer, Alpha);
    if (!Newer)
    {
        ++SnappedSamples;
        return EAkUGCRpgInterpMode::Missing;
    }
    const FAkUGCRpgInterpSample* NextSample = Find(*Newer, UnitId);
    const FAkUGCRpgInterpSample* PrevSample = Older ? Find(*Older, UnitId) : nullptr;
    if (!NextSample)
    {
        // Gone from the newest frame: keep drawing where it last was known rather than snapping it to the origin.
        if (PrevSample)
        {
            OutLocation = PrevSample->Location;
            ++SnappedSamples;
            return EAkUGCRpgInterpMode::Snap;
        }
        ++SnappedSamples;
        return EAkUGCRpgInterpMode::Missing;
    }
    if (!PrevSample || Older == Newer)
    {
        OutLocation = NextSample->Location;
        ++SnappedSamples;
        return EAkUGCRpgInterpMode::Snap;
    }
    if (FVector::DistSquared2D(PrevSample->Location, NextSample->Location)
        > AkUGCRpgInterpLimits::TeleportDistance * AkUGCRpgInterpLimits::TeleportDistance)
    {
        OutLocation = NextSample->Location;
        ++TeleportSamples;
        return EAkUGCRpgInterpMode::Teleport;
    }
    OutLocation = FMath::Lerp(PrevSample->Location, NextSample->Location, Alpha);
    ++LinearSamples;
    return EAkUGCRpgInterpMode::Linear;
}

bool FAkUGCRpgVisualInterpolator::IsNewestPairGapped() const
{
    return Tracks.Num() >= 2 && Tracks.Last().bGapBefore;
}

EAkUGCRpgInterpState FAkUGCRpgVisualInterpolator::GetState() const
{
    if (Tracks.Num() == 0)
    {
        return EAkUGCRpgInterpState::Idle;
    }
    if (SecondsSinceArrival > AkUGCRpgInterpLimits::StallSeconds)
    {
        return EAkUGCRpgInterpState::Stalled;
    }
    if (Tracks.Num() < 2)
    {
        return EAkUGCRpgInterpState::Idle;
    }
    return IsNewestPairGapped() ? EAkUGCRpgInterpState::Gapped : EAkUGCRpgInterpState::Running;
}
