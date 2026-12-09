#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgNetResend.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgResendTestsPrivate
{
    /** A committed frame always carries one command per slot, in slot order - the room refuses anything else. */
    FAkUGCRpgRoomFrame Frame(int32 Index)
    {
        FAkUGCRpgRoomFrame Out;
        Out.Frame = Index;
        for (const TCHAR* Slot : { TEXT("host"), TEXT("guest") })
        {
            FAkUGCRpgNetCommand Command;
            Command.Frame = Index;
            Command.Player = FName(Slot);
            FString Json;
            FAkUGCRpgNetCommandCodec::Serialize(Command, Json);
            Out.Commands.Add(Json);
        }
        return Out;
    }
}

/**
 * The host can only resend what it still remembers.
 *
 * Frame delivery has no acknowledgement, so answering "I never got frame 41" means still holding frame 41. The ring
 * is deliberately small and the collection is clamped: a peer that asks for a thousand frames gets a bounded burst,
 * and one that asks for frames the ring dropped gets the useful tail instead of an error.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgFrameHistoryTest,"AkUGC.Core.Rpg.ResendHistory",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgFrameHistoryTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgResendTestsPrivate;
    FAkUGCRpgFrameHistory History;
    TestEqual(TEXT("An empty ring has no oldest frame"), History.GetOldestFrame(), INDEX_NONE);

    FString Error;
    for (int32 Index = 0; Index < 10; ++Index)
    {
        TestTrue(TEXT("Frames are added in order"), History.Add(Frame(Index), &Error));
    }
    TestFalse(TEXT("A duplicate frame is refused"), History.Add(Frame(9), &Error));
    TestEqual(TEXT("The newest frame is known"), History.GetNewestFrame(), 9);

    FAkUGCRpgRoomFrame Found;
    TestTrue(TEXT("A held frame is found"), History.Find(4, Found));
    TestEqual(TEXT("...and it is the right one"), Found.Frame, 4);
    TestFalse(TEXT("An unknown frame is not found"), History.Find(99, Found));

    TArray<FAkUGCRpgRoomFrame> Collected;
    TestEqual(TEXT("A range is collected"), History.Collect(2, 5, Collected), 4);
    TestEqual(TEXT("...oldest first"), Collected[0].Frame, 2);
    TestEqual(TEXT("...inclusive of the end"), Collected.Last().Frame, 5);

    // The burst is clamped: one request cannot ask the host to dump everything it has.
    TestEqual(TEXT("A wide range is clamped"),
        History.Collect(0, 9, Collected, 3), 3);
    TestEqual(TEXT("...from the oldest end"), Collected[0].Frame, 0);

    // Frames beyond the ring's window fall off the back: that is the whole point of it being a ring.
    for (int32 Index = 10; Index < AkUGCRpgResendLimits::HistoryFrames * 2; ++Index)
    {
        History.Add(Frame(Index), &Error);
    }
    TestEqual(TEXT("The ring stays bounded"), History.Num(), AkUGCRpgResendLimits::HistoryFrames);
    TestFalse(TEXT("Very old frames are gone"), History.Find(0, Found));
    TestTrue(TEXT("Recent frames are still there"), History.Find(History.GetNewestFrame(), Found));

    // A request that starts before the window still gets the tail.
    TestTrue(TEXT("A range starting before the window still returns frames"),
        History.Collect(0, History.GetNewestFrame(), Collected) > 0);
    TestEqual(TEXT("Skipped frames do not shift the answer"), Collected[0].Frame, History.GetOldestFrame());
    return true;
}

/**
 * Ask once, then throttle, then give up - and never ask for a frame the caller is no longer waiting for.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgFrameResendPolicyTest,"AkUGC.Core.Rpg.ResendPolicy",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgFrameResendPolicyTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgFrameResendPolicy Policy;
    FString Error;
    TestFalse(TEXT("An idle policy asks for nothing"), Policy.HasPendingRequest());

    // First sighting of a hole: ask immediately.
    TestTrue(TEXT("The first request goes out at once"), Policy.ShouldRequest(41, 10.0, &Error));
    TestEqual(TEXT("The policy remembers which frame"), Policy.GetRequestedFrame(), 41);
    TestEqual(TEXT("One attempt so far"), Policy.GetAttempts(), 1);

    // Inside the throttle window: no second request, however often the caller asks.
    TestFalse(TEXT("A second request inside the interval is suppressed"), Policy.ShouldRequest(41, 10.05, &Error));
    TestFalse(TEXT("...still suppressed inside the interval"), Policy.ShouldRequest(41, 10.09, &Error));
    TestEqual(TEXT("Suppressed calls do not count as attempts"), Policy.GetAttempts(), 1);

    // After the interval: ask again.
    TestTrue(TEXT("A request after the interval goes out"), Policy.ShouldRequest(41, 10.12, &Error));
    TestEqual(TEXT("The attempt is counted"), Policy.GetAttempts(), 2);

    // Bounded retries: the policy eventually stops asking instead of flooding the host forever.
    double Now = 10.12;
    int32 Requests = 2;
    while (Now < 12.0)
    {
        Now += AkUGCRpgResendLimits::RequestIntervalSeconds + 0.001;
        FString Reason;
        if (!Policy.ShouldRequest(41, Now, &Reason))
        {
            if (Policy.IsAbandoned())
            {
                TestTrue(TEXT("Giving up explains itself"), Reason.Contains(TEXT("41")));
                break;
            }
            continue;
        }
        ++Requests;
    }
    TestTrue(TEXT("The policy gives up"), Policy.IsAbandoned());
    TestTrue(TEXT("...after a bounded number of asks"), Requests <= AkUGCRpgResendLimits::MaxAttempts);
    TestFalse(TEXT("An abandoned hole is never asked for again"), Policy.ShouldRequest(41, Now + 10.0, &Error));

    // Recovery clears everything, and a new hole starts from scratch.
    Policy.NoteRecovered();
    TestFalse(TEXT("Recovery clears the pending request"), Policy.HasPendingRequest());
    TestEqual(TEXT("Recovery is counted"), Policy.GetRecoveries(), 1);
    TestTrue(TEXT("A new hole is asked for at once"), Policy.ShouldRequest(80, 20.0, &Error));
    TestEqual(TEXT("The new frame is the pending one"), Policy.GetRequestedFrame(), 80);

    // A different hole while one is pending replaces it: the counters belong to the frame being waited for.
    Policy.NoteRecovered();
    Policy.ShouldRequest(100, 30.0, &Error);
    Policy.ShouldRequest(101, 30.05, &Error);
    TestEqual(TEXT("A new hole replaces the old counters"), Policy.GetRequestedFrame(), 101);
    TestEqual(TEXT("...and starts at one attempt"), Policy.GetAttempts(), 1);
    return true;
}

/**
 * The guest's own view of the hole: it knows exactly which frame it is waiting for, and a resent frame closes it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgFrameResendClientTest,"AkUGC.Core.Rpg.ResendClient",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgFrameResendClientTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgResendTestsPrivate;
    const FName Host(TEXT("host"));
    const FName Guest(TEXT("guest"));
    FAkUGCRpgRoomClient Client;
    FString Error;
    if (!TestTrue(TEXT("Client configures two slots"), Client.Configure({ Host, Guest }, Guest, 50, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestFalse(TEXT("A new client has no gap"), Client.HasPendingGap());
    TestEqual(TEXT("It expects frame 0"), Client.GetFrame(), 0);

    // Frame 0 never arrives; 1..3 do. The client holds them and waits for 0 - it must never skip ahead.
    for (int32 Index = 1; Index <= 3; ++Index)
    {
        TestTrue(TEXT("Later frames are buffered"), Client.ReceiveFrame(Frame(Index), &Error));
    }
    TestTrue(TEXT("The client sees the hole"), Client.HasPendingGap());
    TestEqual(TEXT("It still expects frame 0"), Client.GetFrame(), 0);
    TestEqual(TEXT("The buffered frames wait for it"), Client.GetBufferedFrames(), 3);

    FAkUGCRpgFrameResendPolicy Policy;
    int32 Expected = Client.GetFrame();
    TestTrue(TEXT("The policy asks for the expected frame"), Policy.ShouldRequest(Expected, 1.0, &Error));
    TestEqual(TEXT("...which is the missing one"), Policy.GetRequestedFrame(), 0);

    // A host that only ever broadcast 1..3 cannot answer a request for 0: the ring holds what was sent, no more.
    FAkUGCRpgFrameHistory Partial;
    for (int32 Index = 1; Index <= 3; ++Index)
    {
        Partial.Add(Frame(Index), &Error);
    }
    TArray<FAkUGCRpgRoomFrame> Resent;
    TestEqual(TEXT("The history cannot invent frame 0"), Partial.Collect(0, 0, Resent), 0);

    // A host that did broadcast 0 can, and the resent frame closes the hole without disturbing the buffered ones.
    FAkUGCRpgFrameHistory Full;
    for (int32 Index = 0; Index <= 3; ++Index)
    {
        Full.Add(Frame(Index), &Error);
    }
    TestEqual(TEXT("Frame 0 is resent"), Full.Collect(0, 0, Resent), 1);
    if (!TestTrue(TEXT("The resent frame is in hand"), Resent.Num() == 1))
    {
        return false;
    }
    TestTrue(TEXT("The resent frame is accepted"), Client.ReceiveFrame(Resent[0], &Error));
    Policy.NoteRecovered();
    TestFalse(TEXT("The policy is idle again"), Policy.HasPendingRequest());

    // The client still holds 1..3; it now has everything from 0 on, so nothing is missing any more.
    TestFalse(TEXT("No hole is left once frame 0 is in"), Client.HasPendingGap());
    TestEqual(TEXT("The client can apply from frame 0"), Client.GetFrame(), 0);
    TestEqual(TEXT("Nothing was dropped on the floor"), Client.GetBufferedFrames(), 4);
    return true;
}
#endif
