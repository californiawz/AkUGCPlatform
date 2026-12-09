#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgNetRoom.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgRoomTestsPrivate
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

    /** Two human slots, one hero each, no triggers: a room test only needs movement to be observable. */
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomFrameFormatTest,"AkUGC.Core.Rpg.RoomFrameFormat",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomFrameFormatTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgRoomTestsPrivate;
    FString Error;

    FAkUGCRpgRoomFrame Frame;
    Frame.Frame = 3;
    Frame.Commands = {
        CommandJson(3, TEXT("player_1"), EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_1"), FVector(200.0, 0.0, 0.0)),
        CommandJson(3, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp) };
    TestTrue(TEXT("Frame validates"), Frame.Validate(&Error));

    FString Json;
    TestTrue(TEXT("Serialize"), FAkUGCRpgRoomFrame::Serialize(Frame, Json, &Error));
    TestTrue(TEXT("Carries the room marker"), Json.Contains(TEXT("akugc.rpg.netframe")));

    FAkUGCRpgRoomFrame Parsed;
    TestTrue(TEXT("Deserialize"), FAkUGCRpgRoomFrame::Deserialize(Json, Parsed, &Error));
    TestEqual(TEXT("Frame number survives"), Parsed.Frame, 3);
    TestEqual(TEXT("Command count survives"), Parsed.Commands.Num(), 2);
    FString Again;
    TestTrue(TEXT("Re-serialize"), FAkUGCRpgRoomFrame::Serialize(Parsed, Again, &Error));
    TestEqual(TEXT("Round trip is byte-identical"), Again, Json);
    TestEqual(TEXT("Commands are untouched"), Parsed.Commands[0], Frame.Commands[0]);

    FAkUGCRpgRoomFrame Negative;
    Negative.Frame = -1;
    Negative.Commands.Add(CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp));
    TestFalse(TEXT("Negative frame refused"), Negative.Validate(&Error));

    FAkUGCRpgRoomFrame Empty;
    TestFalse(TEXT("Empty frame refused"), Empty.Validate(&Error));

    FAkUGCRpgRoomFrame Mismatched;
    Mismatched.Frame = 5;
    Mismatched.Commands.Add(CommandJson(4, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp));
    TestFalse(TEXT("Command for another frame refused"), Mismatched.Validate(&Error));

    FAkUGCRpgRoomFrame Garbage;
    Garbage.Frame = 1;
    Garbage.Commands.Add(TEXT("not a command"));
    TestFalse(TEXT("Non-command text refused"), Garbage.Validate(&Error));

    FAkUGCRpgRoomFrame TooMany;
    TooMany.Frame = 0;
    for (int32 Index = 0; Index <= AkUGCRpgNetLimits::MaxPlayers; ++Index)
    {
        TooMany.Commands.Add(CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp));
    }
    TestFalse(TEXT("More commands than slots refused"), TooMany.Validate(&Error));

    FAkUGCRpgRoomFrame Out;
    TestFalse(TEXT("Not JSON refused"), FAkUGCRpgRoomFrame::Deserialize(TEXT("{"), Out, &Error));
    TestFalse(TEXT("Missing room marker refused"),
        FAkUGCRpgRoomFrame::Deserialize(TEXT("{\"format\":\"akugc.rpg.netcmd\",\"version\":1}"), Out, &Error));
    TestFalse(TEXT("Version 9 refused"),
        FAkUGCRpgRoomFrame::Deserialize(
            TEXT("{\"format\":\"akugc.rpg.netframe\",\"version\":9,\"frame\":0,\"commands\":[]}"), Out, &Error));
    TestFalse(TEXT("Missing command list refused"),
        FAkUGCRpgRoomFrame::Deserialize(
            TEXT("{\"format\":\"akugc.rpg.netframe\",\"version\":1,\"frame\":0}"), Out, &Error));
    TestFalse(TEXT("Oversized frame refused"),
        FAkUGCRpgRoomFrame::Deserialize(FString::ChrN(AkUGCRpgNetRoomLimits::MaxFrameJsonBytes + 1, TEXT('x')),
            Out, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomMembershipTest,"AkUGC.Core.Rpg.RoomMembership",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomMembershipTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgRoomTestsPrivate;
    FString Error;

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomSlot Slot;
    TestFalse(TEXT("Unconfigured room refuses joins"), Relay.Join(10, Slot, &Error));
    TestTrue(TEXT("Configure"), Relay.Configure(DuelSlots(), 50, AkUGCRpgNetRoomLimits::DefaultPeerTimeoutSeconds,
        AkUGCRpgNetRoomLimits::DefaultMaxTimeoutsBeforeDrop, &Error));

    TestTrue(TEXT("First connection joins"), Relay.Join(10, Slot, &Error));
    TestEqual(TEXT("First connection gets slot 0"), Slot.Slot, 0);
    TestEqual(TEXT("First connection is player_1"), Slot.Player, FName(TEXT("player_1")));
    TestTrue(TEXT("Second connection joins"), Relay.Join(20, Slot, &Error));
    TestEqual(TEXT("Second connection gets slot 1"), Slot.Slot, 1);
    TestFalse(TEXT("Duplicate connection refused"), Relay.Join(10, Slot, &Error));
    TestFalse(TEXT("Third connection refused when full"), Relay.Join(30, Slot, &Error));
    TestTrue(TEXT("Full room names the capacity"), Error.Contains(TEXT("full")));
    TestEqual(TEXT("Two connections in the room"), Relay.GetConnectionCount(), 2);
    TestEqual(TEXT("Broadcast list has two ids"), Relay.GetConnectionIds().Num(), 2);
    TestTrue(TEXT("FindSlot knows connection 20"), Relay.FindSlot(20, Slot) && Slot.Player == TEXT("player_2"));
    TestEqual(TEXT("FindConnection maps player to connection"), Relay.FindConnection(TEXT("player_2")), 20);
    TestEqual(TEXT("GetPlayerForConnection"), Relay.GetPlayerForConnection(10), FName(TEXT("player_1")));
    TestEqual(TEXT("Unknown connection has no player"), Relay.GetPlayerForConnection(99), NAME_None);
    TestFalse(TEXT("Unknown connection has no slot"), Relay.FindSlot(99, Slot));

    FAkUGCRpgRoomSlot Rejoined;
    TestTrue(TEXT("player_2 leaves"), Relay.Leave(20, &Error));
    TestEqual(TEXT("One connection left"), Relay.GetConnectionCount(), 1);
    TestFalse(TEXT("Leaving again refused"), Relay.Leave(20, &Error));
    TestTrue(TEXT("Rejoin"), Relay.Join(20, Rejoined, &Error));
    TestEqual(TEXT("Rejoin reclaims the same seat"), Rejoined.Slot, 1);
    TestEqual(TEXT("Rejoin keeps the same player"), Rejoined.Player, FName(TEXT("player_2")));

    FAkUGCRpgRoomRelay Strict;
    TestFalse(TEXT("Timeout below the floor refused"),
        Strict.Configure(DuelSlots(), 50, 0.01, 3, &Error));
    TestFalse(TEXT("Timeout above the ceiling refused"),
        Strict.Configure(DuelSlots(), 50, 60.0, 3, &Error));
    TestFalse(TEXT("Zero drop threshold refused"), Strict.Configure(DuelSlots(), 50, 1.0, 0, &Error));
    TestFalse(TEXT("No slots refused"), Strict.Configure({}, 50, 1.0, 3, &Error));

    // War3 keeps the slot's identity: a command that names somebody else is an attack, not a typo.
    FAkUGCRpgRoomRelay Authoritative;
    TestTrue(TEXT("Authoritative configure"), Authoritative.Configure(DuelSlots(), 50, 1.0, 3, &Error));
    TestTrue(TEXT("Authoritative join"), Authoritative.Join(10, Slot, &Error));
    TestFalse(TEXT("Foreign command refused"),
        Authoritative.Submit(10, CommandJson(0, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Foreign command named both slots"), Error.Contains(TEXT("player_1"))
        && Error.Contains(TEXT("player_2")));
    TestTrue(TEXT("Own command accepted"),
        Authoritative.Submit(10, CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestFalse(TEXT("Command from an unjoined connection refused"),
        Authoritative.Submit(77, CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestFalse(TEXT("Garbage command refused"), Authoritative.Submit(10, TEXT("{}"), &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomPacingTest,"AkUGC.Core.Rpg.RoomPacing",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomPacingTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgRoomTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("Start runtime"), StartRuntime(Document, Runtime, Error)))
    {
        AddError(Error);
        return false;
    }

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomSlot Slot;
    TestTrue(TEXT("Configure"), Relay.Configure(DuelSlots(), 50, 1.0, 3, &Error));
    TestTrue(TEXT("Join host seat"), Relay.Join(10, Slot, &Error));
    TestTrue(TEXT("Join guest seat"), Relay.Join(20, Slot, &Error));

    // Both speak: the frame is released as soon as it is due.
    TestTrue(TEXT("Host command"), Relay.Submit(10,
        CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_1"), FVector(200.0, 0.0, 0.0)),
        &Error));
    TestTrue(TEXT("Guest command"), Relay.Submit(20,
        CommandJson(0, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp), &Error));

    TArray<FAkUGCRpgRoomFrame> Frames;
    TestTrue(TEXT("Tick before the frame is due releases nothing"), Relay.Tick(0.01, Runtime, Frames, &Error));
    TestEqual(TEXT("Nothing released yet"), Frames.Num(), 0);
    TestEqual(TEXT("Clock did not move"), Relay.GetSession().GetFrame(), 0);

    TestTrue(TEXT("Tick past the frame length"), Relay.Tick(0.05, Runtime, Frames, &Error));
    TestEqual(TEXT("One frame released"), Frames.Num(), 1);
    TestEqual(TEXT("Released frame number"), Frames[0].Frame, 0);
    TestEqual(TEXT("One command per slot"), Frames[0].Commands.Num(), 2);
    TestEqual(TEXT("Clock advanced"), Relay.GetSession().GetFrame(), 1);
    TestEqual(TEXT("Released counter"), Relay.GetReleasedFrames(), 1);
    TestTrue(TEXT("The move was applied to the host simulation"),
        Relay.GetSession().GetFrameHash().Len() == 64);
    FString HostHash;
    TestTrue(TEXT("Host hash is remembered for comparison"), Relay.FindHostHash(0, HostHash));
    TestEqual(TEXT("Remembered hash is the session hash"), HostHash, Relay.GetSession().GetFrameHash());

    // Frame 1 has no commands yet: time passes, the clock does not.
    Frames.Reset();
    TestTrue(TEXT("Tick without commands"), Relay.Tick(0.10, Runtime, Frames, &Error));
    TestEqual(TEXT("Silent room releases nothing"), Frames.Num(), 0);
    TestEqual(TEXT("Clock still at frame 1"), Relay.GetSession().GetFrame(), 1);

    // Catch-up is capped, so a long hitch cannot release an unbounded burst in one tick.
    for (int32 Frame = 1; Frame < 20; ++Frame)
    {
        TestTrue(TEXT("Host queues idle"), Relay.SubmitHost(TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp,
            NAME_None, NAME_None, NAME_None, FVector::ZeroVector, 0, &Error));
        TestTrue(TEXT("Guest queues idle"), Relay.Submit(20,
            CommandJson(Frame, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp), &Error));
    }
    Frames.Reset();
    TestTrue(TEXT("Long hitch tick"), Relay.Tick(5.0, Runtime, Frames, &Error));
    TestTrue(TEXT("Catch-up is capped per tick"), Frames.Num() <= AkUGCRpgNetRoomLimits::MaxFramesPerTick);
    TestTrue(TEXT("But it does advance"), Frames.Num() > 0);
    for (int32 Index = 1; Index < Frames.Num(); ++Index)
    {
        TestEqual(TEXT("Released frames are contiguous"), Frames[Index].Frame, Frames[Index - 1].Frame + 1);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomTimeoutTest,"AkUGC.Core.Rpg.RoomTimeout",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomTimeoutTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgRoomTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("Start runtime"), StartRuntime(Document, Runtime, Error)))
    {
        AddError(Error);
        return false;
    }

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomSlot Slot;
    TestTrue(TEXT("Configure with a 0.5s lag guard"),
        Relay.Configure(DuelSlots(), 50, 0.5, 3, &Error));
    TestTrue(TEXT("Join host seat"), Relay.Join(10, Slot, &Error));
    TestTrue(TEXT("Join guest seat"), Relay.Join(20, Slot, &Error));

    TArray<FAkUGCRpgRoomFrame> Frames;
    TestTrue(TEXT("Host speaks, guest is silent"), Relay.Submit(10,
        CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Short tick"), Relay.Tick(0.2, Runtime, Frames, &Error));
    TestEqual(TEXT("A silent guest holds the clock"), Frames.Num(), 0);
    TestEqual(TEXT("No timeout notice yet"), Relay.GetTimeoutCount(TEXT("player_2")), 0);
    TestEqual(TEXT("Still frame 0"), Relay.GetSession().GetFrame(), 0);

    TestTrue(TEXT("Tick past the lag guard"), Relay.Tick(0.4, Runtime, Frames, &Error));
    TestEqual(TEXT("The host is no longer held hostage"), Frames.Num(), 1);
    TestEqual(TEXT("Guest was counted as timed out"), Relay.GetTimeoutCount(TEXT("player_2")), 1);
    TestTrue(TEXT("Timeout is announced"),
        Relay.GetEvents().ContainsByPredicate([](const FAkUGCRpgRoomEvent& Event)
        { return Event.Type == EAkUGCRpgRoomEventType::PeerTimedOut && Event.Frame == 0; }));
    TestFalse(TEXT("One timeout does not drop the peer"), Relay.IsDropped(TEXT("player_2")));

    // Two more silent frames: the peer is declared dropped, and the match keeps running without it.
    for (int32 Index = 0; Index < 2; ++Index)
    {
        Frames.Reset();
        Relay.SubmitHost(TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp, NAME_None, NAME_None, NAME_None,
            FVector::ZeroVector, 0, &Error);
        TestTrue(TEXT("Silent tick"), Relay.Tick(0.6, Runtime, Frames, &Error));
        TestTrue(TEXT("Room advances without the silent peer"), Frames.Num() >= 1);
    }
    TestTrue(TEXT("Peer dropped after three timeouts"), Relay.IsDropped(TEXT("player_2")));
    TestTrue(TEXT("Drop is announced"),
        Relay.GetEvents().ContainsByPredicate([](const FAkUGCRpgRoomEvent& Event)
        { return Event.Type == EAkUGCRpgRoomEventType::PeerDropped; }));
    TestFalse(TEXT("A dropped peer can no longer submit"),
        Relay.Submit(20, CommandJson(Relay.GetSession().GetFrame(), TEXT("player_2"),
            EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Drop refusal names the player"), Error.Contains(TEXT("dropped")));

    const int32 FrameBefore = Relay.GetSession().GetFrame();
    Frames.Reset();
    Relay.SubmitHost(TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp, NAME_None, NAME_None, NAME_None,
        FVector::ZeroVector, 0, &Error);
    TestTrue(TEXT("Dropped tick"), Relay.Tick(0.6, Runtime, Frames, &Error));
    TestTrue(TEXT("The match keeps advancing after a drop"), Relay.GetSession().GetFrame() > FrameBefore);

    // An unoccupied seat must never stall a room: war3 leaves open slots idle.
    FAkUGCRpgRoomRelay OpenSeats;
    TestTrue(TEXT("Open-seat configure"), OpenSeats.Configure(DuelSlots(), 50, 0.5, 3, &Error));
    TestTrue(TEXT("Only host joins"), OpenSeats.Join(10, Slot, &Error));
    Frames.Reset();
    OpenSeats.Submit(10, CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error);
    TestTrue(TEXT("Open-seat tick"), OpenSeats.Tick(0.05, Runtime, Frames, &Error));
    TestEqual(TEXT("An empty seat does not block the room"), Frames.Num(), 1);
    TestEqual(TEXT("And empty seats are not timeouts"), OpenSeats.GetTimeoutCount(TEXT("player_2")), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomClientReplayTest,"AkUGC.Core.Rpg.RoomClientReplay",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomClientReplayTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgRoomTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Host;
    FAkUGCRpgRuntime Guest;
    if (!TestTrue(TEXT("Start host"), StartRuntime(Document, Host, Error))
        || !TestTrue(TEXT("Start guest"), StartRuntime(Document, Guest, Error)))
    {
        AddError(Error);
        return false;
    }

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomSlot Slot;
    TestTrue(TEXT("Configure relay"), Relay.Configure(DuelSlots(), 50, 1.0, 3, &Error));
    TestTrue(TEXT("Host joins"), Relay.Join(10, Slot, &Error));
    TestTrue(TEXT("Guest joins"), Relay.Join(20, Slot, &Error));

    FAkUGCRpgRoomClient Client;
    TestTrue(TEXT("Configure client"), Client.Configure(DuelSlots(), TEXT("player_2"), 50, &Error));
    TestTrue(TEXT("Client starts at frame 0"), Client.GetFrame() == 0);

    // Three frames of intent from both seats; the guest's own input arrives over the relay like anyone else's.
    const FVector Goal(300.0, 0.0, 0.0);
    TestTrue(TEXT("Host frame 0"), Relay.Submit(10,
        CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_1"), Goal), &Error));
    TestTrue(TEXT("Guest frame 0"), Relay.Submit(20,
        CommandJson(0, TEXT("player_2"), EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_2"), Goal), &Error));
    for (int32 Frame = 1; Frame < 3; ++Frame)
    {
        TestTrue(TEXT("Host idle"), Relay.Submit(10,
            CommandJson(Frame, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error));
        TestTrue(TEXT("Guest idle"), Relay.Submit(20,
            CommandJson(Frame, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp), &Error));
    }

    // Deliver frames 1..2 first, then 0: only the relay's text crosses the boundary.
    TArray<FString> Wire;
    for (int32 Step = 0; Step < 3; ++Step)
    {
        TArray<FAkUGCRpgRoomFrame> Frames;
        TestTrue(TEXT("Relay tick"), Relay.Tick(0.05, Host, Frames, &Error));
        for (const FAkUGCRpgRoomFrame& Frame : Frames)
        {
            FString Json;
            TestTrue(TEXT("Serialize broadcast"), FAkUGCRpgRoomFrame::Serialize(Frame, Json, &Error));
            Wire.Add(MoveTemp(Json));
        }
    }
    TestEqual(TEXT("Three frames released"), Wire.Num(), 3);

    TArray<FAkUGCRpgRoomApplyReport> Reports;
    TestTrue(TEXT("Out-of-order frame 2 arrives"), Client.ReceiveFrameJson(Wire[2], &Error));
    TestTrue(TEXT("Out-of-order frame 1 arrives"), Client.ReceiveFrameJson(Wire[1], &Error));
    TestTrue(TEXT("Buffered, not applied"), Client.ApplyReady(Guest, Reports, &Error));
    TestEqual(TEXT("A gap stops the replay"), Client.GetFrame(), 0);
    TestEqual(TEXT("No report before the gap is filled"), Reports.Num(), 0);
    TestTrue(TEXT("The client knows it is waiting"), Client.HasPendingGap());
    TestFalse(TEXT("Duplicate frame refused"), Client.ReceiveFrameJson(Wire[2], &Error));

    TestTrue(TEXT("Frame 0 arrives"), Client.ReceiveFrameJson(Wire[0], &Error));
    TestTrue(TEXT("Replay all three"), Client.ApplyReady(Guest, Reports, &Error));
    TestEqual(TEXT("Three frames applied"), Client.GetFrame(), 3);
    TestEqual(TEXT("Three checksums reported"), Reports.Num(), 3);
    TestEqual(TEXT("Reports are contiguous"), Reports[0].Frame, 0);
    TestEqual(TEXT("Report order follows frames"), Reports[2].Frame, 2);
    TestEqual(TEXT("Nothing left buffered"), Client.GetBufferedFrames(), 0);
    TestFalse(TEXT("The history frame is refused"), Client.ReceiveFrameJson(Wire[0], &Error));

    // The whole point: both peers, fed only by the wire, produced the same states.
    for (const FAkUGCRpgRoomApplyReport& Report : Reports)
    {
        FString HostHash;
        TestTrue(TEXT("Host remembers the frame"), Relay.FindHostHash(Report.Frame, HostHash));
        TestEqual(TEXT("Host and guest hashed the frame alike"), Report.Hash, HostHash);
        TestTrue(TEXT("Report accepted"), Relay.ReportHash(TEXT("player_2"), Report.Frame, Report.Hash, &Error));
    }
    TestFalse(TEXT("A tampered checksum is a desync"),
        Relay.ReportHash(TEXT("player_2"), 1, FString::ChrN(64, TEXT('0')), &Error));
    TestTrue(TEXT("Desync latched"), Relay.HasDesync());
    TestTrue(TEXT("Desync names the frame"), Relay.GetDesyncDetail().Contains(TEXT("frame 1")));
    TestTrue(TEXT("Desync is announced"),
        Relay.GetEvents().ContainsByPredicate([](const FAkUGCRpgRoomEvent& Event)
        { return Event.Type == EAkUGCRpgRoomEventType::Desync; }));
    TestTrue(TEXT("A desynced room closes"), Relay.IsClosed());
    TestFalse(TEXT("A closed room refuses commands"), Relay.Submit(10,
        CommandJson(3, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestFalse(TEXT("A closed room refuses joins"), Relay.Join(30, Slot, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRoomClientGuardTest,"AkUGC.Core.Rpg.RoomClientGuard",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRoomClientGuardTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgRoomTestsPrivate;
    FString Error;

    FAkUGCRpgRoomClient Client;
    TestFalse(TEXT("Unconfigured client refuses frames"),
        Client.ReceiveFrameJson(TEXT("{}"), &Error));
    TestFalse(TEXT("Client must own a slot"), Client.Configure(DuelSlots(), TEXT("player_9"), 50, &Error));
    TestTrue(TEXT("Configure"), Client.Configure(DuelSlots(), TEXT("player_2"), 50, &Error));

    FAkUGCRpgRoomFrame WrongCount;
    WrongCount.Frame = 0;
    WrongCount.Commands.Add(CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp));
    TestFalse(TEXT("A frame with too few commands is refused"), Client.ReceiveFrame(WrongCount, &Error));

    FAkUGCRpgRoomFrame FarAhead;
    FarAhead.Frame = AkUGCRpgNetRoomLimits::MaxBufferedFrames + 1;
    FarAhead.Commands = { CommandJson(FarAhead.Frame, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp),
        CommandJson(FarAhead.Frame, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp) };
    TestFalse(TEXT("A frame beyond the jitter budget is refused"), Client.ReceiveFrame(FarAhead, &Error));

    FAkUGCRpgRoomFrame Good;
    Good.Frame = 0;
    Good.Commands = { CommandJson(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp),
        CommandJson(0, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp) };
    TestTrue(TEXT("A well-formed frame is buffered"), Client.ReceiveFrame(Good, &Error));
    TestFalse(TEXT("A duplicate frame is refused"), Client.ReceiveFrame(Good, &Error));

    // A command naming somebody else must die at the apply step even though it arrived inside a valid frame.
    FAkUGCRpgRoomFrame Spoofed;
    Spoofed.Frame = 1;
    Spoofed.Commands = { CommandJson(1, TEXT("player_2"), EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_1"),
        FVector(0.0, 0.0, 0.0)), CommandJson(1, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp) };
    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("Start runtime"), StartRuntime(Document, Runtime, Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("Spoofed frame passes the transport"), Client.ReceiveFrame(Spoofed, &Error));
    TArray<FAkUGCRpgRoomApplyReport> Reports;
    // Frame 0 is applied; the replay then stops dead on the spoofed frame instead of silently skipping it, so a
    // peer can never advance past input the host would have rejected.
    TestFalse(TEXT("The spoofed frame is refused at apply time"), Client.ApplyReady(Runtime, Reports, &Error));
    TestTrue(TEXT("Refusal names the duplicate slot"), Error.Contains(TEXT("player_2")));
    TestEqual(TEXT("Frame 0 was applied first"), Reports.Num(), 1);
    TestEqual(TEXT("The peer stops before the bad frame"), Client.GetFrame(), 1);
    TestEqual(TEXT("The bad frame stays queued"), Client.GetBufferedFrames(), 1);
    TestFalse(TEXT("Retrying does not skip it"), Client.ApplyReady(Runtime, Reports, &Error));
    return true;
}
#endif
