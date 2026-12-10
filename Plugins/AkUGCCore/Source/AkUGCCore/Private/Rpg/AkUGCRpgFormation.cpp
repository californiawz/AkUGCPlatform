#include "Rpg/AkUGCRpgFormation.h"

namespace
{
    /** Columns grow like a square, so the block stays as close to round as a grid can be. */
    int32 ColumnsFor(int32 Slots)
    {
        int32 Columns = 1;
        while (Columns * Columns < Slots)
        {
            ++Columns;
        }
        return Columns;
    }
}

double FAkUGCRpgFormation::SpacingFor(double BodyRadius, double AttackRange)
{
    const double Body = FMath::Max(0.0, BodyRadius);
    const double Range = FMath::Max(0.0, AttackRange);
    // Two bodies wide plus a slice of the range: melee packs tight, archers keep their distance, big units claim room.
    return FMath::Clamp(Body * 2.0 + Range * 0.15, AkUGCRpgFormationLimits::MinSpacing,
        AkUGCRpgFormationLimits::MaxSpacing);
}

double FAkUGCRpgFormation::RequiredRadius(int32 UnitCount, double Step)
{
    if (UnitCount <= 1)
    {
        return 0.0;
    }
    const int32 Slots = FMath::Min(UnitCount, AkUGCRpgFormationLimits::MaxSlots);
    const int32 Columns = ColumnsFor(Slots);
    const int32 Rows = (Slots + Columns - 1) / Columns;
    const double HalfWidth = (static_cast<double>(Columns) - 1.0) * 0.5 * Step;
    const double HalfHeight = (static_cast<double>(Rows) - 1.0) * 0.5 * Step;
    // Radial, not per-axis: a corner slot is the farthest thing from the centre, and that is what has to fit.
    return FMath::Sqrt(HalfWidth * HalfWidth + HalfHeight * HalfHeight);
}

void FAkUGCRpgFormation::Spread(int32 UnitCount, const FVector& Target, double Step, double AvailableRadius,
    TArray<FVector>& OutPoints)
{
    OutPoints.Reset();
    if (UnitCount <= 0)
    {
        return;
    }
    // One unit walks to the point itself: a formation of one is not a ring of one.
    if (UnitCount == 1)
    {
        OutPoints.Add(Target);
        return;
    }
    // Crowded ground: shrink the step until the block fits the space the caller says is there.
    double Fitted = FMath::Max(AkUGCRpgFormationLimits::MinShrunkSpacing, Step);
    const double Required = RequiredRadius(UnitCount, Fitted);
    if (AvailableRadius > 0.0 && Required > AvailableRadius)
    {
        Fitted = FMath::Max(AkUGCRpgFormationLimits::MinShrunkSpacing, Fitted * (AvailableRadius / Required));
    }

    const int32 Slots = FMath::Min(UnitCount, AkUGCRpgFormationLimits::MaxSlots);
    const int32 Columns = ColumnsFor(Slots);
    const int32 Rows = (Slots + Columns - 1) / Columns;
    for (int32 Index = 0; Index < UnitCount; ++Index)
    {
        if (Index >= Slots)
        {
            // Beyond the cap the unit still gets a legal destination, just not a slot of its own.
            OutPoints.Add(Target);
            continue;
        }
        const int32 Column = Index % Columns;
        const int32 Row = Index / Columns;
        // Centre the block on the target; the last, short row is centred on its own so it does not hang left.
        const int32 UnitsInRow = FMath::Min(Columns, Slots - Row * Columns);
        const double OffsetX = (static_cast<double>(Column) - (static_cast<double>(UnitsInRow) - 1.0) * 0.5) * Fitted;
        const double OffsetY = (static_cast<double>(Row) - (static_cast<double>(Rows) - 1.0) * 0.5) * Fitted;
        OutPoints.Add(FVector(Target.X + OffsetX, Target.Y + OffsetY, Target.Z));
    }
    // A ragged last row (3 units in a 2x2 grid, say) leaves the block off-centre; shifting by its own centroid keeps
    // the promise "the group ends up around the point you clicked" for every count, not just square ones.
    FVector Sum = FVector::ZeroVector;
    for (const FVector& Point : OutPoints) { Sum += Point; }
    const FVector Centroid = Sum / static_cast<double>(OutPoints.Num());
    const FVector Correction(Target.X - Centroid.X, Target.Y - Centroid.Y, 0.0);
    for (FVector& Point : OutPoints) { Point += Correction; }
}

void FAkUGCRpgFormation::Spread(int32 UnitCount, const FVector& Target, TArray<FVector>& OutPoints, double Spacing)
{
    Spread(UnitCount, Target, FMath::Max(AkUGCRpgFormationLimits::MinShrunkSpacing, Spacing), 0.0, OutPoints);
}
