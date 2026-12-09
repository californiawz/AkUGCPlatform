#include "Rpg/AkUGCRpgInterp.h"

void FAkUGCRpgVisualInterpolator::Reset()
{
    Tracks.Reset();
    RenderTime = 0.0;
    SnappedSamples = 0;
    TeleportSamples = 0;
    LinearSamples = 0;
}

void FAkUGCRpgVisualInterpolator::SetDelaySeconds(double InDelaySeconds)
{
    DelaySeconds = FMath::Max(0.0, InDelaySeconds);
}

bool FAkUGCRpgVisualInterpolator::Push(const FAkUGCRpgInterpTrack& Track, FString* Error)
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
    Tracks.Add(Track);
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

void FAkUGCRpgVisualInterpolator::Advance(double DeltaSeconds)
{
    if (Tracks.Num() == 0)
    {
        return;
    }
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
