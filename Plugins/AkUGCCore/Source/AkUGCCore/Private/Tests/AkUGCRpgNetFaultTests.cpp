#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgNetFault.h"

#if WITH_DEV_AUTOMATION_TESTS
/**
 * A fault injector that cannot be reproduced is a flaky test generator.
 *
 * Dropping frames should hit roughly the configured share, the same seed should hit exactly the same frames, and a
 * stall should hold everything for its window and then get out of the way. Those three properties are what make a
 * "the picture froze for 0.75 s" acceptance run meaningful instead of lucky.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgNetFaultDropTest,"AkUGC.Core.Rpg.NetFaultDrop",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgNetFaultDropTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgNetFaultInjector Injector;
    TestFalse(TEXT("An unconfigured injector is off"), Injector.IsEnabled());
    for (int32 Index = 0; Index < 10; ++Index)
    {
        TestEqual(TEXT("Off means everything is emitted"),
            (int32)Injector.Decide(Index * 0.05).Decision, (int32)EAkUGCRpgNetFaultDecision::Emit);
    }
    TestEqual(TEXT("Off counts nothing"), Injector.GetDropped(), 0);

    Injector.Configure(30.0, 0.0, 0.0, 1234);
    TestTrue(TEXT("Configured injector is on"), Injector.IsEnabled());
    int32 Dropped = 0;
    const int32 Samples = 1000;
    for (int32 Index = 0; Index < Samples; ++Index)
    {
        if (Injector.Decide(Index * 0.05).Decision == EAkUGCRpgNetFaultDecision::Drop)
        {
            ++Dropped;
        }
    }
    TestEqual(TEXT("Every sample is seen"), Injector.GetSeen(), Samples);
    TestEqual(TEXT("The counter agrees with the decisions"), Injector.GetDropped(), Dropped);
    const double Rate = 100.0 * Dropped / Samples;
    TestTrue(TEXT("A 30% drop rate lands near 30%"), Rate > 22.0 && Rate < 38.0);

    // Same seed, same frames: this is what makes a failing run replayable.
    FAkUGCRpgNetFaultInjector First;
    FAkUGCRpgNetFaultInjector Second;
    First.Configure(30.0, 0.0, 0.0, 1234);
    Second.Configure(30.0, 0.0, 0.0, 1234);
    int32 Mismatches = 0;
    for (int32 Index = 0; Index < 200; ++Index)
    {
        const double Now = Index * 0.05;
        if (First.Decide(Now).Decision != Second.Decide(Now).Decision)
        {
            ++Mismatches;
        }
    }
    TestEqual(TEXT("The same seed drops the same frames"), Mismatches, 0);

    Injector.Configure(150.0, 0.0, 0.0, 7);
    TestEqual(TEXT("An absurd percentage is clamped, not obeyed"), Injector.GetDropPercent(), 100.0);
    return true;
}

/**
 * Delay and jitter must be bounded and must never reorder the feed.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgNetFaultDelayTest,"AkUGC.Core.Rpg.NetFaultDelay",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgNetFaultDelayTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgNetFaultInjector Injector;
    Injector.Configure(0.0, 0.12, 0.0, 99);
    const FAkUGCRpgNetFaultResult Result = Injector.Decide(10.0);
    TestEqual(TEXT("A delay holds the frame"), (int32)Result.Decision, (int32)EAkUGCRpgNetFaultDecision::Hold);
    TestTrue(TEXT("The frame is due one delay later"), FMath::IsNearlyEqual(Result.DeliverAt, 10.12, 0.0001));

    // Jitter stays inside its band and never becomes a negative delay.
    Injector.Configure(0.0, 0.05, 0.04, 4242);
    double Minimum = 1.0e9;
    double Maximum = -1.0e9;
    for (int32 Index = 0; Index < 500; ++Index)
    {
        const FAkUGCRpgNetFaultResult Sample = Injector.Decide(100.0);
        const double Extra = Sample.DeliverAt - 100.0;
        Minimum = FMath::Min(Minimum, Extra);
        Maximum = FMath::Max(Maximum, Extra);
        TestTrue(TEXT("A delayed frame is never due in the past"), Extra >= 0.0);
    }
    TestTrue(TEXT("Jitter moves the delay around"), Maximum - Minimum > 0.01);
    TestTrue(TEXT("The delay stays within delay plus jitter"), Maximum <= 0.05 + 0.04 + 0.0001);

    // Delay without jitter is a constant offset: the feed keeps its order.
    Injector.Configure(0.0, 0.08, 0.0, 5);
    double Previous = -1.0;
    bool bOrdered = true;
    for (int32 Index = 0; Index < 50; ++Index)
    {
        const double Due = Injector.Decide(Index * 0.05).DeliverAt;
        if (Previous >= 0.0 && Due < Previous)
        {
            bOrdered = false;
        }
        Previous = Due;
    }
    TestTrue(TEXT("A fixed delay preserves order"), bOrdered);
    return true;
}

/**
 * One stall, then out of the way: the picture freezes and recovers.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgNetFaultStallTest,"AkUGC.Core.Rpg.NetFaultStall",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgNetFaultStallTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgNetFaultInjector Injector;
    Injector.Configure(0.0, 0.0, 0.0, 1);
    Injector.ArmStall(20.0, 0.75);
    TestTrue(TEXT("The stall is armed"), Injector.IsStalling(20.0));
    TestTrue(TEXT("...and its window is honoured"), Injector.IsStalling(20.74));
    TestFalse(TEXT("...and ends"), Injector.IsStalling(20.76));

    int32 Held = 0;
    double LastDue = 0.0;
    for (double Now = 20.0; Now < 20.7; Now += 0.05)
    {
        const FAkUGCRpgNetFaultResult Result = Injector.Decide(Now);
        TestEqual(TEXT("Everything inside the window is held"),
            (int32)Result.Decision, (int32)EAkUGCRpgNetFaultDecision::Hold);
        LastDue = Result.DeliverAt;
        ++Held;
    }
    TestTrue(TEXT("The whole backlog is due at the end of the window"), FMath::IsNearlyEqual(LastDue, 20.75, 0.0001));
    TestEqual(TEXT("Held frames are counted"), Injector.GetHeld(), Held);
    TestTrue(TEXT("The stall fired"), Injector.HasStalled());

    // After the window the injector gets out of the way - a second stall would be a different test.
    for (double Now = 20.8; Now < 21.2; Now += 0.05)
    {
        TestEqual(TEXT("Frames flow again after the window"),
            (int32)Injector.Decide(Now).Decision, (int32)EAkUGCRpgNetFaultDecision::Emit);
    }
    TestFalse(TEXT("The stall does not re-arm itself"), Injector.IsStalling(21.0));

    // A zero-length stall is a no-op, not an infinite freeze.
    FAkUGCRpgNetFaultInjector Zero;
    Zero.Configure(0.0, 0.0, 0.0, 1);
    Zero.ArmStall(5.0, 0.0);
    TestFalse(TEXT("A zero-length stall does nothing"), Zero.IsStalling(5.0));
    return true;
}
#endif
