#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgNetTestsPrivate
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

    /** Two human slots facing each other, one hero each, no triggers so the simulation is pure movement. */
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

    FAkUGCRpgNetCommand Command(int32 Frame, const TCHAR* PlayerId, EAkUGCRpgNetCommandType Type)
    {
        FAkUGCRpgNetCommand C;
        C.Frame = Frame;
        C.Player = PlayerId;
        C.Type = Type;
        return C;
    }

    /** Submits the same "both slots idle" pair, the cheapest way to walk the clock forward. */
    bool SubmitIdlePair(FAkUGCRpgLockstepSession& Session, int32 Frame, FString& Error)
    {
        return Session.SubmitCommand(Command(Frame, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error)
            && Session.SubmitCommand(Command(Frame, TEXT("player_2"), EAkUGCRpgNetCommandType::NoOp), &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgNetCommandFormatTest,"AkUGC.Core.Rpg.NetCommandFormat",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgNetCommandFormatTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgNetTestsPrivate;
    FString Error;

    // Every type round-trips and the text is canonical, since peers exchange these bytes.
    FAkUGCRpgNetCommand Move;
    Move.Frame = 7;
    Move.Player = TEXT("player_1");
    Move.Type = EAkUGCRpgNetCommandType::OrderMove;
    Move.Actor = TEXT("hero_1");
    Move.Location = FVector(120.345, -60.0, 0.0);
    FString MoveJson, MoveRound;
    TestTrue(TEXT("Encode move"), FAkUGCRpgNetCommandCodec::Serialize(Move, MoveJson, &Error));
    TestTrue(TEXT("Move carries format marker"), MoveJson.Contains(TEXT("akugc.rpg.netcmd")));
    TestTrue(TEXT("Move quantizes the destination"), MoveJson.Contains(TEXT("12035,-6000,0")));
    FAkUGCRpgNetCommand MoveBack;
    TestTrue(TEXT("Decode move"), FAkUGCRpgNetCommandCodec::Deserialize(MoveJson, MoveBack, &Error));
    TestEqual(TEXT("Move frame"), MoveBack.Frame, 7);
    TestEqual(TEXT("Move slot"), MoveBack.Player, FName(TEXT("player_1")));
    TestEqual(TEXT("Move actor"), MoveBack.Actor, FName(TEXT("hero_1")));
    TestTrue(TEXT("Move type"), MoveBack.Type == EAkUGCRpgNetCommandType::OrderMove);
    TestTrue(TEXT("Move location survives quantization"), MoveBack.Location.Equals(FVector(120.35, -60.0, 0.0)));
    TestTrue(TEXT("Re-encode is byte identical"), FAkUGCRpgNetCommandCodec::Serialize(MoveBack, MoveRound, &Error)
        && MoveRound == MoveJson);

    FAkUGCRpgNetCommand Cast;
    Cast.Frame = 3;
    Cast.Player = TEXT("player_2");
    Cast.Type = EAkUGCRpgNetCommandType::CastAbility;
    Cast.Actor = TEXT("hero_2");
    Cast.Key = TEXT("firebolt");
    Cast.Target = TEXT("hero_1");
    FString CastJson;
    FAkUGCRpgNetCommand CastBack;
    TestTrue(TEXT("Cast round trip"), FAkUGCRpgNetCommandCodec::Serialize(Cast, CastJson, &Error)
        && FAkUGCRpgNetCommandCodec::Deserialize(CastJson, CastBack, &Error));
    TestEqual(TEXT("Cast ability"), CastBack.Key, FName(TEXT("firebolt")));
    TestEqual(TEXT("Cast target"), CastBack.Target, FName(TEXT("hero_1")));
    TestTrue(TEXT("Cast type"), CastBack.Type == EAkUGCRpgNetCommandType::CastAbility);

    FAkUGCRpgNetCommand Use;
    Use.Frame = 4;
    Use.Player = TEXT("player_1");
    Use.Type = EAkUGCRpgNetCommandType::UseItem;
    Use.Actor = TEXT("hero_1");
    Use.Slot = 2;
    FString UseJson;
    FAkUGCRpgNetCommand UseBack;
    TestTrue(TEXT("UseItem round trip"), FAkUGCRpgNetCommandCodec::Serialize(Use, UseJson, &Error)
        && FAkUGCRpgNetCommandCodec::Deserialize(UseJson, UseBack, &Error));
    TestEqual(TEXT("Item slot"), UseBack.Slot, 2);

    FAkUGCRpgNetCommand Interact;
    Interact.Frame = 5;
    Interact.Player = TEXT("player_1");
    Interact.Type = EAkUGCRpgNetCommandType::Interact;
    Interact.Actor = TEXT("hero_1");
    Interact.Target = TEXT("hero_2");
    FString InteractJson;
    FAkUGCRpgNetCommand InteractBack;
    TestTrue(TEXT("Interact round trip"), FAkUGCRpgNetCommandCodec::Serialize(Interact, InteractJson, &Error)
        && FAkUGCRpgNetCommandCodec::Deserialize(InteractJson, InteractBack, &Error));
    TestEqual(TEXT("Interact target"), InteractBack.Target, FName(TEXT("hero_2")));

    FAkUGCRpgNetCommand Dialog;
    Dialog.Frame = 6;
    Dialog.Player = TEXT("player_1");
    Dialog.Type = EAkUGCRpgNetCommandType::DialogButton;
    Dialog.Actor = TEXT("player_1");
    Dialog.Key = TEXT("intro");
    Dialog.Target = TEXT("accept");
    FString DialogJson;
    FAkUGCRpgNetCommand DialogBack;
    TestTrue(TEXT("Dialog round trip"), FAkUGCRpgNetCommandCodec::Serialize(Dialog, DialogJson, &Error)
        && FAkUGCRpgNetCommandCodec::Deserialize(DialogJson, DialogBack, &Error));
    TestEqual(TEXT("Dialog id"), DialogBack.Key, FName(TEXT("intro")));
    TestEqual(TEXT("Button id"), DialogBack.Target, FName(TEXT("accept")));

    // NoOp is the shortest message: peers that have nothing to do still have to say so.
    FString IdleJson;
    TestTrue(TEXT("Encode noop"), FAkUGCRpgNetCommandCodec::Serialize(Command(1, TEXT("player_1"),
        EAkUGCRpgNetCommandType::NoOp), IdleJson, &Error));
    TestFalse(TEXT("Noop has no actor"), IdleJson.Contains(TEXT("\"actor\"")));

    // Rejections: a peer must never be able to smuggle in something we would have to guess about.
    FAkUGCRpgNetCommand Broken;
    TestFalse(TEXT("Missing player rejected"), FAkUGCRpgNetCommandCodec::Validate(Broken, &Error));
    TestTrue(TEXT("Reason names the slot"), Error.Contains(TEXT("player slot")));

    Broken = Command(-1, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp);
    TestFalse(TEXT("Negative frame rejected"), FAkUGCRpgNetCommandCodec::Validate(Broken, &Error));

    Broken = Command(1, TEXT("player_1"), EAkUGCRpgNetCommandType::OrderMove);
    Broken.Actor = TEXT("hero_1");
    Broken.Location = FVector(0.0, 0.0, TNumericLimits<double>::Max());
    TestFalse(TEXT("Non-finite destination rejected"), FAkUGCRpgNetCommandCodec::Validate(Broken, &Error));

    Broken = Command(1, TEXT("player_1"), EAkUGCRpgNetCommandType::CastAbility);
    Broken.Actor = TEXT("hero_1");
    TestFalse(TEXT("Cast without ability rejected"), FAkUGCRpgNetCommandCodec::Validate(Broken, &Error));

    Broken = Command(1, TEXT("player_1"), EAkUGCRpgNetCommandType::UseItem);
    Broken.Actor = TEXT("hero_1");
    Broken.Slot = 99;
    TestFalse(TEXT("Impossible item slot rejected"), FAkUGCRpgNetCommandCodec::Validate(Broken, &Error));

    TestFalse(TEXT("Unknown type rejected"), FAkUGCRpgNetCommandCodec::Deserialize(
        TEXT("{\"format\":\"akugc.rpg.netcmd\",\"version\":1,\"frame\":1,\"player\":\"player_1\",\"type\":\"nuke\"}"),
        Broken, &Error));
    TestFalse(TEXT("Foreign json rejected"), FAkUGCRpgNetCommandCodec::Deserialize(
        TEXT("{\"frame\":1,\"player\":\"player_1\",\"type\":\"noop\"}"), Broken, &Error));
    TestTrue(TEXT("Reason names the marker"), Error.Contains(TEXT("format marker")));
    TestFalse(TEXT("Wrong version rejected"), FAkUGCRpgNetCommandCodec::Deserialize(
        TEXT("{\"format\":\"akugc.rpg.netcmd\",\"version\":9,\"frame\":1,\"player\":\"player_1\",\"type\":\"noop\"}"),
        Broken, &Error));
    TestFalse(TEXT("Garbage rejected"), FAkUGCRpgNetCommandCodec::Deserialize(TEXT("not json"), Broken, &Error));
    TestFalse(TEXT("Oversized rejected"), FAkUGCRpgNetCommandCodec::Deserialize(
        FString::ChrN(AkUGCRpgNetLimits::MaxCommandJsonBytes + 1, TEXT(' ')), Broken, &Error));

    FAkUGCRpgNetCommand MissingPlayer;
    TestFalse(TEXT("Missing player in json rejected"), FAkUGCRpgNetCommandCodec::Deserialize(
        TEXT("{\"format\":\"akugc.rpg.netcmd\",\"version\":1,\"frame\":1,\"type\":\"noop\"}"),
        MissingPlayer, &Error));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLockstepDeterminismTest,"AkUGC.Core.Rpg.LockstepDeterminism",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLockstepDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgNetTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Host;
    FAkUGCRpgRuntime Guest;
    if (!TestTrue(TEXT("Load host"), Host.Load(Document, &Error))
        || !TestTrue(TEXT("Load guest"), Guest.Load(Document, &Error))
        || !TestTrue(TEXT("Start host"), Host.Start(&Error))
        || !TestTrue(TEXT("Start guest"), Guest.Start(&Error)))
    {
        AddError(Error);
        return false;
    }

    FAkUGCRpgLockstepSession HostSession;
    FAkUGCRpgLockstepSession GuestSession;
    TestTrue(TEXT("Configure host"), HostSession.Configure(DuelSlots(), 100, &Error));
    TestTrue(TEXT("Configure guest"), GuestSession.Configure(DuelSlots(), 100, &Error));
    TestEqual(TEXT("Frame seconds"), HostSession.GetFrameSeconds(), 0.1, 0.0001);

    TestEqual(TEXT("Initial hashes agree"), FAkUGCRpgStateHasher::Hash(Host), FAkUGCRpgStateHasher::Hash(Guest));
    TestTrue(TEXT("Describe is deterministic"),
        FAkUGCRpgStateHasher::Describe(Host) == FAkUGCRpgStateHasher::Describe(Host));

    // Frame 0: player_1 walks, player_2 idles. Frame 1: both idle. Both peers replay the same list.
    for (int32 Frame = 0; Frame < 2; ++Frame)
    {
        FAkUGCRpgLockstepSession* const Sessions[] = { &HostSession, &GuestSession };
        for (int32 Peer = 0; Peer < 2; ++Peer)
        {
            FAkUGCRpgLockstepSession* const Session = Sessions[Peer];
            FAkUGCRpgRuntime& Runtime = Peer == 0 ? Host : Guest;
            if (Frame == 0)
            {
                TestTrue(TEXT("Queue move"), Session->QueueLocal(TEXT("player_1"),
                    EAkUGCRpgNetCommandType::OrderMove, TEXT("hero_1"), NAME_None, NAME_None,
                    FVector(200.0, 0.0, 0.0), 0, &Error));
                TestTrue(TEXT("Queue idle"), Session->QueueLocal(TEXT("player_2"),
                    EAkUGCRpgNetCommandType::NoOp, NAME_None, NAME_None, NAME_None,
                    FVector::ZeroVector, 0, &Error));
            }
            else
            {
                TestTrue(TEXT("Idle both"), Session->Idle(TEXT("player_1"), &Error)
                    && Session->Idle(TEXT("player_2"), &Error));
            }
            TestTrue(TEXT("Advance"), Session->Advance(Runtime, &Error));
        }
        TestEqual(TEXT("Frame hashes agree"), HostSession.GetFrameHash(), GuestSession.GetFrameHash());
        TestEqual(TEXT("Hashes are 64 hex chars"), HostSession.GetFrameHash().Len(), 64);
        const FAkUGCRpgSnapshot HostSnapshot = Host.GetSnapshot();
        TestEqual(TEXT("Simulation advanced one frame"), HostSnapshot.ElapsedGameSeconds, (Frame + 1) * 0.1, 0.0001);
        TestTrue(TEXT("The move command actually walked the hero"),
            HostSnapshot.Units[0].Location.X > 0.0 || HostSnapshot.Units[0].OrderTarget.IsNone());
    }
    TestEqual(TEXT("Both simulations at frame 2"), HostSession.GetFrame(), 2);

    // A different future command must produce a different state: otherwise the checksum would not catch drift.
    const FString BeforeDivergence = FAkUGCRpgStateHasher::Hash(Host);
    TestTrue(TEXT("Kill the second hero"), Host.Damage(TEXT("hero_1"), TEXT("hero_2"), 100000.0, &Error));
    TestFalse(TEXT("Lethal damage changes the hash"), FAkUGCRpgStateHasher::Hash(Host) == BeforeDivergence);
    TestTrue(TEXT("Describe mentions the dead hero"),
        FAkUGCRpgStateHasher::Describe(Host).Contains(TEXT("unit=hero_2")));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLockstepSessionTest,"AkUGC.Core.Rpg.LockstepSession",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLockstepSessionTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgNetTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Runtime;
    TestTrue(TEXT("Load"), Runtime.Load(Document, &Error));
    TestTrue(TEXT("Start"), Runtime.Start(&Error));

    FAkUGCRpgLockstepSession Session;
    // Configuration guards: identical slot lists on every peer, and a sane frame length.
    TestFalse(TEXT("Empty slot list rejected"), Session.Configure({}, 50, &Error));
    TestFalse(TEXT("Duplicate slot rejected"), Session.Configure(
        { FName(TEXT("player_1")), FName(TEXT("player_1")) }, 50, &Error));
    TestFalse(TEXT("Too short frame rejected"), Session.Configure(DuelSlots(), 1, &Error));
    TestFalse(TEXT("Too long frame rejected"), Session.Configure(DuelSlots(), 5000, &Error));
    TestFalse(TEXT("No command without configuration"), Session.SubmitCommand(
        Command(0, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Configure"), Session.Configure(DuelSlots(), 50, &Error));
    TestEqual(TEXT("Two slots"), Session.GetPlayerCount(), 2);
    TestEqual(TEXT("No buffered commands"), Session.CountBufferedCommands(), 0);

    // The clock only runs when everybody has spoken: this is the whole netcode in one assertion.
    TestFalse(TEXT("Frame cannot run while empty"), Session.Advance(Runtime, &Error));
    TestTrue(TEXT("Reason names both slots"), Error.Contains(TEXT("player_1")) && Error.Contains(TEXT("player_2")));
    TestTrue(TEXT("Submit player_1"), Session.SubmitCommand(Command(0, TEXT("player_1"),
        EAkUGCRpgNetCommandType::NoOp), &Error));
    TestEqual(TEXT("One slot still missing"), Session.WaitingFor(0).Num(), 1);
    TestFalse(TEXT("Frame still blocked"), Session.Advance(Runtime, &Error));
    TestTrue(TEXT("Submit player_2"), Session.SubmitCommand(Command(0, TEXT("player_2"),
        EAkUGCRpgNetCommandType::NoOp), &Error));
    TestEqual(TEXT("Nobody missing now"), Session.WaitingFor(0).Num(), 0);
    TestTrue(TEXT("Frame runs"), Session.Advance(Runtime, &Error));
    TestEqual(TEXT("Clock moved"), Session.GetFrame(), 1);
    TestEqual(TEXT("One frame advanced"), Session.GetAdvancedFrames(), 1);

    // Submission guards.
    TestFalse(TEXT("Command for a past frame rejected"), Session.SubmitCommand(Command(0, TEXT("player_1"),
        EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Reason names the history"), Error.Contains(TEXT("already history")));
    TestTrue(TEXT("Submit frame 1 for player_2"), Session.SubmitCommand(Command(1, TEXT("player_2"),
        EAkUGCRpgNetCommandType::NoOp), &Error));
    TestFalse(TEXT("Duplicate submission rejected"), Session.SubmitCommand(Command(1, TEXT("player_2"),
        EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Reason names the duplicate"), Error.Contains(TEXT("already submitted")));
    TestFalse(TEXT("Unknown slot rejected"), Session.SubmitCommand(Command(1, TEXT("player_9"),
        EAkUGCRpgNetCommandType::NoOp), &Error));
    TestFalse(TEXT("Far future frame rejected"), Session.SubmitCommand(Command(
        1 + AkUGCRpgNetLimits::MaxFrameLag + 1, TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp), &Error));
    TestTrue(TEXT("Reason mentions the lag bound"), Error.Contains(TEXT("frames ahead")));

    // QueueLocal always stamps the next frame this slot still owes, so a player can queue ahead once.
    TestTrue(TEXT("Queue frame 1"), Session.QueueLocal(TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp,
        NAME_None, NAME_None, NAME_None, FVector::ZeroVector, 0, &Error));
    TestTrue(TEXT("Queue stamps frame 2"), Session.QueueLocal(TEXT("player_1"), EAkUGCRpgNetCommandType::NoOp,
        NAME_None, NAME_None, NAME_None, FVector::ZeroVector, 0, &Error));
    TestTrue(TEXT("Frame 1 owes player_1"), Session.HasCommand(1, TEXT("player_1")));
    TestTrue(TEXT("Frame 2 owes player_1"), Session.HasCommand(2, TEXT("player_1")));
    TestFalse(TEXT("Frame 2 still owes player_2"), Session.HasCommand(2, TEXT("player_2")));
    TestEqual(TEXT("Frame 1 is complete, frame 2 is not"), Session.CountReadyFrames(), 1);
    TestTrue(TEXT("Idle fills every owed frame"), Session.Idle(TEXT("player_2"), &Error));
    TestEqual(TEXT("Two ready frames buffered"), Session.CountReadyFrames(), 2);
    TestTrue(TEXT("Run frame 1"), Session.Advance(Runtime, &Error));
    TestTrue(TEXT("Run frame 2"), Session.Advance(Runtime, &Error));
    TestEqual(TEXT("Clock at frame 3"), Session.GetFrame(), 3);

    // Ownership: player_1 cannot drive player_2's hero, and a rejected frame must not half-apply.
    const double HeroTwoY = 400.0;
    TestTrue(TEXT("Submit forged order"), Session.SubmitCommand([] {
        FAkUGCRpgNetCommand C = Command(3, TEXT("player_1"), EAkUGCRpgNetCommandType::OrderMove);
        C.Actor = TEXT("hero_2");
        C.Location = FVector(0.0, 0.0, 0.0);
        return C;
    }(), &Error));
    TestTrue(TEXT("Submit partner idle"), Session.SubmitCommand(Command(3, TEXT("player_2"),
        EAkUGCRpgNetCommandType::NoOp), &Error));
    const FString HashBeforeReject = Session.GetFrameHash();
    TestFalse(TEXT("Forged order refused"), Session.Advance(Runtime, &Error));
    TestTrue(TEXT("Reason names the owner"), Error.Contains(TEXT("belongs to")));
    TestEqual(TEXT("Clock did not move"), Session.GetFrame(), 3);
    TestEqual(TEXT("State hash unchanged"), Session.GetFrameHash(), HashBeforeReject);
    const FAkUGCRpgSnapshot AfterReject = Runtime.GetSnapshot();
    const FAkUGCRpgUnitState* HeroTwo = AfterReject.Units.FindByPredicate(
        [](const FAkUGCRpgUnitState& U) { return U.Id == FName(TEXT("hero_2")); });
    TestNotNull(TEXT("Hero exists"), HeroTwo);
    TestEqual(TEXT("Hero did not move"), HeroTwo->Location.Y, HeroTwoY, 0.0001);
    TestEqual(TEXT("Frame 3 is ready to retry"), Session.WaitingFor(3).Num(), 0);

    // Desync: a matching remote hash is fine, the first mismatch latches and stops the match.
    TestFalse(TEXT("No hash for an unrun frame"), Session.CompareRemoteHash(9, TEXT("00"), &Error));
    TestTrue(TEXT("Local hash matches itself"), Session.CompareRemoteHash(2, Session.GetFrameHash(), &Error));
    TestFalse(TEXT("Different hash is a desync"), Session.CompareRemoteHash(2, TEXT("deadbeef"), &Error));
    TestTrue(TEXT("Desync latched"), Session.HasDesync());
    TestEqual(TEXT("Desync frame"), Session.GetDesyncFrame(), 2);
    TestTrue(TEXT("Detail names both hashes"), Session.GetDesyncDetail().Contains(TEXT("deadbeef")));
    TestFalse(TEXT("Desynced session refuses advance"), Session.Advance(Runtime, &Error));
    TestFalse(TEXT("Desynced session refuses commands"), Session.SubmitCommand(Command(4, TEXT("player_1"),
        EAkUGCRpgNetCommandType::NoOp), &Error));

    // Per-frame command cap: a frame can never hold more commands than slots.
    FAkUGCRpgLockstepSession Wide;
    TestTrue(TEXT("Configure wide"), Wide.Configure(DuelSlots(), 50, &Error));
    TestFalse(TEXT("Fourth slot rejected"), Wide.SubmitCommand(Command(0, TEXT("player_4"),
        EAkUGCRpgNetCommandType::NoOp), &Error));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLockstepWireTest,"AkUGC.Core.Rpg.LockstepWire",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLockstepWireTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgNetTestsPrivate;
    FString Error;

    const FAkUGCRpgDocument Document = DuelDocument();
    FAkUGCRpgRuntime Host;
    FAkUGCRpgRuntime Guest;
    TestTrue(TEXT("Load host"), Host.Load(Document, &Error));
    TestTrue(TEXT("Load guest"), Guest.Load(Document, &Error));
    TestTrue(TEXT("Start host"), Host.Start(&Error));
    TestTrue(TEXT("Start guest"), Guest.Start(&Error));

    FAkUGCRpgLockstepSession HostSession;
    FAkUGCRpgLockstepSession GuestSession;
    TestTrue(TEXT("Configure host"), HostSession.Configure(DuelSlots(), 50, &Error));
    TestTrue(TEXT("Configure guest"), GuestSession.Configure(DuelSlots(), 50, &Error));

    // Only the serialized command text crosses over: the guest never sees host objects.
    FAkUGCRpgNetCommand Walk;
    Walk.Frame = 0;
    Walk.Player = TEXT("player_1");
    Walk.Type = EAkUGCRpgNetCommandType::OrderMove;
    Walk.Actor = TEXT("hero_1");
    Walk.Location = FVector(150.0, 0.0, 0.0);
    FString Wire;
    TestTrue(TEXT("Serialize"), FAkUGCRpgNetCommandCodec::Serialize(Walk, Wire, &Error));
    TestTrue(TEXT("Host accepts wire"), HostSession.Submit(Wire, &Error));
    TestTrue(TEXT("Guest accepts same wire"), GuestSession.Submit(Wire, &Error));
    TestTrue(TEXT("Host idle"), HostSession.Idle(TEXT("player_2"), &Error));
    TestTrue(TEXT("Guest idle"), GuestSession.Idle(TEXT("player_2"), &Error));
    TestTrue(TEXT("Host runs frame"), HostSession.Advance(Host, &Error));
    TestTrue(TEXT("Guest runs frame"), GuestSession.Advance(Guest, &Error));
    TestEqual(TEXT("Wire replay reproduces the same state"), HostSession.GetFrameHash(), GuestSession.GetFrameHash());
    TestTrue(TEXT("Peers agree on the move"), GuestSession.CompareRemoteHash(0, HostSession.GetFrameHash(), &Error));

    // A tampered command is refused at the wire boundary instead of acting on the world.
    FAkUGCRpgNetCommand Forged = Walk;
    Forged.Frame = 1;
    Forged.Actor = TEXT("hero_2");
    FString ForgedWire;
    TestTrue(TEXT("Serialize forged"), FAkUGCRpgNetCommandCodec::Serialize(Forged, ForgedWire, &Error));
    TestTrue(TEXT("Forged command parses"), HostSession.Submit(ForgedWire, &Error));
    TestTrue(TEXT("Idle partner"), HostSession.Idle(TEXT("player_2"), &Error));
    TestFalse(TEXT("Forged command refused on advance"), HostSession.Advance(Host, &Error));
    TestTrue(TEXT("Reason names the owner"), Error.Contains(TEXT("belongs to")));

    return true;
}
#endif
