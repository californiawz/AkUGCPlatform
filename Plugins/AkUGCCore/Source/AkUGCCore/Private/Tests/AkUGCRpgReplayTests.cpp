#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgNetRoom.h"
#include "Rpg/AkUGCRpgPackage.h"
#include "Rpg/AkUGCRpgReplay.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgReplayTestsPrivate
{
    FAkUGCRpgPlayerDefinition Player(const TCHAR* Id, int32 Team, EAkUGCRpgPlayerControl Control)
    {
        FAkUGCRpgPlayerDefinition P;
        P.Id = Id;
        P.DisplayName = Id;
        P.Team = Team;
        P.Control = Control;
        return P;
    }

    FAkUGCRpgEntityDefinition Entity(const TCHAR* Id, const TCHAR* UnitId, FName Owner, FVector Location)
    {
        FAkUGCRpgEntityDefinition E;
        E.Id = Id;
        E.UnitId = UnitId;
        E.Owner = Owner;
        E.Location = Location;
        return E;
    }

    FAkUGCRpgDocument DuelDocument()
    {
        FAkUGCRpgDocument D = FAkUGCRpgDocumentCodec::CreateExample();
        D.Triggers.Reset();
        D.Quests.Reset();
        D.Dialogs.Reset();
        D.Players = {
            Player(TEXT("player_1"), 0, EAkUGCRpgPlayerControl::Human),
            Player(TEXT("player_2"), 1, EAkUGCRpgPlayerControl::Human) };
        D.Entities = {
            Entity(TEXT("hero_1"), TEXT("hero_unit"), TEXT("player_1"), FVector(0.0, 0.0, 0.0)),
            Entity(TEXT("hero_2"), TEXT("hero_unit"), TEXT("player_2"), FVector(0.0, 400.0, 0.0)) };
        return D;
    }

    TArray<FName> DuelSlots()
    {
        return { FName(TEXT("player_1")), FName(TEXT("player_2")) };
    }

    FString CommandJson(int32 Frame, const TCHAR* PlayerId, EAkUGCRpgNetCommandType Type, FName Actor = NAME_None,
        FVector Location = FVector::ZeroVector)
    {
        FAkUGCRpgNetCommand C;
        C.Frame = Frame;
        C.Player = PlayerId;
        C.Type = Type;
        C.Actor = Actor;
        C.Location = Location;
        FString Json;
        FAkUGCRpgNetCommandCodec::Serialize(C, Json, nullptr);
        return Json;
    }

    bool StartRuntime(const FAkUGCRpgDocument& Document, FAkUGCRpgRuntime& Runtime, FString& Error)
    {
        return Runtime.Load(Document, &Error) && Runtime.Start(&Error);
    }

    FString DocumentHash(const FAkUGCRpgDocument& Document, FString& OutJson)
    {
        FString Error;
        FString Json;
        if (!FAkUGCRpgDocumentCodec::ToJson(Document, Json, &Error))
        {
            return FString();
        }
        OutJson = Json;
        return FAkUGCRpgPackageCodec::ComputeContentHash(Json, &Error);
    }
}

