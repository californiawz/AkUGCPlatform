#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgDocument.h"

namespace AkUGCRpgPickLimits
{
    /** Where the radii below are defined: a unit of this size on screen at the reference camera distance. */
    inline constexpr double BasePickRadius = 80.0;
    inline constexpr double BaseMaxRadius = 220.0;
    /** Camera distance the base radii are calibrated at (the overview camera's default). */
    inline constexpr double ReferenceDistance = 5600.0;
    /** Zooming out must not turn a click into "select whatever is on screen". */
    inline constexpr double MaxScale = 2.5;
    /** Zooming in must not make a click miss a unit the player is clearly pointing at. */
    inline constexpr double MinScale = 0.6;
    /**
     * Pitch correction bounds. A flat view foreshortens the ground, so the same world distance covers more pixels;
     * the factor is 1/sin(pitch) clamped, and a very flat camera is not allowed to turn a click into a sweep.
     */
    inline constexpr double MaxPitchScale = 3.0;
    /** sin() floor, so a camera looking along the ground cannot divide by zero. */
    inline constexpr double MinPitchSine = 0.25;
}

/**
 * What a box drawn on screen selects.
 *
 * The rule is shared by the controller (which builds the selection on release) and the HUD (which highlights what the
 * box will take while it is being dragged), because two implementations of "is this unit in the box" would disagree
 * the moment one of them forgot that a unit can project outside the viewport.
 */
struct AKUGCCORE_API FAkUGCRpgScreenSelect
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

    /**
     * Rotates a screen point around a pivot by the camera's roll.
     *
     * The HUD draws in screen axes while the pick ellipse rotates with the camera; using this for the elements that
     * belong to a unit keeps both on the same axes, so what looks inside the box is what gets selected.
     */
    static FVector2D RotateAround(const FVector2D& Point, const FVector2D& Pivot, double RollDegrees)
    {
        const double Radians = FMath::DegreesToRadians(FMath::Fmod(RollDegrees, 360.0));
        const double Cos = FMath::Cos(Radians);
        const double Sin = FMath::Sin(Radians);
        const double Dx = Point.X - Pivot.X;
        const double Dy = Point.Y - Pivot.Y;
        return FVector2D(Pivot.X + Dx * Cos - Dy * Sin, Pivot.Y + Dx * Sin + Dy * Cos);
    }

    /** The drag is only a box select past this many pixels; below it, it is a plain click. */
    static bool IsDrag(const FVector2D& BoxStart, const FVector2D& BoxEnd, double Threshold = 6.0)
    {
        return FVector2D::Distance(BoxStart, BoxEnd) > Threshold;
    }

    /**
     * Whether a blocking terrain patch or doodad stands between the viewer and the unit.
     *
     * In a top-down RTS the camera looks down, so "hidden" means hidden on the ground plane: the line from what the
     * player is looking at to the unit is walked at a fixed step and the first blocking cell wins. This is an
     * approximation - it ignores how tall the obstacle is - but it is the same approximation the player makes when a
     * unit disappears behind a rock, and it is cheap enough to run for every unit while a box is being dragged.
     */
    static bool IsGroundOccluded(const FAkUGCRpgDocument& Document, const FVector2D& FromGround,
        const FVector2D& ToGround, double Step = 40.0);
};

/** One thing a click could select: where it is on screen, and whether the player can actually see it. */
struct AKUGCCORE_API FAkUGCRpgSelectCandidate
{
    FName Id;
    FVector2D Screen = FVector2D::ZeroVector;
    /** True when something blocks the line from the camera focus to this unit. */
    bool bOccluded = false;
};

/**
 * Camera distance band for the developer `RpgCamera` command.
 *
 * The command exists so a screenshot (or an author framing a shot) can say "put the camera at 900" instead of scrolling
 * a wheel twenty times. It is clamped: a distance outside this band either clips into the ground or turns the units
 * into pixels, and neither is a useful frame.
 */
struct AKUGCCORE_API FAkUGCRpgDevCamera
{
    inline static constexpr double MinDistance = 500.0;
    inline static constexpr double MaxDistance = 9000.0;

    static double ClampDistance(double Distance)
    {
        if (!FMath::IsFinite(Distance))
        {
            return 5600.0;
        }
        return FMath::Clamp(Distance, MinDistance, MaxDistance);
    }
};

