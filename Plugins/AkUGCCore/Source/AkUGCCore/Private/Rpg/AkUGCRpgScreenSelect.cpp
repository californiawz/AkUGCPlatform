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
