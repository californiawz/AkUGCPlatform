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

void FAkUGCRpgClickSelect::ResolveRadii(double CameraDistance, double& OutPickRadius, double& OutMaxRadius)
{
    const double Reference = FMath::Max(1.0, AkUGCRpgPickLimits::ReferenceDistance);
    const double Scale = FMath::Clamp(FMath::Max(0.0, CameraDistance) / Reference, AkUGCRpgPickLimits::MinScale,
        AkUGCRpgPickLimits::MaxScale);
    OutPickRadius = AkUGCRpgPickLimits::BasePickRadius * Scale;
    OutMaxRadius = AkUGCRpgPickLimits::BaseMaxRadius * Scale;
}