/**
 * Camera roll for the debug/feel switch (L in game).
 *
 * Roll changes nothing in the simulation; it exists so the pick ellipse and the HUD rotation can be seen at work. The
 * rule is still worth pinning in one place: off means exactly 0, on means a known angle, and manual adjustment can
 * never leave the band - a camera rolled past 45 degrees is unreadable, not just unusual.
 */
struct AKUGCCORE_API FAkUGCRpgCameraRoll
{
    inline static constexpr double DefaultDegrees = 15.0;
    inline static constexpr double LimitDegrees = 45.0;

    static double Clamp(double RollDegrees)
    {
        return FMath::Clamp(RollDegrees, -LimitDegrees, LimitDegrees);
    }

    /** Toggling off always returns to exactly 0, whatever the manual adjustment had reached. */
    static double Toggled(double CurrentRoll, bool& bInOutEnabled)
    {
        bInOutEnabled = !bInOutEnabled;
        return bInOutEnabled ? DefaultDegrees : 0.0;
    }

    /**
     * Manual adjustment implies "on" and stays inside the band.
     *
     * A zero-degree step changes nothing and does not switch the roll on: a key press that moves nothing should not
     * tilt the camera either.
     */
    static double Adjusted(double CurrentRoll, double DeltaDegrees, bool& bInOutEnabled)
    {
        if (FMath::IsNearlyZero(DeltaDegrees))
        {
            return CurrentRoll;
        }
        bInOutEnabled = true;
        return Clamp(CurrentRoll + DeltaDegrees);
    }

    /** Degrees per pixel of horizontal drag: 300 px spans the whole band, which is a comfortable sweep. */
    inline static constexpr double DegreesPerPixel = 0.15;

    /**
     * Continuous adjustment from a horizontal mouse drag.
     *
     * A zero-pixel drag changes nothing and does not switch the roll on: merely pressing the button in the middle of
     * the screen must not tilt the camera. Any real drag implies "on" and stays inside the band.
     */
    static double Dragged(double CurrentRoll, double DeltaXPixels, bool& bInOutEnabled)
    {
        if (FMath::IsNearlyZero(DeltaXPixels))
        {
            return CurrentRoll;
        }
        bInOutEnabled = true;
        return Clamp(CurrentRoll + DeltaXPixels * DegreesPerPixel);
    }
};

/** What a middle-button drag means right now. */
enum class EAkUGCRpgMiddleDrag : uint8
{
    /** Horizontal drag sweeps the camera roll, vertical drag pans. */
    Roll,
    /** Shift is held: both axes pan, so the horizontal pan that the roll took over is still reachable. */
    Pan
};

/**
 * The middle-button drag mapping, in one place.
 *
 * Splitting it out of the controller means the rule can be stated and tested - "hold Shift to pan" is a promise the
 * HUD makes to the player, and a promise is worth pinning down rather than being buried in a Tick.
 */
struct AKUGCCORE_API FAkUGCRpgMiddleDrag
{
    /** World units per pixel of vertical drag at the reference distance. */
    inline static constexpr double BasePanUnitsPerPixel = 6.0;
    /** Sensitivity bounds: zoomed out the same pixel covers more world, zoomed in it covers less - but not without end. */
    inline static constexpr double MinSensitivity = 0.35;
    inline static constexpr double MaxSensitivity = 3.0;

    static EAkUGCRpgMiddleDrag ModeFor(bool bShiftDown)
    {
        return bShiftDown ? EAkUGCRpgMiddleDrag::Pan : EAkUGCRpgMiddleDrag::Roll;
    }

    /**
     * How much a dragged pixel is worth at this camera distance.
     *
     * Dragging is a gesture in screen space, so the same hand movement should move the same *fraction of the view*,
     * not the same number of world units: zoomed out a pixel is worth more, zoomed in it is worth less. The result is
     * clamped at both ends so a click cannot fling the camera across the map and a close-up still responds.
     */
    static double SensitivityFor(double CameraDistance)
    {
        const double Reference = FMath::Max(1.0, AkUGCRpgPickLimits::ReferenceDistance);
        return FMath::Clamp(FMath::Max(0.0, CameraDistance) / Reference, MinSensitivity, MaxSensitivity);
    }

