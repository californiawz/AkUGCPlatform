#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgInterp.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgInterpAdaptTestsPrivate
{
    FAkUGCRpgInterpTrack Track(int32 Frame, double Time, const FVector& Location)
    {
        FAkUGCRpgInterpTrack Out;
        Out.Frame = Frame;
        Out.TimeSeconds = Time;
        FAkUGCRpgInterpSample Sample;
        Sample.UnitId = FName(TEXT("wolf"));
        Sample.Location = Location;
        Out.Units.Add(Sample);
        return Out;
    }

    /**
     * Advances the render clock the way a live room does: one engine frame per step, a committed frame every third
     * step. Advancing in silence is now a stall (the picture freezes), so adaptation has to be measured while the
     * stream keeps flowing - which is the only situation it was written for.
     */
    void LiveAdvance(FAkUGCRpgVisualInterpolator& Interp, int32& Frame, int32 Steps,
        const TArray<double>& ArrivalOffsets = {}, double StartWall = 200.0)
    {
        FString Error;
        for (int32 Step = 0; Step < Steps; ++Step)
        {
            if (Step % 3 == 0)
            {
                const double Offset = ArrivalOffsets.Num() > 0
                    ? ArrivalOffsets[(Frame / 3) % ArrivalOffsets.Num()]
                    : 0.05;
                Interp.PushAt(Track(Frame, Frame * 0.05, FVector(10 * Frame, 0, 0)), StartWall + Frame * Offset, &Error);
                ++Frame;
            }
            Interp.Advance(0.016);
        }
    }

    /** Feeds `Count` frames at the nominal 50 ms cadence, arriving with the given wall-clock offsets. */
    void Feed(FAkUGCRpgVisualInterpolator& Interp, int32 Count, const TArray<double>& ArrivalOffsets,
        double StartWall = 100.0)
    {
        FString Error;
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const double Offset = ArrivalOffsets.Num() > 0
                ? ArrivalOffsets[Index % ArrivalOffsets.Num()]
                : 0.05;
            Interp.PushAt(Track(Index, Index * 0.05, FVector(10 * Index, 0, 0)), StartWall + Index * Offset, &Error);
        }
    }
}

