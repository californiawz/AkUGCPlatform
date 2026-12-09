#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgLobby.h"
#include "Rpg/AkUGCRpgLobbyView.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgLobbyDualPeerTestsPrivate
{
    const FGuid TdMapId(11, 0, 0, 1);
    const FGuid DuelMapId(22, 0, 0, 2);

    FAkUGCRpgMapChoice Choice(const FGuid& Id, const TCHAR* Title, int32 Seats, const TCHAR* Hash)
    {
        FAkUGCRpgMapChoice Map;
        Map.PackageId = Id;
        Map.Title = Title;
        Map.Author = TEXT("age");
        Map.Version = 1;
        Map.Seats = Seats;
        Map.ContentHash = Hash;
        return Map;
    }

    /** Host opens a two-seat room with two maps on offer, picks the tower defense map and seats a guest. */
    bool OpenRoom(FAkUGCRpgLobby& Lobby, FString& Error)
    {
        if (!Lobby.Open(FName(TEXT("host")), 2, 2, &Error)) { return false; }
        if (!Lobby.SetMapChoices({ Choice(TdMapId, TEXT("Tower Defense"), 2, TEXT("hash-td")),
                Choice(DuelMapId, TEXT("Duel"), 2, TEXT("hash-duel")) }, &Error)) { return false; }
        if (!Lobby.SelectMap(FName(TEXT("host")), TdMapId, &Error)) { return false; }
        return Lobby.Join(FName(TEXT("guest")), &Error);
    }

    /** The wire hop: exactly what the host broadcasts and the guest renders. */
    bool Relay(const FAkUGCRpgLobby& Host, FAkUGCRpgLobby& Guest, FString& Error)
    {
        FString Json;
        if (!Host.Serialize(Json, &Error)) { return false; }
        return FAkUGCRpgLobby::Deserialize(Json, Guest, &Error);
    }

    /** Everything both machines must agree on, ignoring only the viewer-specific row flags. */
    FString SharedRows(const FAkUGCRpgLobbyView& View)
    {
        FString Out = FString::Printf(TEXT("seats=%d teams=%d players=%d ready=%d canstart=%d hint=%s map=%s"),
            View.SeatCount, View.TeamCount, View.PlayerCount, View.ReadyCount, View.bCanStart ? 1 : 0,
            *View.StartHint, *View.MapTitle);
        for (const FAkUGCRpgLobbySeatRow& Row : View.Seats)
        {
            Out += FString::Printf(TEXT(";s%d=%s/t%d/%d/%d/%d/%d"), Row.Slot, *Row.Player.ToString(), Row.Team,
                Row.bReady ? 1 : 0, Row.bClosed ? 1 : 0, Row.bHost ? 1 : 0, Row.bEmpty ? 1 : 0);
        }
        for (const FAkUGCRpgLobbyMapRow& Row : View.Maps)
        {
            Out += FString::Printf(TEXT(";m%d=%s/%d/%d"), Row.Index, *Row.Title, Row.Seats, Row.bSelected ? 1 : 0);
        }
        return Out;
    }

    bool Build(const FAkUGCRpgLobby& Lobby, const TCHAR* Viewer, FAkUGCRpgLobbyView& Out, FString& Error)
    {
        return FAkUGCRpgLobbyView::Build(Lobby, FName(Viewer), Out, &Error);
    }
}