    /** Degrees a horizontal drag contributes in roll mode; pan mode never rolls. */
    static double RollDegrees(EAkUGCRpgMiddleDrag Mode, double DeltaXPixels, double Sensitivity = 1.0)
    {
        return Mode == EAkUGCRpgMiddleDrag::Roll
            ? DeltaXPixels * FAkUGCRpgCameraRoll::DegreesPerPixel * FMath::Max(0.0, Sensitivity)
            : 0.0;
    }

    /** World units a vertical drag pans in pan mode (or in the vertical half of roll mode). */
    static double PanUnits(double DeltaPixels, double Sensitivity = 1.0)
    {
        return DeltaPixels * BasePanUnitsPerPixel * FMath::Max(0.0, Sensitivity);
    }
};



struct AKUGCCORE_API FAkUGCRpgClickSelect
{
    /**
     * Pick radii for the current camera distance.
     *
     * Zoomed out, every unit covers fewer pixels, so a fixed 80 px would demand pixel-perfect aiming; zoomed in, the
     * same 80 px would grab the neighbour. The ratio is therefore proportional to the view distance and clamped at
     * both ends, so the feel stays "point at the thing you want" at every zoom level.
     */
    /**
     * The same radii, corrected for how flat the camera is looking.
     *
     * A top-down camera (pitch -90°) sees the ground undistorted, so the distance ratio is the whole story. A camera
     * tilted towards the horizon squashes the ground plane along the view direction, so the same world distance spans
     * more screen pixels - that is why aiming at a unit gets harder the flatter the view is, and why the radii grow
     * with 1/sin(|pitch|).
     */
    static void ResolveRadii(double CameraDistance, double CameraPitchDegrees, double& OutPickRadius,
        double& OutMaxRadius);
    /** Top-down default: no pitch correction. */
    static void ResolveRadii(double CameraDistance, double& OutPickRadius, double& OutMaxRadius)
    {
        ResolveRadii(CameraDistance, -90.0, OutPickRadius, OutMaxRadius);
    }
    /** How much the current pitch stretches a ground distance on screen (1 at top-down, larger when flatter). */
    static double PitchScaleFor(double CameraPitchDegrees);

    /**
     * The pick area as an ellipse: lateral radius from the zoom alone, depth radius stretched by the pitch.
     *
     * With no camera roll the ground's near/far axis always projects onto screen Y, so the flat-view stretch belongs
     * to the vertical axis only. Keeping it there is what stops a flat camera from grabbing a neighbour standing to
     * the side of the unit the player actually pointed at.
     */
    static void ResolveEllipseRadii(double CameraDistance, double CameraPitchDegrees, double& OutLateral,
        double& OutDepth);

    /**
     * What a single click on the world selects.
     *
     * A click on a body the player cannot see selects nothing: the point of drawing units behind walls as hidden is
     * that they are not there for the hand either. Among what *is* visible, the nearest to the cursor wins; ties keep
     * the order the caller supplied, which is the snapshot order and therefore the same on every peer.
     */
    static FName Resolve(const TArray<FAkUGCRpgSelectCandidate>& Candidates, const FVector2D& Click,
        double PickRadius = 80.0, double MaxRadius = 220.0);

    /**
     * The same selection, with an elliptical pick area: `Lateral` across the screen and `Depth` along it.
     *
     * A candidate's "distance" here is how far it sits inside the ellipse (0 at the centre, 1 on the edge), so the
     * nearest visible body is the one the player is actually closest to, not the one nearest in raw pixels.
     */
    static FName ResolveEllipse(const TArray<FAkUGCRpgSelectCandidate>& Candidates, const FVector2D& Click,
        double LateralRadius, double DepthRadius, double MaxScale = 2.75);

    /**
     * The same ellipse, rotated with the camera.
     *
     * The axes drawn above assume the camera has no roll, so the ground's depth axis lands on screen Y. A rolled camera
     * tilts that axis, and an unrotated pick area would then accept a unit diagonally above the cursor while rejecting
     * one diagonally below it. Rotating the measurement by the camera's roll keeps the pick area aligned with what the
     * player sees, whatever the camera does.
     */
    static FName ResolveEllipseRotated(const TArray<FAkUGCRpgSelectCandidate>& Candidates, const FVector2D& Click,
        double LateralRadius, double DepthRadius, double RollDegrees, double MaxScale = 2.75);
};
