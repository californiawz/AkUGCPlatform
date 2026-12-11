#include "Rpg/AkUGCRpgScreenSelect.h"

bool FAkUGCRpgScreenSelect::IsGroundOccluded(const FAkUGCRpgDocument& Document, const FVector2D& FromGround,
    const FVector2D& ToGround, double Step)
{
    const double Distance = FVector2D::Distance(FromGround, ToGround);
    const double Walk = FMath::Max(8.0, Step);
    if (Distance <= Walk)
    {
        // Nothing in between by definition: the unit is the first thing on the line.
        return false;
    }
    const FVector2D Direction = (ToGround - FromGround) / Distance;
    // Stop one step short of the unit: whatever stands under its own feet is not blocking the view of it.
    for (double Travelled = Walk; Travelled < Distance - Walk * 0.5; Travelled += Walk)
    {
        const FVector2D Sample = FromGround + Direction * Travelled;
        if (AkUGCRpgIsBlockedAt(Document, FVector(Sample.X, Sample.Y, 0.0)))
        {
            return true;
        }
    }
    return false;
}

FName FAkUGCRpgClickSelect::Resolve(const TArray<FAkUGCRpgSelectCandidate>& Candidates, const FVector2D& Click,
    double PickRadius, double MaxRadius)
{
    // Two passes: what the cursor is actually on first, then the nearest visible body within reach. The first pass is
    // what makes a click on a specific unit feel exact even when another one stands closer to the ray.
    FName Best;
    double BestDistance = TNumericLimits<double>::Max();
    for (const FAkUGCRpgSelectCandidate& Candidate : Candidates)
    {
        if (Candidate.bOccluded) { continue; }
        const double Distance = FVector2D::Distance(Candidate.Screen, Click);
        if (Distance > PickRadius) { continue; }
        if (Distance < BestDistance)
        {
            Best = Candidate.Id;
            BestDistance = Distance;
        }
    }
    if (!Best.IsNone())
    {
        return Best;
    }
    for (const FAkUGCRpgSelectCandidate& Candidate : Candidates)
    {
        if (Candidate.bOccluded) { continue; }
        const double Distance = FVector2D::Distance(Candidate.Screen, Click);
        if (Distance > MaxRadius) { continue; }
        if (Distance < BestDistance)
        {
            Best = Candidate.Id;
            BestDistance = Distance;
        }
    }
    return Best;
}

double FAkUGCRpgClickSelect::PitchScaleFor(double CameraPitchDegrees)
{
    const double Sine = FMath::Sin(FMath::DegreesToRadians(FMath::Clamp(FMath::Abs(CameraPitchDegrees), 0.0, 90.0)));
    return FMath::Clamp(1.0 / FMath::Max(AkUGCRpgPickLimits::MinPitchSine, Sine), 1.0,
        AkUGCRpgPickLimits::MaxPitchScale);
}

void FAkUGCRpgClickSelect::ResolveRadii(double CameraDistance, double CameraPitchDegrees,
    double& OutPickRadius, double& OutMaxRadius)
{
    const double Reference = FMath::Max(1.0, AkUGCRpgPickLimits::ReferenceDistance);
    const double DistanceScale = FMath::Clamp(FMath::Max(0.0, CameraDistance) / Reference,
        AkUGCRpgPickLimits::MinScale, AkUGCRpgPickLimits::MaxScale);
    // Distance and pitch are separate effects and both apply: zoomed out *and* flat is the worst case for aiming.
    const double Scale = DistanceScale * PitchScaleFor(CameraPitchDegrees);
    OutPickRadius = AkUGCRpgPickLimits::BasePickRadius * Scale;
    OutMaxRadius = AkUGCRpgPickLimits::BaseMaxRadius * Scale;
}

void FAkUGCRpgClickSelect::ResolveEllipseRadii(double CameraDistance, double CameraPitchDegrees,
    double& OutLateral, double& OutDepth)
{
    const double Reference = FMath::Max(1.0, AkUGCRpgPickLimits::ReferenceDistance);
    const double DistanceScale = FMath::Clamp(FMath::Max(0.0, CameraDistance) / Reference,
        AkUGCRpgPickLimits::MinScale, AkUGCRpgPickLimits::MaxScale);
    OutLateral = AkUGCRpgPickLimits::BasePickRadius * DistanceScale;
    // Only the depth axis feels the pitch: that is the whole difference from the circle.
    OutDepth = OutLateral * PitchScaleFor(CameraPitchDegrees);
}

