#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgInterp.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgInterpTestsPrivate
{
    FAkUGCRpgInterpTrack Track(int32 Frame, double Time, FName Unit, const FVector& Location)
    {
        FAkUGCRpgInterpTrack Out;
        Out.Frame = Frame;
        Out.TimeSeconds = Time;
        FAkUGCRpgInterpSample Sample;
        Sample.UnitId = Unit;
        Sample.Location = Location;
        Out.Units.Add(Sample);
        return Out;
    }
}

/**
 * Ten steps a second must not look like ten steps a second.
 *
 * The room commits at 20 Hz; a guest that draws those positions directly shows a unit standing still for three
 * frames and then jumping. The interpolator answers "where should it be drawn", lagging the newest frame so the
 * steps land between rendered frames. What matters for correctness is that it never invents motion that did not
 * happen (no extrapolation), never smooths a teleport, and never disturbs the simulation it reads from.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpLinearTest,"AkUGC.Core.Rpg.InterpLinear",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpLinearTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpTestsPrivate;
    const FName Wolf(TEXT("wolf"));
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetDelaySeconds(0.1);
    FString Error;
    if (!TestTrue(TEXT("First frame accepted"),
            Interp.Push(Track(0, 0.0, Wolf, FVector(0, 0, 0)), &Error))
        || !TestTrue(TEXT("Second frame accepted"),
            Interp.Push(Track(1, 0.05, Wolf, FVector(100, 0, 0)), &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("Two frames mean it is running"), Interp.IsRunning());

    FVector At;
    TestEqual(TEXT("The older frame is drawn exactly"), (int32)Interp.SampleAt(Wolf, 0.0, At),
        (int32)EAkUGCRpgInterpMode::Linear);
    TestTrue(TEXT("Older position at the older time"), At.Equals(FVector(0, 0, 0), 0.01));

    Interp.SampleAt(Wolf, 0.025, At);
    TestTrue(TEXT("Half way is drawn half way"), At.Equals(FVector(50, 0, 0), 0.01));

    Interp.SampleAt(Wolf, 0.05, At);
    TestTrue(TEXT("The newer frame is drawn exactly"), At.Equals(FVector(100, 0, 0), 0.01));

    // No extrapolation: asking for a time past the newest frame holds the newest position.
    Interp.SampleAt(Wolf, 5.0, At);
    TestTrue(TEXT("The future is not invented"), At.Equals(FVector(100, 0, 0), 0.01));

    // Monotone between the two known positions: every sample in between must be between them.
    for (int32 Step = 0; Step <= 10; ++Step)
    {
        const double Time = 0.05 * (Step / 10.0);
        Interp.SampleAt(Wolf, Time, At);
        TestTrue(TEXT("Motion is monotone"), At.X >= -0.01 && At.X <= 100.01);
    }
    TestTrue(TEXT("Linear samples were taken"), Interp.GetLinearSamples() > 0);
    return true;
}

/**
 * The render clock has to lag, catch up after a stall, and never run into the future.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpClockTest,"AkUGC.Core.Rpg.InterpClock",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpClockTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpTestsPrivate;
    const FName Hero(TEXT("hero"));
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetDelaySeconds(0.1);
    FString Error;
    Interp.Push(Track(0, 1.0, Hero, FVector(0, 0, 0)), &Error);
    TestTrue(TEXT("A first frame starts the clock at its own time"), FMath::IsNearlyEqual(Interp.GetRenderTime(), 1.0));

    // A real stream: 20 Hz for a quarter of a second, so the buffer is deeper than the delay it wants to keep.
    for (int32 Index = 1; Index <= 4; ++Index)
    {
        Interp.Push(Track(Index, 1.0 + 0.05 * Index, Hero, FVector(10 * Index, 0, 0)), &Error);
    }
    const double Newest = 1.2;
    for (int32 Step = 0; Step < 20; ++Step)
    {
        Interp.Advance(0.02);
    }
    TestTrue(TEXT("The clock never passes newest minus delay"),
        Interp.GetRenderTime() <= Newest - 0.1 + 0.001);
    TestTrue(TEXT("The clock lags the newest frame"), Interp.GetLagSeconds() >= 0.1 - 0.001);

    // A long stall (no frames, lots of delta) must not fly past the drawable instant.
    Interp.Advance(10.0);
    TestTrue(TEXT("A stall cannot fast-forward past the newest frame"),
        Interp.GetRenderTime() <= Newest - 0.1 + 0.001);

    // Dropping back behind the oldest sample pulls the clock up to it instead of drawing before the data.
    Interp.Advance(0.0);
    TestTrue(TEXT("The clock never walks before the oldest sample"), Interp.GetRenderTime() >= 1.0 - 0.001);

    // Out-of-order and duplicate frames are refused, so the buffer cannot be reordered into a wrong track.
    TestFalse(TEXT("An older frame is refused"), Interp.Push(Track(2, 1.1, Hero, FVector(20, 0, 0)), &Error));
    TestFalse(TEXT("A duplicate frame is refused"), Interp.Push(Track(4, 1.2, Hero, FVector(40, 0, 0)), &Error));
    TestEqual(TEXT("Refusals leave the buffer alone"), Interp.GetBufferedFrames(), 5);
    return true;
}

/**
 * Teleports, appearances and disappearances: the three cases where smoothing would be a lie.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpDiscontinuityTest,"AkUGC.Core.Rpg.InterpDiscontinuity",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpDiscontinuityTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpTestsPrivate;
    const FName Wolf(TEXT("wolf"));
    const FName Newcomer(TEXT("newcomer"));
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetDelaySeconds(0.1);
    FString Error;

    FAkUGCRpgInterpTrack First = Track(0, 0.0, Wolf, FVector(0, 0, 0));
    FAkUGCRpgInterpTrack Second = Track(1, 0.05, Wolf, FVector(5000, 0, 0));
    FAkUGCRpgInterpSample Spawn;
    Spawn.UnitId = Newcomer;
    Spawn.Location = FVector(-300, 0, 0);
    Second.Units.Add(Spawn);
    Interp.Push(First, &Error);
    Interp.Push(Second, &Error);

    FVector At;
    const EAkUGCRpgInterpMode Mode = Interp.SampleAt(Wolf, 0.025, At);
    TestEqual(TEXT("A 5000 unit jump is a teleport, not motion"), (int32)Mode,
        (int32)EAkUGCRpgInterpMode::Teleport);
    TestTrue(TEXT("A teleport draws the newer position, never the middle of the world"),
        At.Equals(FVector(5000, 0, 0), 0.01));
    TestEqual(TEXT("The teleport is counted"), Interp.GetTeleportSamples(), 1);

    // A unit that only exists in the newest frame is drawn where it spawned, not faded in from the origin.
    const EAkUGCRpgInterpMode SpawnMode = Interp.SampleAt(Newcomer, 0.025, At);
    TestEqual(TEXT("A new unit snaps"), (int32)SpawnMode, (int32)EAkUGCRpgInterpMode::Snap);
    TestTrue(TEXT("A new unit is drawn at its spawn point"), At.Equals(FVector(-300, 0, 0), 0.01));

    // A unit that vanished keeps its last known position instead of teleporting to the origin.
    FAkUGCRpgInterpTrack Third;
    Third.Frame = 2;
    Third.TimeSeconds = 0.1;
    Interp.Push(Third, &Error);
    const EAkUGCRpgInterpMode GoneMode = Interp.SampleAt(Wolf, 0.09, At);
    TestEqual(TEXT("A vanished unit snaps"), (int32)GoneMode, (int32)EAkUGCRpgInterpMode::Snap);
    TestTrue(TEXT("A vanished unit keeps its last position"), At.Equals(FVector(5000, 0, 0), 0.01));

    // An id that was never in any frame is simply unknown.
    const EAkUGCRpgInterpMode UnknownMode = Interp.SampleAt(FName(TEXT("nobody")), 0.09, At);
    TestEqual(TEXT("An unknown unit is missing"), (int32)UnknownMode, (int32)EAkUGCRpgInterpMode::Missing);

    Interp.Reset();
    TestFalse(TEXT("Reset empties the buffer"), Interp.IsRunning());
    TestEqual(TEXT("Reset drops the counters"), Interp.GetTeleportSamples(), 0);
    return true;
}
#endif
