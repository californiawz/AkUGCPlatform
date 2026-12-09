#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgInterp.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgInterpGapTestsPrivate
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
 * A hole in the frame stream is not a slower walk.
 *
 * When frames are lost the simulation still moved, but the path it took was never observed. Smoothing across the
 * hole would draw units gliding through whatever happens to be in the middle; the honest picture holds the last
 * known position until the render clock reaches the next frame and then steps. This test pins that: no lerp inside
 * a gap, a step at its edge, and the gap counted so a report can tell it apart from ordinary motion.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpGapTest,"AkUGC.Core.Rpg.InterpGap",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpGapTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpGapTestsPrivate;
    const FName Wolf(TEXT("wolf"));
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetDelaySeconds(0.1);
    TestEqual(TEXT("An empty interpolator is idle"), (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Idle);

    FString Error;
    Interp.Push(Track(0, 0.0, Wolf, FVector(0, 0, 0)), &Error);
    Interp.Push(Track(1, 0.05, Wolf, FVector(10, 0, 0)), &Error);
    TestEqual(TEXT("Two contiguous frames run"), (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Running);
    TestEqual(TEXT("No hole yet"), Interp.GetGapCount(), 0);

    // Frames 2..6 never arrived: the next one is 0.45 s later in simulation time.
    Interp.Push(Track(7, 0.5, Wolf, FVector(1000, 0, 0)), &Error);
    TestEqual(TEXT("A 450 ms jump is detected as a hole"), Interp.GetGapCount(), 1);
    TestTrue(TEXT("The newest pair is flagged as gapped"), Interp.IsNewestPairGapped());
    TestEqual(TEXT("The state says gapped"), (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Gapped);

    // Inside the hole: hold the last known position. Not the middle, and certainly not an extrapolation.
    FVector At;
    const EAkUGCRpgInterpMode Held = Interp.SampleAt(Wolf, 0.2, At);
    TestTrue(TEXT("The held position is the last known one"), At.Equals(FVector(10, 0, 0), 0.01));
    TestEqual(TEXT("Holding is a snap, not linear motion"), (int32)Held, (int32)EAkUGCRpgInterpMode::Snap);

    // Past the hole's end: the newer frame, exactly.
    Interp.SampleAt(Wolf, 0.5, At);
    TestTrue(TEXT("The far side of the hole is drawn exactly"), At.Equals(FVector(1000, 0, 0), 0.01));

    // A gap is not a teleport: the two frames really are far apart, but the reason is the missing frames in between.
    TestEqual(TEXT("A hole is classified as a hole, not a teleport"), Interp.GetGapCount(), 1);

    // Contiguous frames after the hole run again.
    Interp.Push(Track(8, 0.55, Wolf, FVector(1010, 0, 0)), &Error);
    TestFalse(TEXT("The hole is behind us"), Interp.IsNewestPairGapped());
    TestEqual(TEXT("The state is running again"), (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Running);
    Interp.SampleAt(Wolf, 0.525, At);
    TestTrue(TEXT("Motion is smooth again"), At.Equals(FVector(1005, 0, 0), 0.01));
    return true;
}

/**
 * A silent stream must freeze the picture instead of dragging it forward.
 *
 * Frames arriving late is jitter; frames not arriving at all is a stall. While stalled the render clock stops, so
 * nothing moves, and the state says so. When the stream comes back the clock is pulled into the new window rather
 * than replaying the silence at speed.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpStallTest,"AkUGC.Core.Rpg.InterpStall",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpStallTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpGapTestsPrivate;
    const FName Wolf(TEXT("wolf"));
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetDelaySeconds(0.1);
    FString Error;
    Interp.Push(Track(0, 0.0, Wolf, FVector(0, 0, 0)), &Error);
    Interp.Push(Track(1, 0.05, Wolf, FVector(10, 0, 0)), &Error);
    for (int32 Step = 0; Step < 3; ++Step)
    {
        Interp.Advance(0.016);
    }
    TestEqual(TEXT("Healthy stream reports running"), (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Running);
    TestTrue(TEXT("Arrival clock is counting"), Interp.GetSecondsSinceArrival() > 0.0);

    // Half a second of silence: the threshold is reached and the stall is counted once.
    for (int32 Step = 0; Step < 40; ++Step)
    {
        Interp.Advance(0.016);
    }
    TestEqual(TEXT("A silent stream stalls"), (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Stalled);
    TestEqual(TEXT("The stall is counted once"), Interp.GetStallCount(), 1);
    const double Frozen = Interp.GetRenderTime();
    for (int32 Step = 0; Step < 20; ++Step)
    {
        Interp.Advance(0.016);
    }
    TestTrue(TEXT("The render clock is frozen while stalled"),
        FMath::IsNearlyEqual(Interp.GetRenderTime(), Frozen, 0.0001));
    TestEqual(TEXT("Staying stalled does not count again"), Interp.GetStallCount(), 1);

    // The stream returns: state clears, and the clock is clamped into the new window instead of replaying silence.
    Interp.Push(Track(2, 0.1, Wolf, FVector(20, 0, 0)), &Error);
    TestTrue(TEXT("An arrival resets the silence clock"), Interp.GetSecondsSinceArrival() < 0.001);
    TestEqual(TEXT("The state returns to running"), (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Running);
    Interp.Advance(0.016);
    TestTrue(TEXT("The clock sits inside the buffered window"),
        Interp.GetRenderTime() >= -0.001 && Interp.GetRenderTime() <= 0.1 - 0.1 + 0.001);
    return true;
}

/**
 * Losing frames and losing the connection are different failures and must not be reported as each other.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpGapVsStallTest,"AkUGC.Core.Rpg.InterpGapVsStall",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpGapVsStallTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpGapTestsPrivate;
    const FName Wolf(TEXT("wolf"));
    FAkUGCRpgVisualInterpolator Interp;
    FString Error;
    Interp.Push(Track(0, 0.0, Wolf, FVector(0, 0, 0)), &Error);
    Interp.Push(Track(1, 0.05, Wolf, FVector(10, 0, 0)), &Error);

    // Missing frames while the connection is alive: the arrival intervals stay normal.
    for (int32 Index = 2; Index <= 5; ++Index)
    {
        Interp.PushAt(Track(Index, 0.05 * Index, Wolf, FVector(10 * Index, 0, 0)), 100.0 + 0.05 * Index, &Error);
    }
    Interp.PushAt(Track(9, 0.45, Wolf, FVector(90, 0, 0)), 100.0 + 0.25, &Error);
    TestEqual(TEXT("A hole with healthy arrivals"), Interp.GetGapCount(), 1);
    TestEqual(TEXT("...is not a stall"), Interp.GetStallCount(), 0);
    for (int32 Step = 0; Step < 5; ++Step)
    {
        Interp.Advance(0.016);
    }
    TestEqual(TEXT("Still not stalled while frames keep coming"),
        (int32)Interp.GetState(), (int32)EAkUGCRpgInterpState::Gapped);

    // Reverse case: frames keep their cadence in simulation time (no hole) but stop arriving.
    FAkUGCRpgVisualInterpolator Silent;
    Silent.PushAt(Track(0, 0.0, Wolf, FVector(0, 0, 0)), 200.0, &Error);
    Silent.PushAt(Track(1, 0.05, Wolf, FVector(10, 0, 0)), 200.05, &Error);
    for (int32 Step = 0; Step < 40; ++Step)
    {
        Silent.Advance(0.016);
    }
    TestEqual(TEXT("A silent stream stalls"), (int32)Silent.GetState(), (int32)EAkUGCRpgInterpState::Stalled);
    TestEqual(TEXT("...without inventing a hole"), Silent.GetGapCount(), 0);
    return true;
}
#endif