/**
 * Two peers, one lobby: the host's state and the guest's copy must describe the same room.
 *
 * The panel is drawn twice per match, once on each machine, so the only question worth asking is whether the two
 * drawings start from the same facts. This hop is the same one the RPC performs - Serialize on the host, Deserialize
 * on the guest - so a bug in the wire format shows up here rather than in a two-process run nobody repeats.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyDualPeerSnapshotTest,"AkUGC.Core.Rpg.LobbyDualPeerSnapshot",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyDualPeerSnapshotTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyDualPeerTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Host;
    if (!TestTrue(TEXT("Host opened a room"), OpenRoom(Host, Error))) { return false; }

    FAkUGCRpgLobby Guest;
    if (!TestTrue(TEXT("Guest decoded the snapshot"), Relay(Host, Guest, Error)))
    {
        AddError(Error);
        return false;
    }

    TestEqual(TEXT("Host and guest describe the same lobby"), Guest.Signature(), Host.Signature());

    FAkUGCRpgLobbyView HostView, GuestView;
    if (!TestTrue(TEXT("Host view built"), Build(Host, TEXT("host"), HostView, Error))) { return false; }
    if (!TestTrue(TEXT("Guest view built"), Build(Guest, TEXT("guest"), GuestView, Error)))
    {
        AddError(Error);
        return false;
    }

    TestEqual(TEXT("Both panels draw the same rows"), SharedRows(GuestView), SharedRows(HostView));
    TestEqual(TEXT("Both panels list the same maps"), GuestView.Maps.Num(), HostView.Maps.Num());
    TestEqual(TEXT("Both panels show the same chosen map"), GuestView.MapTitle, HostView.MapTitle);
    TestEqual(TEXT("Neither side can start before the guest readies"), HostView.bCanStart, false);
    TestEqual(TEXT("Neither side can start before the guest readies"), GuestView.bCanStart, false);
    TestEqual(TEXT("Both panels explain the refusal with the same words"), GuestView.StartHint, HostView.StartHint);

    // The host sees its own seat as self and the guest's as somebody else; the guest sees the mirror image.
    const FAkUGCRpgLobbySeatRow* HostSelf = HostView.FindSeat(1);
    const FAkUGCRpgLobbySeatRow* HostGuest = HostView.FindSeat(2);
    const FAkUGCRpgLobbySeatRow* GuestSelf = GuestView.FindSeat(2);
    if (!TestNotNull(TEXT("Host seat 1 row"), HostSelf) || !TestNotNull(TEXT("Host seat 2 row"), HostGuest)
        || !TestNotNull(TEXT("Guest seat 2 row"), GuestSelf))
    {
        return false;
    }
    TestTrue(TEXT("Host's row is its own"), HostSelf->bSelf);
    TestFalse(TEXT("Host does not own the guest row"), HostGuest->bSelf);
    TestTrue(TEXT("Guest's row is its own"), GuestSelf->bSelf);
    TestTrue(TEXT("Host sees the guest as host-only manageable"),
        HostGuest->FindAction(EAkUGCRpgLobbyActionKind::CloseSeat) != nullptr);
    TestNull(TEXT("Guest cannot close seats"),
        GuestSelf->FindAction(EAkUGCRpgLobbyActionKind::CloseSeat));
    TestNotNull(TEXT("Guest can ready its own seat"),
        GuestSelf->FindAction(EAkUGCRpgLobbyActionKind::Ready));
    TestNull(TEXT("Guest's own row offers no move of itself by name"),
        GuestSelf->FindAction(EAkUGCRpgLobbyActionKind::Sit));

    // Map choice is the host's: the guest sees the list but not a single enabled pick.
    for (const FAkUGCRpgLobbyMapRow& Row : GuestView.Maps)
    {
        const FAkUGCRpgLobbyAction* Pick = Row.FindAction(EAkUGCRpgLobbyActionKind::SelectMap);
        if (!TestNotNull(TEXT("Map row carries a pick action"), Pick)) { return false; }
        TestFalse(TEXT("Guest's map pick is disabled"), Pick->bEnabled);
    }
    for (const FAkUGCRpgLobbyMapRow& Row : HostView.Maps)
    {
        const FAkUGCRpgLobbyAction* Pick = Row.FindAction(EAkUGCRpgLobbyActionKind::SelectMap);
        if (!TestNotNull(TEXT("Map row carries a pick action"), Pick)) { return false; }
        TestTrue(TEXT("Host's map pick is enabled"), Pick->bEnabled);
    }
    TestNotEqual(TEXT("Viewer flags keep the two digests apart"), GuestView.RowsSignature(), HostView.RowsSignature());
    return true;
}

/**
 * Ready, start, frame 0: the moment the room stops being a room.
 *
 * Everything the relay needs is produced by the lobby's launch: seat order is player order, teams are the relay's
 * teams. If the guest's copy disagrees about readiness, the guest would press start and see it refused - or worse,
 * believe it may still move seats after frame 0.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyDualPeerStartTest,"AkUGC.Core.Rpg.LobbyDualPeerStart",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyDualPeerStartTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyDualPeerTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Host;
    if (!TestTrue(TEXT("Host opened a room"), OpenRoom(Host, Error))) { return false; }
    FAkUGCRpgLobby Guest;
    if (!TestTrue(TEXT("Guest decoded the snapshot"), Relay(Host, Guest, Error))) { return false; }

    FAkUGCRpgLobbyView HostView, GuestView;
    if (!TestTrue(TEXT("Guest view built"), Build(Guest, TEXT("guest"), GuestView, Error))) { return false; }
    const FAkUGCRpgLobbySeatRow* GuestSelf = GuestView.FindSeat(2);
    const FAkUGCRpgLobbyAction* Ready = GuestSelf ? GuestSelf->FindAction(EAkUGCRpgLobbyActionKind::Ready) : nullptr;
    if (!TestNotNull(TEXT("Guest has a ready button"), Ready)) { return false; }
    TestEqual(TEXT("Ready carries the op the panel submits"), Ready->Op, FString(TEXT("ready")));
    TestEqual(TEXT("Ready carries the guest's seat as argument"), Ready->Arg, FString(TEXT("1")));

    // The guest's click travels as an intent; the host applies it and the answer is a fresh snapshot.
    if (!TestTrue(TEXT("Host applied the guest's ready"), Host.SetReady(FName(TEXT("guest")), true, &Error)))
    {
        AddError(Error);
        return false;
    }
    if (!TestTrue(TEXT("Guest decoded the new snapshot"), Relay(Host, Guest, Error))) { return false; }
    if (!TestTrue(TEXT("Host view rebuilt"), Build(Host, TEXT("host"), HostView, Error))) { return false; }
    if (!TestTrue(TEXT("Guest view rebuilt"), Build(Guest, TEXT("guest"), GuestView, Error))) { return false; }
    TestEqual(TEXT("Both sides now agree the room can start"), SharedRows(GuestView), SharedRows(HostView));
    TestTrue(TEXT("Host may start"), HostView.bCanStart);
    TestTrue(TEXT("Guest can see it may start"), GuestView.bCanStart);
    const FAkUGCRpgLobbyAction* HostStart = HostView.FindStartAction();
    const FAkUGCRpgLobbyAction* GuestStart = GuestView.FindStartAction();
    TestTrue(TEXT("Host's start button is live"), HostStart && HostStart->bEnabled);
    TestFalse(TEXT("Guest's start button stays dead"), GuestStart && GuestStart->bEnabled);

    FAkUGCRpgLobbyLaunch Launch;
    if (!TestTrue(TEXT("Host started the match"), Host.Start(FName(TEXT("host")), false, Launch, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("Frame 0 seats two peers"), Launch.Players.Num(), 2);
    if (Launch.Players.Num() == 2)
    {
        TestEqual(TEXT("Seat order is player order"), Launch.Players[0], FName(TEXT("host")));
        TestEqual(TEXT("Seat order is player order"), Launch.Players[1], FName(TEXT("guest")));
    }
    TestEqual(TEXT("Launch teams follow the seat teams"), Launch.Teams.Num(), 2);
    TestTrue(TEXT("Launch carries the chosen map"), Launch.PackageId == TdMapId);
    TestEqual(TEXT("Launch carries the map hash peers verify"), Launch.ContentHash, FString(TEXT("hash-td")));

    // After start the room is frozen on both machines: the same snapshot, and not one live button.
    if (!TestTrue(TEXT("Guest decoded the started snapshot"), Relay(Host, Guest, Error))) { return false; }
    if (!TestTrue(TEXT("Host view rebuilt after start"), Build(Host, TEXT("host"), HostView, Error))) { return false; }
    if (!TestTrue(TEXT("Guest view rebuilt after start"), Build(Guest, TEXT("guest"), GuestView, Error))) { return false; }
    TestEqual(TEXT("Both sides agree the room is live"), SharedRows(GuestView), SharedRows(HostView));
    TestTrue(TEXT("Host view knows the match started"), HostView.bStarted);
    TestTrue(TEXT("Guest view knows the match started"), GuestView.bStarted);
    for (const FAkUGCRpgLobbySeatRow& Row : HostView.Seats)
    {
        TestEqual(TEXT("Started rooms offer no seat actions"), Row.Actions.Num(), 0);
    }
    TestFalse(TEXT("Start button is dead after start"), HostView.FindStartAction()->bEnabled);
    TestEqual(TEXT("Frozen rows never enable a map pick"),
        GuestView.Maps.Num() > 0 ? GuestView.Maps[0].FindAction(EAkUGCRpgLobbyActionKind::SelectMap)->bEnabled : false,
        false);
    return true;
}

/**
 * Cross-talk: what the guest is not allowed to do must change nothing on either machine.
 *
 * In war3 a client can only speak for its own seat. The panel enforces that by not drawing the button, and the core
 * enforces it again because a snapshot is just JSON - a hand-built op must not be able to close the host's seat.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyDualPeerRefusalTest,"AkUGC.Core.Rpg.LobbyDualPeerRefusal",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyDualPeerRefusalTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyDualPeerTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Host;
    if (!TestTrue(TEXT("Host opened a room"), OpenRoom(Host, Error))) { return false; }
    FAkUGCRpgLobby Guest;
    if (!TestTrue(TEXT("Guest decoded the snapshot"), Relay(Host, Guest, Error))) { return false; }
    const FString Before = Host.Signature();
    const FName GuestName(TEXT("guest"));
    const FName HostName(TEXT("host"));

    FString Refusal;
    if (!TestFalse(TEXT("Guest cannot close the host's seat"), Host.SetSeatClosed(GuestName, 1, true, &Refusal)))
    {
        return false;
    }
    TestTrue(TEXT("Refusal names the actor"), Refusal.Contains(TEXT("guest")));
    TestTrue(TEXT("Refusal says who is host"), Refusal.Contains(TEXT("not the host")));

    Refusal.Reset();
    TestFalse(TEXT("Guest cannot move the host"), Host.SetSeat(GuestName, HostName, 2, &Refusal));
    TestTrue(TEXT("Moving the host names the target"), Refusal.Contains(TEXT("host")));

    Refusal.Reset();
    TestFalse(TEXT("Guest cannot shuffle teams"), Host.RandomizeTeams(GuestName, &Refusal));
    TestTrue(TEXT("Shuffle refusal is explicit"), Refusal.Contains(TEXT("not the host")));

    Refusal.Reset();
    TestFalse(TEXT("Guest cannot pick the map"), Host.SelectMap(GuestName, DuelMapId, &Refusal));
    TestTrue(TEXT("Map refusal is explicit"), Refusal.Contains(TEXT("not the host")));

    Refusal.Reset();
    FAkUGCRpgLobbyLaunch Launch;
    TestFalse(TEXT("Guest cannot start the match"), Host.Start(GuestName, true, Launch, &Refusal));
    TestTrue(TEXT("Start refusal is explicit"), Refusal.Contains(TEXT("not the host")));

    TestEqual(TEXT("Not one refused op touched the lobby"), Host.Signature(), Before);
    // The guest's own copy never moved either, because the host never broadcast: both sides still agree.
    TestEqual(TEXT("Both sides still describe the same room"), Guest.Signature(), Host.Signature());

    // And the one op the guest may send - its own ready flag - does change the room, from both viewpoints.
    FAkUGCRpgLobbyView HostView, GuestView;
    if (!TestTrue(TEXT("Guest readied itself"), Host.SetReady(GuestName, true, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestNotEqual(TEXT("A legal op does change the room"), Host.Signature(), Before);
    if (!TestTrue(TEXT("Guest decoded the new snapshot"), Relay(Host, Guest, Error))) { return false; }
    if (!TestTrue(TEXT("Host view built"), Build(Host, TEXT("host"), HostView, Error))) { return false; }
    if (!TestTrue(TEXT("Guest view built"), Build(Guest, TEXT("guest"), GuestView, Error))) { return false; }
    TestEqual(TEXT("Both sides see the ready flag"), SharedRows(GuestView), SharedRows(HostView));
    TestTrue(TEXT("Ready is visible as readiness, not as a hint"), HostView.ReadyCount == 1);
    return true;
}
#endif
