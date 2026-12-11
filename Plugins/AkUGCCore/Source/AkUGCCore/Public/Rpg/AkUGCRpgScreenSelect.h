#pragma once

#include "CoreMinimal.h"

/**
 * What a box drawn on screen selects.
 *
 * The rule is shared by the controller (which builds the selection on release) and the HUD (which highlights what the
 * box will take while it is being dragged), because two implementations of "is this unit in the box" would disagree
 * the moment one of them forgot that a unit can project outside the viewport.
 */
struct FAkUGCRpgScreenSelect
{
    /** A projected unit only counts if it is actually drawn: off-screen points must not sneak into a selection. */
    static bool IsOnScreen(const FVector2D& Screen, const FVector2D& Viewport, double Margin = 0.0)
    {
        return Screen.X >= -Margin && Screen.Y >= -Margin
            && Screen.X <= Viewport.X + Margin && Screen.Y <= Viewport.Y + Margin;
    }

    /** Inside the drag rectangle as well as on screen. The rectangle may be dragged in any direction. */
    static bool IsInsideBox(const FVector2D& Screen, const FVector2D& BoxStart, const FVector2D& BoxEnd,
        const FVector2D& Viewport)
    {
        if (!IsOnScreen(Screen, Viewport))
        {
            return false;
        }
        const double MinX = FMath::Min(BoxStart.X, BoxEnd.X);
        const double MaxX = FMath::Max(BoxStart.X, BoxEnd.X);
        const double MinY = FMath::Min(BoxStart.Y, BoxEnd.Y);
        const double MaxY = FMath::Max(BoxStart.Y, BoxEnd.Y);
        return Screen.X >= MinX && Screen.X <= MaxX && Screen.Y >= MinY && Screen.Y <= MaxY;
    }

    /** The drag is only a box select past this many pixels; below it, it is a plain click. */
    static bool IsDrag(const FVector2D& BoxStart, const FVector2D& BoxEnd, double Threshold = 6.0)
    {
        return FVector2D::Distance(BoxStart, BoxEnd) > Threshold;
    }
};
