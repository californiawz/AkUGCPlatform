#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgNetLink.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgReplay.h"
#include "Rpg/AkUGCRpgRuntime.h"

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

    // Pressing R: the dead end becomes progress the player can see, not a silent retry.
    Link.NoteRejoinRequested(40.0);
    TestEqual(TEXT("A rejoin request is its own phase"), (int32)Link.GetPhase(),
        (int32)EAkUGCRpgLinkPhase::Rejoining);
    TestTrue(TEXT("It shows a hint"), Link.ShouldShowHint());
    TestTrue(TEXT("The hint says which attempt this is"), Link.GetReason().Contains(TEXT("第 1 次")));
    TestEqual(TEXT("The attempt is counted"), Link.GetRejoinAttempts(), 1);

    // A request that is never answered must not hang forever.
    Link.Tick(40.0 + AkUGCRpgLinkLimits::RejoinTimeoutSeconds + 0.01);
    TestEqual(TEXT("An unanswered rejoin times out"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Kicked);
    TestTrue(TEXT("...and says it timed out"), Link.GetReason().Contains(TEXT("超时")));
    TestEqual(TEXT("The failure is counted"), Link.GetRejoinFailures(), 1);

    // Asking again after a failure is allowed: the player can keep pressing R.
    Link.NoteRejoinRequested(50.0);
    TestEqual(TEXT("A second attempt is possible"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Rejoining);
    TestEqual(TEXT("...and numbered"), Link.GetRejoinAttempts(), 2);

    // A refusal that arrives while the room is *not* actually flowing always lands: the host is the authority, and a
    // guest that half-applied a replay is still dead (this is the bug that made "retry after failure" never happen).
    Link.NoteFrameApplied(51.0);
    TestEqual(TEXT("The link is live after a frame"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);
    for (int32 Step = 0; Step < 40; ++Step)
    {
        Link.Tick(51.0 + Step * 0.05);
    }
    Link.NoteRejoinFailed(TEXT("rejoin flow failed: chunk 1 was not acknowledged"));
    TestEqual(TEXT("A refusal during silence still kicks"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Kicked);
    TestTrue(TEXT("...and the failure is counted for the retry logic"), Link.GetRejoinFailures() >= 2);
    Link.NoteRejoinRequested(55.0);

    // The host refusing (bad ticket) puts the player back at the dead end with the host's own words.
    Link.NoteRejoinFailed(TEXT("rejoin ticket for 'guest' does not match the seat"));
    TestEqual(TEXT("A refusal ends the attempt"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Kicked);
    TestTrue(TEXT("...and keeps the host's reason"), Link.GetReason().Contains(TEXT("does not match")));
    TestEqual(TEXT("The refusal is counted"), Link.GetRejoinFailures(), 3);

    // And a frame ends it for real.
    Link.NoteRejoinRequested(60.0);
    Link.NoteFrameApplied(61.0);
    TestEqual(TEXT("A frame after a rejoin makes it live"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);
    TestFalse(TEXT("The hint goes away"), Link.ShouldShowHint());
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
/**
 * A rejoin is built out of the recording, not out of the retransmission ring.
 *
 * The ring only holds the last 64 frames; a guest that has been away longer than that would get a replay with a hole
 * at the beginning - which is not a rejoin, it is a different match. This test pins that the plan comes from the
 * recorder, stops at the host's frontier, and refuses instead of silently truncating when the match is too long.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinPlanTest,"AkUGC.Core.Rpg.RejoinPlan",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinPlanTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    const FName Host(TEXT("host"));
    const FName Guest(TEXT("guest"));
    FAkUGCRpgReplayRecorder Recorder;
    FString Error;
    if (!TestTrue(TEXT("The recorder starts"), Recorder.Begin({ Host, Guest }, TEXT("hash"), 50, &Error)))
    {
        AddError(Error);
        return false;
    }
    for (int32 Index = 0; Index < 10; ++Index)
    {
        TestTrue(TEXT("Frames record in order"), Recorder.Append(Frame(Index), &Error));
    }

    FAkUGCRpgRejoinBuffer Plan;
    TestTrue(TEXT("A plan is built from the recording"), AkUGCRpgBuildRejoinPlan(Recorder.GetReplay(), 6, Plan, &Error));
    TestEqual(TEXT("The plan stops at the host's frontier"), Plan.GetLastFrame(), 6);
    TestEqual(TEXT("...and starts at frame 0"), Plan.GetFrames()[0].Frame, 0);
    TestEqual(TEXT("Every frame in between is present"), Plan.Num(), 7);

    // No frontier given: the whole match, which is what a host that already finished the frame does.
    FAkUGCRpgRejoinBuffer Whole;
    TestTrue(TEXT("A plan can cover the whole recording"),
        AkUGCRpgBuildRejoinPlan(Recorder.GetReplay(), -1, Whole, &Error));
    TestEqual(TEXT("The whole recording is copied"), Whole.Num(), 10);

    // The recorded frames are exactly what a fresh client accepts, in order, with nothing missing.
    FAkUGCRpgRoomClient Client;
    if (!TestTrue(TEXT("A fresh client configures"), Client.Configure({ Host, Guest }, Guest, 50, &Error)))
    {
        AddError(Error);
        return false;
    }
    for (const FAkUGCRpgRoomFrame& Recorded : Plan.GetFrames())
    {
        if (!TestTrue(TEXT("The replayed frame is accepted"), Client.ReceiveFrame(Recorded, &Error)))
        {
            AddError(Error);
            return false;
        }
    }
    TestEqual(TEXT("The rejoining guest holds the whole prefix"), Client.GetBufferedFrames(), 7);
    TestFalse(TEXT("...with no hole to ask about"), Client.HasPendingGap());
    TestEqual(TEXT("...and starts applying at frame 0"), Client.GetFrame(), 0);

    // An empty recording cannot produce a plan, and the message says why.
    FAkUGCRpgRejoinBuffer Empty;
    TestFalse(TEXT("An empty recording is refused"),
        AkUGCRpgBuildRejoinPlan(FAkUGCRpgReplay(), 0, Empty, &Error));
    TestTrue(TEXT("...and explains itself"), Error.Contains(TEXT("nothing")));
    return true;
}
/**
 * A rejoin of a long match is not one big payload.
 *
 * Chunking is what lets the guest say "replayed 120/300 frames" instead of "still waiting". The split has to be
 * contiguous, start where the plan starts, and the progress counter has to count frames it actually applied - not
 * chunks it was promised.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinChunkTest,"AkUGC.Core.Rpg.RejoinChunks",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinChunkTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    FAkUGCRpgRejoinBuffer Plan;
    Plan.Begin();
    FString Error;
    for (int32 Index = 0; Index < 7; ++Index)
    {
        TestTrue(TEXT("The plan accepts contiguous frames"), Plan.AddFrame(Frame(Index), &Error));
    }

    const TArray<FAkUGCRpgRejoinChunk> Chunks = AkUGCRpgSplitRejoinChunks(Plan, 3);
    TestEqual(TEXT("Seven frames split into three chunks of three"), Chunks.Num(), 3);
    TestEqual(TEXT("The first chunk starts at frame 0"), Chunks[0].FromFrame, 0);
    TestEqual(TEXT("...and carries three frames"), Chunks[0].Frames.Num(), 3);
    TestEqual(TEXT("The middle chunk starts where the first ended"), Chunks[1].FromFrame, 3);
    TestEqual(TEXT("The last chunk carries the remainder"), Chunks[2].Frames.Num(), 1);
    TestEqual(TEXT("...and starts at frame 6"), Chunks[2].FromFrame, 6);
    TestEqual(TEXT("Nothing is lost in the split"), Chunks[0].Frames.Num() + Chunks[1].Frames.Num()
        + Chunks[2].Frames.Num(), 7);

    // A chunk size of zero would loop forever; it is clamped to one frame per chunk instead.
    TestEqual(TEXT("A silly chunk size still produces every frame"),
        AkUGCRpgSplitRejoinChunks(Plan, 0).Num(), 7);
    TestEqual(TEXT("An empty plan has no chunks"), AkUGCRpgSplitRejoinChunks(FAkUGCRpgRejoinBuffer(), 3).Num(), 0);

    // Progress counts applied frames, and refuses a chunk that would overrun what the host announced.
    FAkUGCRpgRejoinProgress Progress;
    Progress.Begin(7);
    TestEqual(TEXT("Progress starts at zero"), Progress.GetApplied(), 0);
    TestFalse(TEXT("...and is not complete"), Progress.IsComplete());
    TestTrue(TEXT("The first chunk applies"), Progress.NoteChunkApplied(3, &Error));
    TestEqual(TEXT("Progress follows the frames"), Progress.GetApplied(), 3);
    TestTrue(TEXT("The description carries both numbers"), Progress.Describe().Contains(TEXT("3/7")));
    TestFalse(TEXT("...and is not complete yet"), Progress.IsComplete());
    TestTrue(TEXT("The second chunk applies"), Progress.NoteChunkApplied(3, &Error));
    TestTrue(TEXT("The last chunk finishes it"), Progress.NoteChunkApplied(1, &Error));
    TestTrue(TEXT("The rejoin is complete"), Progress.IsComplete());
    TestEqual(TEXT("Three chunks were applied"), Progress.GetChunks(), 3);
    TestTrue(TEXT("A complete rejoin reads 100%"), Progress.Describe().Contains(TEXT("100%")));

    TestFalse(TEXT("An overrun chunk is refused"), Progress.NoteChunkApplied(1, &Error));
    TestTrue(TEXT("...and says how far it would have gone"), Error.Contains(TEXT("8 of 7")));
    TestFalse(TEXT("An empty chunk is refused"), Progress.NoteChunkApplied(0, &Error));
    return true;
}
/**
 * One chunk in flight, and the next one only after the guest says the previous one landed.
 *
 * Sending everything at once makes progress a lie: the host would have queued the whole replay and learned nothing.
 * This test pins the three behaviours that make the flow control real - the next chunk waits for an ACK, a silent
 * guest gets the *same* chunk again, and a host that never hears back gives up instead of resending forever.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinSenderTest,"AkUGC.Core.Rpg.RejoinAck",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinSenderTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    FAkUGCRpgRejoinBuffer Plan;
    Plan.Begin();
    FString Error;
    for (int32 Index = 0; Index < 6; ++Index)
    {
        Plan.AddFrame(Frame(Index), &Error);
    }
    const TArray<FAkUGCRpgRejoinChunk> Chunks = AkUGCRpgSplitRejoinChunks(Plan, 2);
    TestEqual(TEXT("Six frames make three chunks"), Chunks.Num(), 3);

    FAkUGCRpgRejoinSender Sender;
    Sender.Begin(Chunks, 10.0);
    TestEqual(TEXT("The sender knows how many frames it owes"), Sender.GetTotalFrames(), 6);
    TestEqual(TEXT("Chunk 0 is in flight"), Sender.GetInFlight(), 0);
    TestEqual(TEXT("The first chunk goes out immediately"), Sender.TakeDueChunk(10.0), 0);
    TestEqual(TEXT("Nothing else goes out before an ACK"), Sender.TakeDueChunk(10.5), INDEX_NONE);

    // The ACK promotes the next chunk, which is then due at once.
    TestTrue(TEXT("Chunk 0 is acknowledged"), Sender.Ack(0, 10.6, &Error));
    TestEqual(TEXT("The ACK is counted"), Sender.GetAcked(), 1);
    TestEqual(TEXT("...and its frames are"), Sender.GetAckedFrames(), 2);
    TestEqual(TEXT("Chunk 1 is now in flight"), Sender.GetInFlight(), 1);
    TestEqual(TEXT("The next chunk goes out right away"), Sender.TakeDueChunk(10.6), 1);

    // A silent guest gets the same chunk again - not the next one.
    TestEqual(TEXT("A resend is due after the timeout"),
        Sender.TakeDueChunk(10.6 + AkUGCRpgLinkLimits::ChunkAckTimeoutSeconds + 0.01), 1);
    TestEqual(TEXT("The resend is counted"), Sender.GetResends(), 1);
    TestEqual(TEXT("A resend does not advance anything"), Sender.GetAcked(), 1);

    // Stale and bogus acknowledgements are refused instead of silently skipping a chunk.
    TestFalse(TEXT("A duplicate ACK is refused"), Sender.Ack(0, 11.0, &Error));
    TestTrue(TEXT("...and explains itself"), Error.Contains(TEXT("already acknowledged")));
    TestFalse(TEXT("An out-of-range ACK is refused"), Sender.Ack(9, 11.0, &Error));
    TestFalse(TEXT("An ACK for a chunk that is not in flight is refused"), Sender.Ack(2, 11.0, &Error));

    // Bounded retries: a guest that never answers must not keep the host resending forever.
    double Now = 11.7;
    int32 Resends = Sender.GetResends();
    while (!Sender.IsFailed() && Now < 20.0)
    {
        Now += AkUGCRpgLinkLimits::ChunkAckTimeoutSeconds + 0.01;
        if (Sender.TakeDueChunk(Now) != INDEX_NONE)
        {
            ++Resends;
        }
    }
    TestTrue(TEXT("The host eventually gives up"), Sender.IsFailed());
    TestTrue(TEXT("...and says which chunk"), Sender.GetFailReason().Contains(TEXT("chunk 1")));
    TestTrue(TEXT("...after a bounded number of resends"), Resends <= AkUGCRpgLinkLimits::MaxChunkResends + 1);
    TestEqual(TEXT("A failed sender sends nothing more"), Sender.TakeDueChunk(Now + 10.0), INDEX_NONE);
    TestFalse(TEXT("...and takes no more ACKs"), Sender.Ack(1, Now, &Error));

    // The happy path: three ACKs finish the replay.
    FAkUGCRpgRejoinSender Good;
    Good.Begin(Chunks, 30.0);
    for (int32 Index = 0; Index < 3; ++Index)
    {
        TestEqual(TEXT("Each chunk goes out when it is its turn"), Good.TakeDueChunk(30.0 + Index), Index);
        TestTrue(TEXT("Every ACK is accepted"), Good.Ack(Index, 30.0 + Index + 0.1, &Error));
    }
    TestTrue(TEXT("Three ACKs complete the rejoin"), Good.IsComplete());
    TestEqual(TEXT("...covering every frame"), Good.GetAckedFrames(), 6);
    TestEqual(TEXT("...with no resends"), Good.GetResends(), 0);
    return true;
}
/**
 * A window, not a metronome: several chunks in flight, cumulative ACKs, and only the hole is resent.
 *
 * Stop-and-wait costs one round trip per chunk; a window is what makes a 30-chunk replay finish in a few trips
 * instead of thirty. The trade is that the sender now has to be careful: an ACK confirms a *prefix*, and when one
 * chunk goes missing only that chunk may be resent - resending the whole window would be correct but dishonest about
 * which one was lost.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinWindowTest,"AkUGC.Core.Rpg.RejoinWindow",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinWindowTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    FAkUGCRpgRejoinBuffer Plan;
    Plan.Begin();
    FString Error;
    for (int32 Index = 0; Index < 10; ++Index)
    {
        Plan.AddFrame(Frame(Index), &Error);
    }
    const TArray<FAkUGCRpgRejoinChunk> Chunks = AkUGCRpgSplitRejoinChunks(Plan, 2);
    TestEqual(TEXT("Ten frames make five chunks"), Chunks.Num(), 5);

    FAkUGCRpgRejoinWindow Window;
    Window.Begin(Chunks, 10.0, 3);
    TArray<int32> Due;
    Window.TakeDueChunks(10.0, Due);
    TestEqual(TEXT("The whole window goes out at once"), Due.Num(), 3);
    TestEqual(TEXT("...oldest first"), Due[0], 0);
    TestEqual(TEXT("...filling the window"), Due[2], 2);
    TestEqual(TEXT("Three chunks are in flight"), Window.GetInFlight(), 3);

    // Nothing more until an ACK arrives: the window is full.
    Window.TakeDueChunks(10.1, Due);
    TestEqual(TEXT("A full window sends nothing"), Due.Num(), 0);

    // Cumulative ACK: chunk 1 (the second) confirms 0 and 1 and slides the window forward by two.
    TestTrue(TEXT("Chunk 1 is acknowledged"), Window.Ack(1, 10.2, &Error));
    TestEqual(TEXT("The frontier moves past both"), Window.GetAcked(), 2);
    TestEqual(TEXT("...and their frames are counted"), Window.GetAckedFrames(), 4);
    Window.TakeDueChunks(10.2, Due);
    TestEqual(TEXT("Two new chunks fill the slid window"), Due.Num(), 2);
    TestEqual(TEXT("...starting where the frontier is"), Due[0], 3);

    // Selective resend: chunk 2 (still unacknowledged, behind the frontier+window) times out on its own.
    Window.TakeDueChunks(10.2 + AkUGCRpgLinkLimits::ChunkAckTimeoutSeconds + 0.01, Due);
    TestEqual(TEXT("Only the hole is resent"), Due.Num(), 1);
    TestEqual(TEXT("...and it is the lowest missing chunk"), Due[0], 2);
    TestEqual(TEXT("The resend is counted"), Window.GetResends(), 1);

    // Out-of-window and stale acknowledgements are refused rather than silently skipping chunks.
    TestFalse(TEXT("A stale ACK is refused"), Window.Ack(0, 11.4, &Error));
    TestTrue(TEXT("...and explains itself"), Error.Contains(TEXT("already acknowledged")));
    TestFalse(TEXT("An ACK for a chunk that does not exist is refused"), Window.Ack(9, 11.4, &Error));
    TestTrue(TEXT("...and says so"), Error.Contains(TEXT("does not exist")));
    // A chunk that exists but has not been sent yet is outside the window: acknowledging it would skip a hole.
    FAkUGCRpgRejoinWindow Narrow;
    Narrow.Begin(Chunks, 12.0, 2);
    Narrow.TakeDueChunks(12.0, Due);
    TestFalse(TEXT("An ACK outside the window is refused"), Narrow.Ack(3, 12.1, &Error));
    TestTrue(TEXT("...and names the window"), Error.Contains(TEXT("outside the window")));

    // Completing: cumulatively acknowledge everything and the sender is done with no resends.
    FAkUGCRpgRejoinWindow Fast;
    Fast.Begin(Chunks, 20.0, 3);
    for (int32 Index = 0; Index < 5; ++Index)
    {
        Fast.TakeDueChunks(20.0 + Index * 0.01, Due);
        TestTrue(TEXT("Every chunk is acknowledged in turn"), Fast.Ack(Index, 20.0 + Index * 0.01 + 0.001, &Error));
    }
    TestTrue(TEXT("Five ACKs complete the replay"), Fast.IsComplete());
    TestEqual(TEXT("...covering every frame"), Fast.GetAckedFrames(), 10);
    TestEqual(TEXT("...with no resends"), Fast.GetResends(), 0);

    // A chunk nobody acknowledges eventually fails the flow, naming that chunk.
    FAkUGCRpgRejoinWindow Stuck;
    Stuck.Begin(Chunks, 30.0, 2);
    double Now = 30.0;
    while (!Stuck.IsFailed() && Now < 45.0)
    {
        Now += 0.5;
        Stuck.TakeDueChunks(Now, Due);
        // Ack only the first chunk, then never again: chunk 1 is the hole.
        if (Stuck.GetAcked() == 0)
        {
            Stuck.Ack(0, Now, &Error);
        }
    }
    TestTrue(TEXT("A permanently missing chunk fails the flow"), Stuck.IsFailed());
    TestTrue(TEXT("...and says which one"), Stuck.GetFailReason().Contains(TEXT("chunk 1")));
    return true;
}
/**
 * The window has to react to the link, not to a constant.
 *
 * A retransmission timeout shorter than the real round trip fires on chunks that were never lost; one much longer
 * stalls a rejoin after every hiccup. The same goes for the window: growing on clean ACKs and halving on a timeout is
 * the whole point of adapting. This test pins the estimator and the two directions of the window.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinAdaptiveTest,"AkUGC.Core.Rpg.RejoinAdaptive",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinAdaptiveTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    FAkUGCRpgRejoinBuffer Plan;
    Plan.Begin();
    FString Error;
    for (int32 Index = 0; Index < 40; ++Index)
    {
        Plan.AddFrame(Frame(Index), &Error);
    }
    const TArray<FAkUGCRpgRejoinChunk> Chunks = AkUGCRpgSplitRejoinChunks(Plan, 2);
    TestEqual(TEXT("Forty frames make twenty chunks"), Chunks.Num(), 20);

    // No measurement yet: the RTO is the fixed constant, which is what a caller without adaptation expects.
    FAkUGCRpgRejoinWindow Window;
    Window.Begin(Chunks, 10.0, 2, true);
    TestTrue(TEXT("The sender is adaptive"), Window.IsAdaptive());
    TestEqual(TEXT("Without samples the RTO is the fixed constant"), Window.GetRtoSeconds(),
        AkUGCRpgLinkLimits::ChunkAckTimeoutSeconds);

    // A 100 ms round trip: srtt lands near it, and the RTO has to be at least as large as srtt.
    TArray<int32> Due;
    Window.TakeDueChunks(10.0, Due);
    TestTrue(TEXT("Chunk 0 is acknowledged after 100 ms"), Window.Ack(0, 10.1, &Error));
    TestEqual(TEXT("One RTT sample"), Window.GetRttSamples(), 1);
    TestTrue(TEXT("srtt is the measured round trip"), FMath::IsNearlyEqual(Window.GetSrtt(), 0.1, 0.001));
    TestTrue(TEXT("RTO covers srtt"), Window.GetRtoSeconds() >= Window.GetSrtt());
    TestTrue(TEXT("RTO is clamped to a sane range"), Window.GetRtoSeconds() >= AkUGCRpgLinkLimits::RtoMinSeconds);

    // Clean ACKs grow the window one chunk at a time.
    const int32 WindowBefore = Window.GetWindow();
    for (int32 Index = 1; Index < 6; ++Index)
    {
        Window.TakeDueChunks(10.1 + Index * 0.1, Due);
        Window.Ack(Index, 10.1 + Index * 0.1 + 0.05, &Error);
    }
    TestTrue(TEXT("Clean ACKs grow the window"), Window.GetWindow() > WindowBefore);
    TestTrue(TEXT("...one step per ACK"), Window.GetWindowGrowths() >= 3);
    TestTrue(TEXT("...and never past the ceiling"),
        Window.GetWindow() <= AkUGCRpgLinkLimits::ChunkWindowMax);

    // A hole halves it: multiplicative decrease, and the backoff is visible.
    FAkUGCRpgRejoinWindow Backoff;
    Backoff.Begin(Chunks, 20.0, 8, true);
    Backoff.TakeDueChunks(20.0, Due);
    TestTrue(TEXT("The window starts at eight"), Backoff.GetWindow() == 8);
    // Nobody acknowledges anything for long enough to trip the RTO.
    Backoff.TakeDueChunks(20.0 + AkUGCRpgLinkLimits::RtoMaxSeconds + 0.01, Due);
    TestTrue(TEXT("A timeout halves the window"), Backoff.GetWindow() < 8);
    TestTrue(TEXT("...and counts as a shrink"), Backoff.GetWindowShrinks() >= 1);
    TestTrue(TEXT("...and is reported as a backoff"), Backoff.WasBackedOff());
    TestTrue(TEXT("...but never below the floor"), Backoff.GetWindow() >= AkUGCRpgLinkLimits::ChunkWindowMin);

    // A wildly slow link cannot push the RTO past its ceiling.
    FAkUGCRpgRejoinWindow Slow;
    Slow.Begin(Chunks, 30.0, 2, true);
    Slow.TakeDueChunks(30.0, Due);
    Slow.Ack(0, 30.0 + 10.0, &Error);
    TestTrue(TEXT("An absurd RTT still yields a clamped RTO"),
        Slow.GetRtoSeconds() <= AkUGCRpgLinkLimits::RtoMaxSeconds + 0.0001);
    TestTrue(TEXT("...and never below the floor"), Slow.GetRtoSeconds() >= AkUGCRpgLinkLimits::RtoMinSeconds - 0.0001);

    // Adaptation is off by default: the fixed pacing the earlier tests rely on stays exactly as it was.
    FAkUGCRpgRejoinWindow Fixed;
    Fixed.Begin(Chunks, 40.0, 3);
    TestFalse(TEXT("A plain window does not adapt"), Fixed.IsAdaptive());
    Fixed.TakeDueChunks(40.0, Due);
    Fixed.Ack(0, 40.5, &Error);
    TestEqual(TEXT("...so its RTO stays the constant"), Fixed.GetRtoSeconds(),
        AkUGCRpgLinkLimits::ChunkAckTimeoutSeconds);
    TestEqual(TEXT("...and the window never moves"), Fixed.GetWindow(), 3);
    return true;
}
/**
 * Selective acknowledgement: one lost chunk must not drag the whole window back.
 *
 * With cumulative ACKs a single hole hides every chunk behind it, so the host either waits for the retransmission
 * timeout or resends good chunks. A SACK bitmap tells the host exactly what the guest holds, so it can skip those and
 * resend only the hole - which is the difference between "one chunk lost" and "the replay stalled".
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinSackTest,"AkUGC.Core.Rpg.RejoinSack",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinSackTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    FAkUGCRpgRejoinBuffer Plan;
    Plan.Begin();
    FString Error;
    for (int32 Index = 0; Index < 20; ++Index)
    {
        Plan.AddFrame(Frame(Index), &Error);
    }
    const TArray<FAkUGCRpgRejoinChunk> Chunks = AkUGCRpgSplitRejoinChunks(Plan, 2);
    TestEqual(TEXT("Twenty frames make ten chunks"), Chunks.Num(), 10);

    // Bitmap round trip: highest first, then the ones behind it.
    TArray<bool> Held;
    Held.Init(false, 10);
    Held[0] = true;
    Held[1] = true;
    Held[3] = true;
    const uint32 Bitmap = AkUGCRpgEncodeSack(Held, 3);
    TestTrue(TEXT("The highest chunk is always set"), AkUGCRpgDecodeSack(Bitmap, 3, 3));
    TestTrue(TEXT("...and the ones behind it that are held"), AkUGCRpgDecodeSack(Bitmap, 3, 1));
    TestFalse(TEXT("...but not the hole"), AkUGCRpgDecodeSack(Bitmap, 3, 2));
    TestFalse(TEXT("...and nothing beyond the highest"), AkUGCRpgDecodeSack(Bitmap, 3, 4));

    // Receive 0 and 1, then 3 and 4 with 2 missing: the frontier stops at 2 but 3 and 4 are known-held.
    FAkUGCRpgRejoinWindow Window;
    Window.Begin(Chunks, 10.0, 4, false);
    TArray<int32> Due;
    Window.TakeDueChunks(10.0, Due);
    TestEqual(TEXT("The window fills"), Due.Num(), 4);
    TestTrue(TEXT("Chunks 0..1 are acknowledged cumulatively"), Window.Ack(1, 10.1, &Error));
    TestEqual(TEXT("The frontier is at 2"), Window.GetAcked(), 2);

    // The guest holds 3 and 4 but not 2: a SACK says exactly that.
    TArray<bool> GuestHeld;
    GuestHeld.Init(false, 10);
    GuestHeld[0] = true;
    GuestHeld[1] = true;
    GuestHeld[3] = true;
    GuestHeld[4] = true;
    TestTrue(TEXT("The SACK is accepted"), Window.AckSelective(4, AkUGCRpgEncodeSack(GuestHeld, 4), 10.2, &Error));
    TestEqual(TEXT("The frontier stays at the hole"), Window.GetAcked(), 2);
    TestEqual(TEXT("Two chunks are known-held above it"), Window.GetReceivedAbove(), 2);
    TestEqual(TEXT("The SACK is counted"), Window.GetSackReports(), 1);

    // After the retransmission timeout only the hole is due: 3 and 4 are skipped, not resent.
    Window.TakeDueChunks(10.2 + AkUGCRpgLinkLimits::RtoMaxSeconds + 0.01, Due);
    TestTrue(TEXT("The hole is resent"), Due.Contains(2));
    TestFalse(TEXT("A held chunk is not resent"), Due.Contains(3));
    TestFalse(TEXT("...neither is the one after it"), Due.Contains(4));
    TestTrue(TEXT("The skip is counted"), Window.GetSkippedResends() >= 1);

    // When the hole finally lands, the frontier jumps over everything that was already held.
    TestTrue(TEXT("The hole is acknowledged"), Window.Ack(2, 10.4, &Error));
    TestEqual(TEXT("The frontier jumps to the first real hole"), Window.GetAcked(), 5);
    TestEqual(TEXT("...counting every frame on the way"), Window.GetAckedFrames(), 10);

    // A SACK for a chunk that does not exist is refused rather than folded in.
    TestFalse(TEXT("A SACK for a missing chunk is refused"), Window.AckSelective(99, 0xFFFFFFFF, 10.5, &Error));
    TestTrue(TEXT("...and says so"), Error.Contains(TEXT("does not exist")));
    return true;
}
/**
 * A failed rejoin must be recoverable, or the failure is permanent by accident.
 *
 * The sender gives up after a bounded number of resends - that is the whole point of the limit - but the host has to
 * be able to start a *new* attempt afterwards, and that new attempt has to behave like a fresh one: same window,
 * same RTT bookkeeping, no leftover backoff from the failure.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinRetryTest,"AkUGC.Core.Rpg.RejoinRetry",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinRetryTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLinkTestsPrivate;
    FAkUGCRpgRejoinBuffer Plan;
    Plan.Begin();
    FString Error;
    for (int32 Index = 0; Index < 6; ++Index)
    {
        Plan.AddFrame(Frame(Index), &Error);
    }
    const TArray<FAkUGCRpgRejoinChunk> Chunks = AkUGCRpgSplitRejoinChunks(Plan, 2);
    TestEqual(TEXT("Six frames make three chunks"), Chunks.Num(), 3);

    // First attempt: nobody ever answers, so the sender must fail rather than resend forever.
    FAkUGCRpgRejoinWindow Window;
    Window.Begin(Chunks, 10.0, 2, true);
    TArray<int32> Due;
    double Now = 10.0;
    while (!Window.IsFailed() && Now < 30.0)
    {
        Now += AkUGCRpgLinkLimits::RtoMaxSeconds + 0.01;
        Window.TakeDueChunks(Now, Due);
    }
    TestTrue(TEXT("A silent guest fails the flow"), Window.IsFailed());
    TestTrue(TEXT("...with a reason naming the chunk"), Window.GetFailReason().Contains(TEXT("chunk")));
    Window.TakeDueChunks(Now + 1.0, Due);
    TestEqual(TEXT("...and stops sending"), Due.Num(), 0);
    TestTrue(TEXT("The failure is visible to the caller"), Window.IsFailed());

    // Second attempt: a fresh Begin must behave like new, and this time the guest answers.
    Window.Begin(Chunks, 40.0, 2, true);
    TestFalse(TEXT("A new attempt starts clean"), Window.IsFailed());
    TestEqual(TEXT("...at the first chunk"), Window.GetAcked(), 0);
    TestEqual(TEXT("...with no RTT history"), Window.GetRttSamples(), 0);
    TestEqual(TEXT("...and no resends"), Window.GetResends(), 0);
    Window.TakeDueChunks(40.0, Due);
    TestTrue(TEXT("The window fills again"), Due.Num() >= 1);
    for (int32 Index = 0; Index < 3; ++Index)
    {
        TestTrue(TEXT("The retry can be acknowledged"), Window.Ack(Index, 40.0 + Index * 0.05, &Error));
    }
    TestTrue(TEXT("The retry completes"), Window.IsComplete());
    TestEqual(TEXT("...covering every frame"), Window.GetAckedFrames(), 6);
    TestEqual(TEXT("...with no resends on the retry"), Window.GetResends(), 0);
    return true;
}
/**
 * Loss has to be a pattern with a budget, not a coin flip.
 *
 * "It failed and then the retry worked" is only a meaningful test if the loss stops on its own. That is what the
 * budget buys: the pattern decides *which* transmissions die, the budget decides *when the wire becomes healthy*.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRejoinDropPatternTest,"AkUGC.Core.Rpg.RejoinDropPattern",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRejoinDropPatternTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgRejoinDropPattern Pattern;
    TestFalse(TEXT("An unconfigured pattern drops nothing"), Pattern.IsEnabled());
    for (int32 Index = 0; Index < 5; ++Index)
    {
        TestFalse(TEXT("Nothing is dropped"), Pattern.ShouldDrop());
    }
    TestEqual(TEXT("...but transmissions are still counted"), Pattern.GetSent(), 5);

    // Every second transmission dies, for as long as the budget allows.
    Pattern.Configure(2, 0.0, 3);
    TestTrue(TEXT("A periodic pattern is enabled"), Pattern.IsEnabled());
    bool bFirst = Pattern.ShouldDrop();
    bool bSecond = Pattern.ShouldDrop();
    TestFalse(TEXT("The first transmission survives"), bFirst);
    TestTrue(TEXT("...the second one dies"), bSecond);
    TestEqual(TEXT("The drop is counted"), Pattern.GetDropped(), 1);

    // Budget: once it is spent the wire is healthy, which is exactly what makes a retry deterministic.
    int32 Dropped = Pattern.GetDropped();
    while (!Pattern.IsExhausted() && Pattern.GetSent() < 40)
    {
        if (Pattern.ShouldDrop())
        {
            ++Dropped;
        }
    }
    TestTrue(TEXT("The budget is spent"), Pattern.IsExhausted());
    TestEqual(TEXT("...after exactly that many drops"), Pattern.GetDropped(), 3);
    for (int32 Index = 0; Index < 20; ++Index)
    {
        TestFalse(TEXT("A spent budget never drops again"), Pattern.ShouldDrop());
    }
    TestEqual(TEXT("...even though transmissions continue"), Pattern.GetDropped(), 3);

    // A share-based pattern is random but reproducible: same seed, same sequence.
    FAkUGCRpgRejoinDropPattern First;
    FAkUGCRpgRejoinDropPattern Second;
    First.Configure(0, 40.0, 0, 7);
    Second.Configure(0, 40.0, 0, 7);
    int32 Differing = 0;
    int32 FirstDrops = 0;
    for (int32 Index = 0; Index < 500; ++Index)
    {
        const bool bA = First.ShouldDrop();
        const bool bB = Second.ShouldDrop();
        if (bA != bB)
        {
            ++Differing;
        }
        FirstDrops += bA ? 1 : 0;
    }
    TestEqual(TEXT("The same seed drops the same transmissions"), Differing, 0);
    TestTrue(TEXT("A 40% share lands somewhere near 40%"),
        FirstDrops > 160 && FirstDrops < 240);

    // Reset clears the counters and the pattern together, so a new match starts healthy.
    Pattern.Reset();
    TestFalse(TEXT("Reset disables the pattern"), Pattern.IsEnabled());
    TestEqual(TEXT("...and clears the budget bookkeeping"), Pattern.GetDropped(), 0);
    return true;
}
/**
 * A seat that can no longer play must not hold the match hostage.
 *
 * When a rejoin fails the guest still receives frames, but it owes nothing: the host stamps its slot NoOp and the
 * match keeps running. On the guest side that state is sticky - frames arriving must not promote a spectator back
 * into a player, because it no longer has a seat to drive.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorTest,"AkUGC.Core.Rpg.Spectator",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorTest::RunTest(const FString& Parameters)
{
    // Link side: the state is entered explicitly and only left by a fresh Begin.
    FAkUGCRpgClientLink Link;
    Link.Begin(10.0);
    Link.NoteFrameApplied(10.5);
    TestEqual(TEXT("The guest starts live"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);
    Link.NoteDegradedToSpectator(TEXT("观战中：重连未能完成"));
    TestEqual(TEXT("A failed rejoin degrades to spectating"), (int32)Link.GetPhase(),
        (int32)EAkUGCRpgLinkPhase::Spectating);
    TestTrue(TEXT("Spectating shows a hint"), Link.ShouldShowHint());
    TestTrue(TEXT("...with the reason"), Link.GetReason().Contains(TEXT("观战")));
    TestFalse(TEXT("A spectator needs no rejoin"), Link.NeedsRejoin());

    // Frames keep arriving (the picture stays alive) but they do not promote the spectator.
    Link.NoteFrameApplied(11.0);
    TestEqual(TEXT("Frames do not turn a spectator back into a player"), (int32)Link.GetPhase(),
        (int32)EAkUGCRpgLinkPhase::Spectating);
    Link.Tick(20.0);
    TestEqual(TEXT("Silence does not demote it further"), (int32)Link.GetPhase(),
        (int32)EAkUGCRpgLinkPhase::Spectating);
    Link.Begin(21.0);
    TestEqual(TEXT("Only a fresh join ends spectating"), (int32)Link.GetPhase(), (int32)EAkUGCRpgLinkPhase::Live);

    // Relay side: a spectator slot never blocks the clock and never drives anything.
    const FName Host(TEXT("host"));
    const FName Guest(TEXT("guest"));
    FAkUGCRpgRuntime Runtime;
    FString Error;
    if (!TestTrue(TEXT("A runtime loads"), Runtime.Load(FAkUGCRpgDocumentCodec::CreateExample(), &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        return false;
    }
    FAkUGCRpgRoomRelay Relay;
    if (!TestTrue(TEXT("The relay configures two slots"), Relay.Configure({ Host, Guest }, 50, 1.0, 3, &Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgRoomSlot HostSlot, GuestSlot;
    TestTrue(TEXT("The host takes a seat"), Relay.Join(0, HostSlot, &Error));
    TestTrue(TEXT("The guest takes a seat"), Relay.Join(1, GuestSlot, &Error));
    TestFalse(TEXT("An unknown player cannot spectate"), Relay.SetSpectator(FName(TEXT("nobody")), true, &Error));

    TestTrue(TEXT("The guest becomes a spectator"), Relay.SetSpectator(Guest, true, &Error));
    TestTrue(TEXT("The relay knows"), Relay.IsSpectator(Guest));
    TestEqual(TEXT("One spectator"), Relay.GetSpectatorCount(), 1);
    FString CommandError;
    // A spectator's payload is ignored rather than refused: refusing it would cut the watcher off from the frames it
    // is watching.
    TestTrue(TEXT("A spectator's command is accepted but ignored"),
        Relay.Submit(1, TEXT("{\"frame\":0,\"player\":\"guest\",\"type\":\"NoOp\"}"), &CommandError));

    // Only the host has to play now: the frame releases without the guest's input.
    TArray<FAkUGCRpgRoomFrame> Released;
    if (!TestTrue(TEXT("The host submits"), Relay.SubmitHost(Host, EAkUGCRpgNetCommandType::NoOp, NAME_None,
            NAME_None, NAME_None, FVector::ZeroVector, 0, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The relay ticks"), Relay.Tick(0.05, Runtime, Released, &Error));
    if (!TestTrue(TEXT("A frame is released without the spectator"), Released.Num() == 1))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("...carrying one command per slot"), Released[0].Commands.Num(), 2);

    // Taking the seat back makes it block again, which proves the exemption was the spectator flag and nothing else.
    TestTrue(TEXT("The guest plays again"), Relay.SetSpectator(Guest, false, &Error));
    TestFalse(TEXT("...and is a player"), Relay.IsSpectator(Guest));
    TestFalse(TEXT("A player cannot submit a malformed command"), Relay.Submit(1, TEXT("{}"), &CommandError));
    return true;
}

/**
 * One player's bad order must not stop the room.
 *
 * A frame is only run when every slot has spoken; what a slot *said* is a different question. An attack issued on
 * cooldown, a move to a dead unit, a cast without mana - war3 drops the order and keeps the clock. Failing the whole
 * frame instead used to freeze every peer because one player pressed attack twice, which is what the acceptance run
 * kept tripping over.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgInvalidCommandTest,"AkUGC.Core.Rpg.InvalidCommand",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgInvalidCommandTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgDocument Document = FAkUGCRpgDocumentCodec::CreateExample();
    FString Error;
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The example loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    // The example document authors no player slots, so the room is configured by hand: what matters here is the
    // slot table, not where the names came from.
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession Session;
    if (!TestTrue(TEXT("The session configures"), Session.Configure(Players, 50, &Error)))
    {
        AddError(Error);
        return false;
    }

    // Every slot submits: one NoOp, and one nonsense attack that cannot possibly be valid.
    for (const FName& Player : Players)
    {
        FAkUGCRpgNetCommand Command;
        Command.Frame = Session.GetFrame();
        Command.Player = Player;
        Command.Type = EAkUGCRpgNetCommandType::NoOp;
        if (Players.IndexOfByKey(Player) == Players.Num() - 1)
        {
            Command.Type = EAkUGCRpgNetCommandType::Attack;
            Command.Actor = FName(TEXT("no_such_unit"));
            Command.Target = FName(TEXT("also_missing"));
        }
        TestTrue(TEXT("The command is accepted into the frame"), Session.SubmitCommand(Command, &Error));
    }
    TestEqual(TEXT("The frame is ready"), Session.WaitingFor(0).Num(), 0);

    // The frame runs anyway: the bad order is demoted, not fatal.
    const int32 FrameBefore = Session.GetFrame();
    if (!TestTrue(TEXT("The frame advances despite the bad command"), Session.Advance(Runtime, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("Exactly one frame ran"), Session.GetFrame(), FrameBefore + 1);
    TestTrue(TEXT("The bad command is counted"), Session.GetRejectedCommands() >= 1);
    TestTrue(TEXT("...and the reason is kept"), !Session.GetLastRejectedReason().IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgBroadcastMatchesAppliedTest,"AkUGC.Core.Rpg.BroadcastMatchesApplied",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgBroadcastMatchesAppliedTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgDocument Document = FAkUGCRpgDocumentCodec::CreateExample();
    FString Error;
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The example loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession Session;
    if (!TestTrue(TEXT("The session configures"), Session.Configure(Players, 50, &Error)))
    {
        AddError(Error);
        return false;
    }

    // The guest's slot carries an attack that cannot validate; the host's slot carries a plain NoOp.
    FAkUGCRpgNetCommand Good;
    Good.Frame = Session.GetFrame();
    Good.Player = Players[0];
    Good.Type = EAkUGCRpgNetCommandType::NoOp;
    TestTrue(TEXT("The good command is accepted"), Session.SubmitCommand(Good, &Error));
    FAkUGCRpgNetCommand Bad;
    Bad.Frame = Session.GetFrame();
    Bad.Player = Players[1];
    Bad.Type = EAkUGCRpgNetCommandType::Attack;
    Bad.Actor = FName(TEXT("no_such_unit"));
    Bad.Target = FName(TEXT("also_missing"));
    TestTrue(TEXT("The bad command is accepted into the frame"), Session.SubmitCommand(Bad, &Error));

    TArray<FAkUGCRpgNetCommand> Applied;
    if (!TestTrue(TEXT("The frame advances"), Session.Advance(Runtime, &Error, &Applied)))
    {
        AddError(Error);
        return false;
    }

    // What the room broadcasts must be what the host ran: one slot per player, the bad order already demoted. A peer
    // that replayed the submitted list instead would run a different world and hash differently at a later frame.
    if (!TestEqual(TEXT("The applied list keeps one slot per player"), Applied.Num(), Players.Num()))
    {
        return false;
    }
    TestEqual(TEXT("The good slot runs as submitted"), Applied[0].Type, EAkUGCRpgNetCommandType::NoOp);
    TestEqual(TEXT("The bad slot is demoted to NoOp"), Applied[1].Type, EAkUGCRpgNetCommandType::NoOp);
    TestEqual(TEXT("...on the same frame"), Applied[1].Frame, Bad.Frame);
    TestEqual(TEXT("...for the same player"), Applied[1].Player, Players[1]);
    TestTrue(TEXT("...and drops the unusable actor"), Applied[1].Actor.IsNone());

    // The broadcast path is exactly this list serialised per slot, so it has to survive the codec the peers use.
    for (const FAkUGCRpgNetCommand& Command : Applied)
    {
        FString Json;
        if (!TestTrue(TEXT("The applied command serialises"), FAkUGCRpgNetCommandCodec::Serialize(Command, Json, &Error)))
        {
            AddError(Error);
            return false;
        }
        FAkUGCRpgNetCommand Decoded;
        if (!TestTrue(TEXT("...and decodes on the peer"), FAkUGCRpgNetCommandCodec::Deserialize(Json, Decoded, &Error)))
        {
            AddError(Error);
            return false;
        }
        TestEqual(TEXT("The peer sees the demoted type"), Decoded.Type, Command.Type);
        TestEqual(TEXT("...on the same frame"), Decoded.Frame, Command.Frame);
        TestEqual(TEXT("...for the same player"), Decoded.Player, Command.Player);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgCommandPrecisionTest,"AkUGC.Core.Rpg.CommandPrecision",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgCommandPrecisionTest::RunTest(const FString& Parameters)
{
    FString Error;
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession Session;
    if (!TestTrue(TEXT("The session configures"), Session.Configure(Players, 50, &Error)))
    {
        AddError(Error);
        return false;
    }

    // A destination with more precision than the wire carries: the authoring machine must not apply a different
    // number than the peers decode, or the two worlds steer at targets a hundredth apart and drift apart.
    FAkUGCRpgNetCommand Command;
    Command.Frame = Session.GetFrame();
    Command.Player = Players[0];
    Command.Type = EAkUGCRpgNetCommandType::OrderMove;
    Command.Actor = FName(TEXT("hero"));
    Command.Location = FVector(623.4412, -69.5312, 0.0049);
    if (!TestTrue(TEXT("The move is accepted"), Session.SubmitCommand(Command, &Error)))
    {
        AddError(Error);
        return false;
    }

    // The frame only reads back once every slot has decided; the guest idles.
    FAkUGCRpgNetCommand Idle;
    Idle.Frame = Session.GetFrame();
    Idle.Player = Players[1];
    Idle.Type = EAkUGCRpgNetCommandType::NoOp;
    TestTrue(TEXT("The idle command is accepted"), Session.SubmitCommand(Idle, &Error));

    TArray<FAkUGCRpgNetCommand> Stored;
    if (!TestTrue(TEXT("The frame can be read back"), Session.GetFrameCommands(Session.GetFrame(), Stored, &Error)))
    {
        AddError(Error);
        return false;
    }
    if (!TestEqual(TEXT("The frame has one slot per player"), Stored.Num(), Players.Num()))
    {
        return false;
    }
    TestEqual(TEXT("The destination is snapped to wire precision"), Stored[0].Location.X, 623.44);
    TestEqual(TEXT("...on Y too"), Stored[0].Location.Y, -69.53);
    TestEqual(TEXT("...and Z"), Stored[0].Location.Z, 0.0);

    // A round trip through the codec must leave the stored command untouched: that is what "canonical" means.
    FString Json;
    if (!TestTrue(TEXT("The stored command serialises"), FAkUGCRpgNetCommandCodec::Serialize(Stored[0], Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgNetCommand Decoded;
    if (!TestTrue(TEXT("...and decodes"), FAkUGCRpgNetCommandCodec::Deserialize(Json, Decoded, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The peer decodes the very same destination"), Decoded.Location.Equals(Stored[0].Location, 0.0));
    FString Reserialised;
    TestTrue(TEXT("...which serialises back to the same text"),
        FAkUGCRpgNetCommandCodec::Serialize(Decoded, Reserialised, &Error) && Reserialised == Json);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLinkTransitionsTest,"AkUGC.Core.Rpg.LinkTransitions",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLinkTransitionsTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgClientLink Link;
    TestEqual(TEXT("A fresh link has no history"), Link.GetTransitions().Num(), 0);
    TestEqual(TEXT("...and no sequence yet"), Link.GetTransitionSequence(), -1);

    Link.Begin(0.0);
    TestEqual(TEXT("Joining a room is a transition"), Link.GetTransitions().Num(), 1);
    TestEqual(TEXT("...to Live"), Link.GetTransitions()[0].Phase, EAkUGCRpgLinkPhase::Live);

    // The bug this history exists for: a phase the player really went through must stay visible even if whoever reads
    // the link only samples it later, after the phase is over.
    Link.NoteKicked(TEXT("host timed out"));
    Link.NoteRejoinRequested(1.0);
    Link.NoteRejoinFailed(TEXT("rejoin refused"));
    TestEqual(TEXT("Kick, retry and refusal are three transitions"), Link.GetTransitions().Num(), 4);
    TestEqual(TEXT("The kick is in the history"), Link.GetTransitions()[1].Phase, EAkUGCRpgLinkPhase::Kicked);
    TestEqual(TEXT("...with the reason the player was given"), Link.GetTransitions()[1].Reason,
        FString(TEXT("host timed out")));
    TestEqual(TEXT("The retry is in the history"), Link.GetTransitions()[2].Phase, EAkUGCRpgLinkPhase::Rejoining);
    TestEqual(TEXT("The refusal is back to Kicked"), Link.GetTransitions()[3].Phase, EAkUGCRpgLinkPhase::Kicked);
    TestEqual(TEXT("The current phase agrees with the last transition"), Link.GetPhase(),
        EAkUGCRpgLinkPhase::Kicked);
    TestEqual(TEXT("The sequence counts every transition"), Link.GetTransitionSequence(), 3);

    // A cursor sees only what it has not seen: that is how a HUD or a probe logs every phase once.
    TArray<FAkUGCRpgLinkTransition> Fresh;
    TestEqual(TEXT("A cursor at the head sees nothing"), Link.CollectTransitions(3, Fresh), 0);
    TestEqual(TEXT("A cursor behind sees the rest"), Link.CollectTransitions(1, Fresh), 2);
    TestEqual(TEXT("...oldest first"), Fresh[0].Sequence, 2);
    TestEqual(TEXT("...through the newest"), Fresh[1].Sequence, 3);

    // Re-stating the same phase *for the same reason* is not news; a link that kept appending would drown a reader in
    // duplicates. A new reason for the same phase is news, because the HUD text changes with it.
    const int32 BeforeRepeat = Link.GetTransitions().Num();
    Link.NoteKicked(TEXT("rejoin refused"));
    TestEqual(TEXT("A repeated phase and reason records nothing"), Link.GetTransitions().Num(), BeforeRepeat);
    TestTrue(TEXT("...but the kick is still counted"), Link.GetKicks() >= 2);
    Link.NoteKicked(TEXT("host timed out again"));
    TestEqual(TEXT("A new reason is recorded"), Link.GetTransitions().Num(), BeforeRepeat + 1);
    TestEqual(TEXT("...as the newest entry"), Link.GetTransitions().Last().Reason,
        FString(TEXT("host timed out again")));

    // Bounded history: a long, ugly match must not grow this without limit.
    for (int32 Cycle = 0; Cycle < 40; ++Cycle)
    {
        Link.NoteFrameApplied(static_cast<double>(Cycle));
        Link.NoteKicked(FString::Printf(TEXT("kick %d"), Cycle));
    }
    TestEqual(TEXT("The history is capped"), Link.GetTransitions().Num(), AkUGCRpgLinkLimits::MaxTransitions);
    TestEqual(TEXT("...keeping the newest entry"), Link.GetTransitions().Last().Phase, EAkUGCRpgLinkPhase::Kicked);
    TestEqual(TEXT("...whose sequence is the current one"), Link.GetTransitions().Last().Sequence,
        Link.GetTransitionSequence());

    // Reset is a new run, not a new phase: history starts empty again.
    Link.Reset();
    TestEqual(TEXT("Reset clears the history"), Link.GetTransitions().Num(), 0);
    TestEqual(TEXT("...and the sequence"), Link.GetTransitionSequence(), -1);
    return true;
}
#endif