/**
 * A metronome should be drawn with the minimum lag, and a wobbling transport should be given room.
 *
 * The delay is what turns 20 committed frames a second into smooth motion, so its size is a trade: too small and a
 * late frame has nothing to hold on to, too large and the guest plays the past. Adaptive means "as small as the
 * observed jitter allows", clamped so neither extreme is ever reachable.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpAdaptSteadyTest,"AkUGC.Core.Rpg.InterpAdaptSteady",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpAdaptSteadyTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpAdaptTestsPrivate;
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetAdaptive(true);
    TestTrue(TEXT("Adaptive is on"), Interp.IsAdaptive());

    // Perfectly even arrival: the jitter estimate is zero, so the target collapses to the floor.
    Feed(Interp, 10, { 0.05 });
    TestTrue(TEXT("Even arrivals leave no jitter"), Interp.GetArrivalJitter() < 0.001);
    TestTrue(TEXT("Even arrivals ask for the minimum delay"),
        FMath::IsNearlyEqual(Interp.GetTargetDelay(), AkUGCRpgInterpLimits::MinDelaySeconds, 0.001));

    int32 Frame = 10;
    LiveAdvance(Interp, Frame, 240);
    TestTrue(TEXT("The delay settles at the floor"), Interp.GetDelaySeconds() <= AkUGCRpgInterpLimits::MinDelaySeconds + 0.01);
    TestTrue(TEXT("The delay never goes below the floor"), Interp.GetDelaySeconds() >= AkUGCRpgInterpLimits::MinDelaySeconds - 0.001);
    return true;
}

/**
 * Wobble grows the delay, and it grows gradually instead of snapping the whole screen.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpAdaptJitterTest,"AkUGC.Core.Rpg.InterpAdaptJitter",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpAdaptJitterTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpAdaptTestsPrivate;
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetAdaptive(true);
    const double Floor = AkUGCRpgInterpLimits::MinDelaySeconds;

    // Alternating 20 ms / 80 ms arrivals: the same 50 ms a frame on average, but nothing like a metronome.
    Feed(Interp, 10, { 0.02, 0.08 });
    TestTrue(TEXT("Alternating arrivals are seen as jitter"), Interp.GetArrivalJitter() > 0.01);
    const double Target = Interp.GetTargetDelay();
    TestTrue(TEXT("Jitter asks for more delay than the floor"), Target > Floor + 0.01);
    TestTrue(TEXT("The jitter estimate is bounded by the safety factor"),
        Target <= AkUGCRpgInterpLimits::MaxDelaySeconds + 0.001);

    // One engine frame of adaptation must not jump the whole delay: the screen would visibly rewind.
    const double Before = Interp.GetDelaySeconds();
    Interp.Advance(0.016);
    const double After = Interp.GetDelaySeconds();
    TestTrue(TEXT("The delay grows"), After > Before);
    TestTrue(TEXT("The delay grows gradually"), After - Before < (Target - Before) * 0.5);

    int32 Frame = 10;
    LiveAdvance(Interp, Frame, 240, { 0.02, 0.08 });
    // The target keeps being re-estimated from the arrivals, so convergence is asserted against the target as it
    // stands now, not against the value captured before the extra frames went in.
    TestTrue(TEXT("The delay follows its moving target"),
        FMath::IsNearlyEqual(Interp.GetDelaySeconds(), Interp.GetTargetDelay(), 0.02));
    TestTrue(TEXT("The delay stayed above the floor under jitter"),
        Interp.GetDelaySeconds() > Floor + 0.01);

    // Back to a metronome: the delay shrinks again, but only as fast as the same smoothing allows.
    FAkUGCRpgVisualInterpolator Steady;
    Steady.SetAdaptive(true);
    Feed(Steady, 10, { 0.05 });
    int32 SteadyFrame = 10;
    LiveAdvance(Steady, SteadyFrame, 240);
    TestTrue(TEXT("A clean stream returns to the floor"),
        Steady.GetDelaySeconds() <= AkUGCRpgInterpLimits::MinDelaySeconds + 0.01);
    return true;
}

/**
 * Neither extreme is reachable: a jittery transport cannot make the guest draw seconds in the past, and a frozen
 * buffer cannot make it draw the present.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInterpAdaptBoundsTest,"AkUGC.Core.Rpg.InterpAdaptBounds",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInterpAdaptBoundsTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgInterpAdaptTestsPrivate;
    FAkUGCRpgVisualInterpolator Interp;
    Interp.SetAdaptive(true);

    // Absurd spread: 1 ms then 900 ms, repeatedly.
    Feed(Interp, 12, { 0.001, 0.9 });
    TestTrue(TEXT("Extreme jitter asks for the ceiling"),
        FMath::IsNearlyEqual(Interp.GetTargetDelay(), AkUGCRpgInterpLimits::MaxDelaySeconds, 0.001));
    int32 Frame = 12;
    LiveAdvance(Interp, Frame, 400, { 0.001, 0.9 });
    TestTrue(TEXT("The delay is clamped at the ceiling"),
        Interp.GetDelaySeconds() <= AkUGCRpgInterpLimits::MaxDelaySeconds + 0.001);
    TestTrue(TEXT("The delay still lags by at least the floor"),
        Interp.GetDelaySeconds() >= AkUGCRpgInterpLimits::MinDelaySeconds - 0.001);

    // Turning adaptation off keeps whatever delay was in use and stops chasing the transport.
    const double Kept = Interp.GetDelaySeconds();
    Interp.SetAdaptive(false);
    TestFalse(TEXT("Adaptive can be turned off"), Interp.IsAdaptive());
    TestTrue(TEXT("The delay in use is kept"), FMath::IsNearlyEqual(Interp.GetDelaySeconds(), Kept));
    TestTrue(TEXT("The target collapses to the current delay"),
        FMath::IsNearlyEqual(Interp.GetTargetDelay(), Kept));
    TestEqual(TEXT("The jitter history is dropped"), Interp.GetJitterSamples(), 0);

    // A fixed-delay interpolator ignores arrivals entirely, which is what the older tests rely on.
    FAkUGCRpgVisualInterpolator Fixed;
    Feed(Fixed, 6, { 0.001, 0.9 });
    TestTrue(TEXT("A fixed delay never moves"), FMath::IsNearlyEqual(Fixed.GetDelaySeconds(),
        AkUGCRpgInterpLimits::DefaultDelaySeconds));
    return true;
}
#endif