/**
 * A match plays, gets archived, and replays to the same state.
 *
 * This is the whole contract of a replay: the file holds commands only, so a successful playback means the
 * simulation is still deterministic and the file is not a screenshot of stale state.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgReplayRoundTripTest,"AkUGC.Core.Rpg.ReplayRoundTrip",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgReplayRoundTripTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgReplayTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FString DocumentJson;
    const FString MapHash = DocumentHash(Document, DocumentJson);
    if (!TestFalse(TEXT("The map has a content hash"), MapHash.IsEmpty()))
    {
        return false;
    }

    FAkUGCRpgRuntime Host;
    if (!TestTrue(TEXT("Start host runtime"), StartRuntime(Document, Host, Error)))
    {
        AddError(Error);
        return false;
    }

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomSlot Slot;
    TestTrue(TEXT("Configure room"), Relay.Configure(DuelSlots(), 50, 1.0, 3, &Error));
    TestTrue(TEXT("Join host seat"), Relay.Join(10, Slot, &Error));
    TestTrue(TEXT("Join guest seat"), Relay.Join(20, Slot, &Error));

    FAkUGCRpgReplayRecorder Recorder;
    TestTrue(TEXT("Start recording"), Recorder.Begin(DuelSlots(), MapHash, 50, &Error));

    // Three frames of real play: each peer moves its own hero, so the final state depends on the command list.
    for (int32 Index = 0; Index < 3; ++Index)
    {
        const int32 Frame = Relay.GetSession().GetFrame();
        TestTrue(TEXT("Host submits"), Relay.Submit(10,
            CommandJson(Frame, TEXT("player_1"), EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_1"),
                FVector(100.0 * (Index + 1), 0.0, 0.0)), &Error));
        TestTrue(TEXT("Guest submits"), Relay.Submit(20,
            CommandJson(Frame, TEXT("player_2"), EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_2"),
                FVector(0.0, 400.0 - 50.0 * (Index + 1), 0.0)), &Error));
        TArray<FAkUGCRpgRoomFrame> Frames;
        TestTrue(TEXT("Tick"), Relay.Tick(0.06, Host, Frames, &Error));
        TestTrue(TEXT("A frame was released"), Frames.Num() >= 1);
        TestTrue(TEXT("Recorded"), Recorder.AppendAll(Frames, &Error));
    }
    TestEqual(TEXT("Recorder captured every released frame"), Recorder.GetFrameCount(), Relay.GetReleasedFrames());

    const FString FinalHash = Relay.GetSession().GetFrameHash();
    FAkUGCRpgReplay Replay;
    TestTrue(TEXT("Finish the log"), Recorder.Finish(FinalHash, Replay, &Error));
    TestEqual(TEXT("Header carries the frame count"), Replay.Header.FrameCount, Recorder.GetFrameCount());
    TestEqual(TEXT("Header carries the map hash"), Replay.Header.MapHash, MapHash);
    TestFalse(TEXT("Recording stopped"), Recorder.IsRecording());

    const FString Path = FAkUGCRpgReplay::ReplayDirectory() / TEXT("AutomationReplayRoundTrip.rpgrep.json");
    TestTrue(TEXT("Save the replay"), FAkUGCRpgReplay::SaveFile(Replay, Path, &Error));

    FAkUGCRpgReplay Loaded;
    TestTrue(TEXT("Load the replay"), FAkUGCRpgReplay::LoadFile(Path, Loaded, &Error));
    TestEqual(TEXT("Reloaded frame count"), Loaded.Frames.Num(), Replay.Frames.Num());

    TArray<FString> Hashes;
    TestTrue(TEXT("Playback runs"), Loaded.Playback(Document, Hashes, &Error));
    TestEqual(TEXT("One hash per frame"), Hashes.Num(), Loaded.Frames.Num());
    for (int32 Index = 0; Index < Hashes.Num(); ++Index)
    {
        FString HostHash;
        TestTrue(TEXT("Host remembers that frame"), Relay.FindHostHash(Index, HostHash));
        TestEqual(TEXT("Replay reproduces the host's frame hash"), Hashes[Index], HostHash);
    }
    TestTrue(TEXT("Verified against the recorded final hash"), Loaded.VerifyPlayback(Document, &Error));

    // A single edited command must break verification instead of quietly replaying a different match.
    FAkUGCRpgReplay Tampered = Loaded;
    TestTrue(TEXT("Tampering keeps the file structurally valid"), Tampered.Validate(&Error));
    Tampered.Frames[1].Commands[1] = CommandJson(1, TEXT("player_2"), EAkUGCRpgNetCommandType::OrderMove,
        TEXT("hero_2"), FVector(999.0, 999.0, 0.0));
    TestFalse(TEXT("An edited command fails verification"), Tampered.VerifyPlayback(Document, &Error));
    TestFalse(TEXT("And the failure is reported"), Error.IsEmpty());

    // Replaying a log onto a different map is an error, not a wrong answer.
    FAkUGCRpgDocument OtherMap = Document;
    OtherMap.Entities[0].Location = FVector(0.0, 0.0, 120.0);
    Error.Reset();
    TArray<FString> OtherHashes;
    TestFalse(TEXT("A different map refuses the log"), Loaded.Playback(OtherMap, OtherHashes, &Error));
    TestTrue(TEXT("Refusal names the map hashes"), Error.Contains(TEXT("recorded on map")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgReplayRecorderGuardTest,"AkUGC.Core.Rpg.ReplayRecorderGuard",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgReplayRecorderGuardTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgReplayTestsPrivate;
    FString Error;

    FAkUGCRpgReplayRecorder Recorder;
    FAkUGCRpgRoomFrame Frame;
    Frame.Frame = 0;
    Frame.Commands = { CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp),
        CommandJson(0, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp) };
    FAkUGCRpgReplay Scratch;
    TestFalse(TEXT("An idle recorder refuses frames"), Recorder.Append(Frame, &Error));
    TestFalse(TEXT("An idle recorder cannot finish"), Recorder.Finish(TEXT("abc"), Scratch, &Error));
    TestFalse(TEXT("Recording needs a seat"), Recorder.Begin({}, TEXT("hash"), 50, &Error));
    TestFalse(TEXT("Recording needs a positive frame length"), Recorder.Begin(DuelSlots(), TEXT("hash"), 0, &Error));
    TestTrue(TEXT("Start a log"), Recorder.Begin(DuelSlots(), TEXT("hash"), 50, &Error));

    FAkUGCRpgRoomFrame Skipped = Frame;
    Skipped.Frame = 1;
    Skipped.Commands = { CommandJson(1, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp),
        CommandJson(1, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp) };
    TestFalse(TEXT("A skipped frame is refused"), Recorder.Append(Skipped, &Error));
    TestTrue(TEXT("Refusal names the expected frame"), Error.Contains(TEXT("expected frame 0")));

    FAkUGCRpgRoomFrame WrongSlots = Frame;
    WrongSlots.Commands = { CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp) };
    TestFalse(TEXT("A frame with the wrong command count is refused"), Recorder.Append(WrongSlots, &Error));

    TestTrue(TEXT("Append frame 0"), Recorder.Append(Frame, &Error));
    FAkUGCRpgReplay Out;
    TestFalse(TEXT("Finishing without a hash is refused"), Recorder.Finish(FString(), Out, &Error));
    TestEqual(TEXT("Frame count tracks appends"), Recorder.GetFrameCount(), 1);
    TestTrue(TEXT("Finish with a hash"), Recorder.Finish(TEXT("deadbeef"), Out, &Error));
    TestEqual(TEXT("Finished replay keeps the frames"), Out.Frames.Num(), 1);
    TestEqual(TEXT("Finished replay keeps the hash"), Out.Header.FinalHash, FString(TEXT("deadbeef")));
    Recorder.Reset();
    TestFalse(TEXT("A reset recorder is idle"), Recorder.IsRecording());
    TestEqual(TEXT("And holds no replay"), Recorder.GetReplay().Frames.Num(), 0);

    // Serialization refuses a log whose header disagrees with its frames.
    FAkUGCRpgReplay Broken = Out;
    Broken.Header.FrameCount = 3;
    FString Json;
    TestFalse(TEXT("A lying header never serializes"), FAkUGCRpgReplay::Serialize(Broken, Json, &Error));
    TestTrue(TEXT("A clean replay serializes"), FAkUGCRpgReplay::Serialize(Out, Json, &Error));
    FAkUGCRpgReplay Parsed;
    TestTrue(TEXT("And parses back"), FAkUGCRpgReplay::Deserialize(Json, Parsed, &Error));
    TestEqual(TEXT("Round trip keeps the final hash"), Parsed.Header.FinalHash, Out.Header.FinalHash);
    TestFalse(TEXT("Foreign JSON is refused"), FAkUGCRpgReplay::Deserialize(TEXT("{\"format\":\"other\"}"),
        Parsed, &Error));
    TestFalse(TEXT("A missing file is an error, not an empty replay"),
        FAkUGCRpgReplay::LoadFile(FAkUGCRpgReplay::ReplayDirectory() / TEXT("DoesNotExist.rpgrep.json"),
            Parsed, &Error));
    return true;
}

/** A dead seat comes back with its own units, and nobody else can take that seat while its owner is alive. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomReconnectTest,"AkUGC.Core.Rpg.RoomReconnect",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomReconnectTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgReplayTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Host;
    if (!TestTrue(TEXT("Start runtime"), StartRuntime(Document, Host, Error)))
    {
        AddError(Error);
        return false;
    }

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomSlot Slot;
    TestTrue(TEXT("Configure room"), Relay.Configure(DuelSlots(), 50, 0.5, 3, &Error));
    TestTrue(TEXT("Join host"), Relay.Join(10, Slot, &Error));
    TestTrue(TEXT("Join guest"), Relay.Join(20, Slot, &Error));

    FAkUGCRpgRoomSlot Reclaimed;
    TestFalse(TEXT("A live seat cannot be stolen"), Relay.Reconnect(30, TEXT("player_2"), Reclaimed, &Error));
    TestTrue(TEXT("Refusal explains why"), Error.Contains(TEXT("still connected")) || Error.Contains(TEXT("reclaim")));
    TestFalse(TEXT("A stranger is not a seat"), Relay.Reconnect(30, TEXT("player_9"), Reclaimed, &Error));
    TestTrue(TEXT("Refusal names the stranger"), Error.Contains(TEXT("not a seat")));

    // Silence the guest until the lag guard gives up on it.
    TArray<FAkUGCRpgRoomFrame> Frames;
    for (int32 Index = 0; Index < 4; ++Index)
    {
        Frames.Reset();
        Relay.SubmitHost(TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp, NAME_None, NAME_None, NAME_None,
            FVector::ZeroVector, 0, &Error);
        Relay.Tick(0.6, Host, Frames, &Error);
    }
    TestTrue(TEXT("Guest was dropped"), Relay.IsDropped(TEXT("player_2")));

    Error.Reset();
    TestTrue(TEXT("The dropped seat is reclaimed"), Relay.Reconnect(30, TEXT("player_2"), Reclaimed, &Error));
    TestEqual(TEXT("Reclaim keeps the slot index"), Reclaimed.Slot, 1);
    TestEqual(TEXT("Reclaim keeps the player"), Reclaimed.Player, FName(TEXT("player_2")));
    TestFalse(TEXT("The peer is trusted again"), Relay.IsDropped(TEXT("player_2")));
    TestEqual(TEXT("Timeout count is cleared"), Relay.GetTimeoutCount(TEXT("player_2")), 0);
    TestEqual(TEXT("The seat has one connection"), Relay.FindConnection(TEXT("player_2")), 30);
    TestTrue(TEXT("Reclaim is announced"),
        Relay.GetEvents().ContainsByPredicate([](const FAkUGCRpgRoomEvent& Event)
        { return Event.Type == EAkUGCRpgRoomEventType::PeerReconnected && Event.Slot == 1; }));
    TestEqual(TEXT("The room still has two peers"), Relay.GetConnectionCount(), 2);

    const int32 Frame = Relay.GetSession().GetFrame();
    TestTrue(TEXT("The reclaimed peer speaks again"), Relay.Submit(30,
        CommandJson(Frame, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Host speaks"), Relay.SubmitHost(TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp, NAME_None,
        NAME_None, NAME_None, FVector::ZeroVector, 0, &Error));
    Frames.Reset();
    TestTrue(TEXT("Tick"), Relay.Tick(0.05, Host, Frames, &Error));
    TestTrue(TEXT("The room advances with the reclaimed seat"), Frames.Num() >= 1);
    TestTrue(TEXT("The released frame carries the reclaimed peer's command"),
        Frames[0].Commands[1].Contains(TEXT("player_2")));
    return true;
}

/** Two peers on different builds of the same map must never start a match. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomMapHashTest,"AkUGC.Core.Rpg.RoomMapHash",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomMapHashTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgReplayTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FString DocumentJson;
    const FString MapHash = DocumentHash(Document, DocumentJson);

    FAkUGCRpgRoomClient Client;
    TestTrue(TEXT("Configure client"), Client.Configure(DuelSlots(), TEXT("player_2"), 50, &Error));
    TestFalse(TEXT("An unset local hash cannot be verified"), Client.VerifyMapHash(MapHash, &Error));
    TestTrue(TEXT("Refusal explains the missing hash"), Error.Contains(TEXT("local map hash")));

    Client.SetMapHash(MapHash);
    TestEqual(TEXT("The client remembers its hash"), Client.GetMapHash(), MapHash);
    TestTrue(TEXT("Same map is accepted"), Client.VerifyMapHash(MapHash, &Error));
    TestTrue(TEXT("Case never matters for hashes"), Client.VerifyMapHash(MapHash.ToUpper(), &Error));
    TestFalse(TEXT("A host without a hash is refused"), Client.VerifyMapHash(FString(), &Error));

    FAkUGCRpgDocument OtherMap = Document;
    OtherMap.Entities[1].Location = FVector(0.0, 500.0, 0.0);
    FString OtherJson;
    const FString OtherHash = DocumentHash(OtherMap, OtherJson);
    TestFalse(TEXT("A different map is refused"), Client.VerifyMapHash(OtherHash, &Error));
    TestTrue(TEXT("Refusal names both hashes"), Error.Contains(TEXT("map hash mismatch")));
    TestTrue(TEXT("Refusal shows the host hash"), Error.Contains(OtherHash));
    return true;
}
#endif