FName FAkUGCRpgClickSelect::ResolveEllipse(const TArray<FAkUGCRpgSelectCandidate>& Candidates,
    const FVector2D& Click, double LateralRadius, double DepthRadius, double MaxScale)
{
    const double Lateral = FMath::Max(1.0, LateralRadius);
    const double Depth = FMath::Max(1.0, DepthRadius);
    const auto NormalizedDistance = [Lateral, Depth, &Click](const FAkUGCRpgSelectCandidate& Candidate)
    {
        const double Dx = (Candidate.Screen.X - Click.X) / Lateral;
        const double Dy = (Candidate.Screen.Y - Click.Y) / Depth;
        return FMath::Sqrt(Dx * Dx + Dy * Dy);
    };
    // Two passes, same as the circle: inside the pick ellipse first, then out to the wider reach ellipse.
    FName Best;
    double BestDistance = TNumericLimits<double>::Max();
    for (const FAkUGCRpgSelectCandidate& Candidate : Candidates)
    {
        if (Candidate.bOccluded) { continue; }
        const double Distance = NormalizedDistance(Candidate);
        if (Distance > 1.0) { continue; }
        if (Distance < BestDistance)
        {
            Best = Candidate.Id;
            BestDistance = Distance;
        }
    }
    if (!Best.IsNone())
    {
        return Best;
    }
    const double Reach = FMath::Max(1.0, MaxScale);
    for (const FAkUGCRpgSelectCandidate& Candidate : Candidates)
    {
        if (Candidate.bOccluded) { continue; }
        const double Distance = NormalizedDistance(Candidate);
        if (Distance > Reach) { continue; }
        if (Distance < BestDistance)
        {
            Best = Candidate.Id;
            BestDistance = Distance;
        }
    }
    return Best;
}

FName FAkUGCRpgClickSelect::ResolveEllipseRotated(const TArray<FAkUGCRpgSelectCandidate>& Candidates,
    const FVector2D& Click, double LateralRadius, double DepthRadius, double RollDegrees, double MaxScale)
{
    const double Lateral = FMath::Max(1.0, LateralRadius);
    const double Depth = FMath::Max(1.0, DepthRadius);
    // Rotating the *measurement* by the camera's roll is the same as rotating the pick area the other way: the
    // candidate's offset is expressed in screen axes aligned with the rolled camera.
    const double Radians = FMath::DegreesToRadians(FMath::Fmod(RollDegrees, 360.0));
    const double Cos = FMath::Cos(Radians);
    const double Sin = FMath::Sin(Radians);
    const auto NormalizedDistance = [&](const FAkUGCRpgSelectCandidate& Candidate)
    {
        const double Dx = Candidate.Screen.X - Click.X;
        const double Dy = Candidate.Screen.Y - Click.Y;
        const double AlongLateral = Dx * Cos + Dy * Sin;
        const double AlongDepth = -Dx * Sin + Dy * Cos;
        const double Nx = AlongLateral / Lateral;
        const double Ny = AlongDepth / Depth;
        return FMath::Sqrt(Nx * Nx + Ny * Ny);
    };
    FName Best;
    double BestDistance = TNumericLimits<double>::Max();
    for (const FAkUGCRpgSelectCandidate& Candidate : Candidates)
    {
        if (Candidate.bOccluded) { continue; }
        const double Distance = NormalizedDistance(Candidate);
        if (Distance > 1.0) { continue; }
        if (Distance < BestDistance)
        {
            Best = Candidate.Id;
            BestDistance = Distance;
        }
    }
    if (!Best.IsNone())
    {
        return Best;
    }
    const double Reach = FMath::Max(1.0, MaxScale);
    for (const FAkUGCRpgSelectCandidate& Candidate : Candidates)
    {
        if (Candidate.bOccluded) { continue; }
        const double Distance = NormalizedDistance(Candidate);
        if (Distance > Reach) { continue; }
        if (Distance < BestDistance)
        {
            Best = Candidate.Id;
            BestDistance = Distance;
        }
    }
    return Best;
}
