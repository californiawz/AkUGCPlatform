#include "Rpg/AkUGCRpgFormation.h"

void FAkUGCRpgFormation::Spread(int32 UnitCount, const FVector& Target, TArray<FVector>& OutPoints, double Spacing)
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
    const int32 Slots = FMath::Min(UnitCount, AkUGCRpgFormationLimits::MaxSlots);
    const double Step = FMath::Max(1.0, Spacing);
    // Columns grow like a square, so the block stays as close to round as a grid can be.
    int32 Columns = 1;
    while (Columns * Columns < Slots)
    {
        ++Columns;
    }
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
        const double OffsetX = (static_cast<double>(Column) - (static_cast<double>(UnitsInRow) - 1.0) * 0.5) * Step;
        const double OffsetY = (static_cast<double>(Row) - (static_cast<double>(Rows) - 1.0) * 0.5) * Step;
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
