#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgNetLink.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgLinkTestsPrivate
{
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
 * The player-visible verdict on the link.
 *
 * A guest must not claim to be live just because a timer has not fired: the only proof is a frame that actually
 * applied. This test pins the pessimistic side of that rule, which is the side that matters when something is wrong.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgClientLinkTest,"AkUGC.Core.Rpg.LinkPhases",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgClientLinkTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgClientLink Link;
    TestEqual(TEXT("A new link is idle"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Idle);
    TestFalse(TEXT("Idle shows no hint"), Link.ShouldShowHint());

    Link.NoteFrameApplied(10.0);
    TestEqual(TEXT("A first frame makes it live"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);
    Link.Tick(10.5);
    TestEqual(TEXT("Half a second of quiet is still live"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);

    // Silence alone is a wait: the picture is frozen whether or not anybody admitted it.
    Link.Tick(10.0 + AkUGCRpgLinkLimits::WaitingSeconds + 0.01);
    TestEqual(TEXT("A long silence becomes Waiting"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Waiting);
    TestTrue(TEXT("Waiting shows the hint"), Link.ShouldShowHint());
    TestFalse(TEXT("Waiting is still connected"), Link.NeedsRejoin());
    TestTrue(TEXT("Waiting explains itself"), Link.GetReason().Contains(TEXT("no frame")));

    // Only a frame ends the wait.
    Link.NoteFrameApplied(12.0);
    TestEqual(TEXT("A frame returns it to Live"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);
    TestEqual(TEXT("The recovery is counted"), Link.GetRecoveries(), 1);
    TestFalse(TEXT("The hint goes away"), Link.ShouldShowHint());

    // An abandoned gap is explicit knowledge, not a guess: it reports Waiting immediately.
    Link.NoteGapAbandoned(TEXT("gave up on frame 41"), 13.0);
    TestEqual(TEXT("An abandoned gap is Waiting"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Waiting);
    TestTrue(TEXT("The reason is the one the guest learned"), Link.GetReason().Contains(TEXT("41")));
    TestEqual(TEXT("The gap is counted"), Link.GetAbandonedGaps(), 1);

    // A room that never delivers a single frame must still end up Waiting: silence is silence, with or without a
    // first frame to compare against.
    FAkUGCRpgClientLink Silent;
    Silent.Begin(30.0);
    TestEqual(TEXT("A started room is live by default"), (int32)Silent.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);
    Silent.Tick(30.0 + AkUGCRpgLinkLimits::WaitingSeconds + 0.01);
    TestEqual(TEXT("A room that never delivers a frame becomes Waiting"), (int32)Silent.GetPhase(),
        (int32)EAkUGCRpgLinkPhase::Waiting);
    TestTrue(TEXT("...and its reason is about silence"), Silent.GetReason().Contains(TEXT("no frame")));

    // A kick is terminal: no amount of ticking or frames revives it, only a fresh join.
    Link.NoteKicked(TEXT("'guest' timed out at frame 60"));
    TestEqual(TEXT("A kick is terminal"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Kicked);
    TestTrue(TEXT("A kicked guest needs a rejoin"), Link.NeedsRejoin());
    TestTrue(TEXT("The host's reason is kept verbatim"), Link.GetReason().Contains(TEXT("timed out")));
    Link.NoteFrameApplied(14.0);
    TestEqual(TEXT("A stray late frame does not un-kick"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Kicked);
    Link.NoteGapAbandoned(TEXT("ignored"), 15.0);
    TestEqual(TEXT("Nothing downgrades a kick"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Kicked);
    TestEqual(TEXT("The kick is counted"), Link.GetKicks(), 1);
    return true;
}

/**
 * Replaying the recorded commands is what makes a rejoin possible without shipping state - and it is only possible
 * from frame 0.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinBufferTest,"AkUGC.Core.Rpg.RejoinBuffer",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinBufferTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    FAkUGCRpgRejoinBuffer Buffer;
    Buffer.Begin();
    TestTrue(TEXT("A fresh replay is usable"), Buffer.IsUsable());
    TestTrue(TEXT("...and empty"), Buffer.IsEmpty());

    FString Error;
    for (int32 Index = 0; Index < 5; ++Index)
    {
        TestTrue(TEXT("Contiguous frames are accepted"), Buffer.AddFrame(Frame(Index), &Error));
    }
    TestEqual(TEXT("The replay holds what was added"), Buffer.Num(), 5);
    TestEqual(TEXT("The last frame is known"), Buffer.GetLastFrame(), 4);

    // A hole in the replay would replay a different command list, which is exactly the thing lockstep cannot survive.
    TestFalse(TEXT("A skipped frame is refused"), Buffer.AddFrame(Frame(6), &Error));
    TestTrue(TEXT("...and says which frame it wanted"), Error.Contains(TEXT("5")));
    TestFalse(TEXT("A duplicate is refused"), Buffer.AddFrame(Frame(4), &Error));

    // Replaying from a later frame would need the state at that frame, which a command log cannot provide.
    FAkUGCRpgRejoinBuffer Late;
    Late.Begin(120);
    TestFalse(TEXT("A replay cannot start mid-match"), Late.IsUsable());
    TestTrue(TEXT("...and explains why"), Late.GetError().Contains(TEXT("0")));
    TestFalse(TEXT("...and refuses frames"), Late.AddFrame(Frame(120), &Error));

    // The buffer is bounded: a match that ran longer than the replay limit needs a snapshot instead.
    FAkUGCRpgRejoinBuffer Big;
    Big.Begin();
    for (int32 Index = 0; Index < AkUGCRpgLinkLimits::MaxRejoinFrames; ++Index)
    {
        if (!Big.AddFrame(Frame(Index), &Error))
        {
            AddError(FString::Printf(TEXT("frame %d refused early: %s"), Index, *Error));
            return false;
        }
    }
    TestFalse(TEXT("The replay limit is enforced"), Big.AddFrame(Frame(AkUGCRpgLinkLimits::MaxRejoinFrames), &Error));
    TestTrue(TEXT("...with the limit in the message"), Error.Contains(FString::FromInt(AkUGCRpgLinkLimits::MaxRejoinFrames)));
    return true;
}
#endif
