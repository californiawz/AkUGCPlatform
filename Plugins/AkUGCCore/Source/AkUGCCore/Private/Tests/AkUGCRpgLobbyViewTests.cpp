#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgLobby.h"
#include "Rpg/AkUGCRpgLobbyView.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgLobbyViewTestsPrivate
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

    /** Two-seat lobby with a host on seat 1, a guest on seat 2 and the tower defense map selected. */
    bool OpenDuelLobby(FAkUGCRpgLobby& Lobby, FString& Error)
    {
        if (!Lobby.Open(FName(TEXT("host")), 2, 2, &Error))
        {
            return false;
        }
        if (!Lobby.SetMapChoices({ Choice(TdMapId, TEXT("Tower Defense"), 2, TEXT("hash-td")),
                Choice(DuelMapId, TEXT("Duel"), 2, TEXT("hash-duel")) }, &Error))
        {
            return false;
        }
        if (!Lobby.SelectMap(FName(TEXT("host")), TdMapId, &Error))
        {
            return false;
        }
        return Lobby.Join(FName(TEXT("guest")), &Error);
    }
}

/**
 * What each seat offers, and to whom.
 *
 * The panel draws whatever this view model says, so the only thing worth asserting is the permission boundary:
 * a guest never gets a handle on somebody else's seat, and the host never needs the guest's ready flag to shuffle
 * teams. If this drifts, the UI would happily offer a button the core lobby then refuses.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyViewSeatsTest,"AkUGC.Core.Rpg.LobbyViewSeats",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyViewSeatsTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyViewTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Lobby opened"), OpenDuelLobby(Lobby, Error)))
    {
        return false;
    }

    FAkUGCRpgLobbyView HostView;
    if (!TestTrue(TEXT("Host view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), HostView, &Error)))
    {
        return false;
    }
    TestTrue(TEXT("The viewer hosts"), HostView.bViewerIsHost);
    TestEqual(TEXT("Two seat rows"), HostView.Seats.Num(), 2);
    TestEqual(TEXT("Two players counted"), HostView.PlayerCount, 2);
    TestEqual(TEXT("The selected map is reported"), HostView.MapTitle, FString(TEXT("Tower Defense")));

    const FAkUGCRpgLobbySeatRow* First = HostView.FindSeat(1);
    const FAkUGCRpgLobbySeatRow* Second = HostView.FindSeat(2);
    if (TestNotNull(TEXT("Seat 1 is listed"), First) && TestNotNull(TEXT("Seat 2 is listed"), Second))
    {
        TestTrue(TEXT("Seat 1 is the viewer's own seat"), First->bSelf);
        TestTrue(TEXT("Seat 1 is the host seat"), First->bHost);
        // The host seat answers to `ready`/`team`: those verbs act on whoever calls them, so they only appear here.
        const FAkUGCRpgLobbyAction* OwnReady = First->FindAction(EAkUGCRpgLobbyActionKind::Ready);
        if (TestNotNull(TEXT("The host seat can ready itself"), OwnReady))
        {
            TestEqual(TEXT("Ready uses the ready verb"), OwnReady->Op, FString(TEXT("ready")));
            TestEqual(TEXT("Ready turns the flag on"), OwnReady->Arg, FString(TEXT("1")));
        }
        TestNull(TEXT("Team 1 cannot go lower"), First->FindAction(EAkUGCRpgLobbyActionKind::TeamDown));
        const FAkUGCRpgLobbyAction* OwnTeamUp = First->FindAction(EAkUGCRpgLobbyActionKind::TeamUp);
        if (TestNotNull(TEXT("Team 1 can go up"), OwnTeamUp))
        {
            TestEqual(TEXT("Own team change uses the team verb"), OwnTeamUp->Op, FString(TEXT("team")));
            TestEqual(TEXT("Own team change names team 2"), OwnTeamUp->Arg, FString(TEXT("2")));
        }
        TestNull(TEXT("The host does not close its own seat"), First->FindAction(EAkUGCRpgLobbyActionKind::CloseSeat));

        TestFalse(TEXT("Seat 2 is not the viewer"), Second->bSelf);
        TestFalse(TEXT("Seat 2 is empty"), Second->bEmpty);
        const FAkUGCRpgLobbyAction* GuestTeamUp = Second->FindAction(EAkUGCRpgLobbyActionKind::TeamUp);
        if (TestNotNull(TEXT("The host can move the guest's team"), GuestTeamUp))
        {
            TestEqual(TEXT("Moving somebody else uses the moveteam verb"), GuestTeamUp->Op,
                FString(TEXT("moveteam")));
            TestEqual(TEXT("The moveteam argument names the player and the team"), GuestTeamUp->Arg,
                FString(TEXT("guest 2")));
        }
        const FAkUGCRpgLobbyAction* CloseSecond = Second->FindAction(EAkUGCRpgLobbyActionKind::CloseSeat);
        if (TestNotNull(TEXT("The host can close a seat"), CloseSecond))
        {
            TestEqual(TEXT("Closing a seat names its slot"), CloseSecond->Arg, FString(TEXT("2")));
        }
        TestNull(TEXT("Somebody else's ready flag is not the host's button"),
            Second->FindAction(EAkUGCRpgLobbyActionKind::Ready));
    }

    FAkUGCRpgLobbyView GuestView;
    if (TestTrue(TEXT("Guest view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("guest")), GuestView, &Error)))
    {
        TestFalse(TEXT("The guest does not host"), GuestView.bViewerIsHost);
        const FAkUGCRpgLobbySeatRow* GuestOwn = GuestView.FindSeat(2);
        const FAkUGCRpgLobbySeatRow* HostSeat = GuestView.FindSeat(1);
        if (TestNotNull(TEXT("Seat 2 is the guest's own row"), GuestOwn)
            && TestNotNull(TEXT("Seat 1 is still listed"), HostSeat))
        {
            TestTrue(TEXT("The guest row is marked as self"), GuestOwn->bSelf);
            TestNotNull(TEXT("The guest readies itself"), GuestOwn->FindAction(EAkUGCRpgLobbyActionKind::Ready));
            // A guest that could close seats would be an authority bug wearing a button.
            TestNull(TEXT("A guest cannot close a seat"), GuestOwn->FindAction(EAkUGCRpgLobbyActionKind::CloseSeat));
            TestNull(TEXT("A guest cannot move another seat"), HostSeat->FindAction(EAkUGCRpgLobbyActionKind::CloseSeat));
            TestNull(TEXT("A guest cannot change another team"),
                HostSeat->FindAction(EAkUGCRpgLobbyActionKind::TeamUp));
        }
        TestNull(TEXT("A guest gets no shuffle"),
            GuestView.Toolbar.FindByPredicate([](const FAkUGCRpgLobbyAction& Action)
            { return Action.Kind == EAkUGCRpgLobbyActionKind::Shuffle; }));
    }

    // An unseated viewer sits down instead of staring at a dead roster: `slot <n>` is the same verb a guest sends.
    FAkUGCRpgLobby Open3;
    if (TestTrue(TEXT("Three seat lobby opened"), Open3.Open(FName(TEXT("host")), 3, 2, &Error))
        && TestTrue(TEXT("Guest seated"), Open3.Join(FName(TEXT("guest")), &Error)))
    {
        FAkUGCRpgLobbyView LateView;
        if (TestTrue(TEXT("Unseated view built"), FAkUGCRpgLobbyView::Build(Open3, FName(TEXT("late")), LateView,
                &Error)))
        {
            const FAkUGCRpgLobbySeatRow* Free = LateView.FindSeat(3);
            if (TestNotNull(TEXT("Seat 3 is listed"), Free))
            {
                const FAkUGCRpgLobbyAction* Sit = Free->FindAction(EAkUGCRpgLobbyActionKind::Sit);
                if (TestNotNull(TEXT("The free seat offers a seat"), Sit))
                {
                    TestEqual(TEXT("Sitting uses the slot verb"), Sit->Op, FString(TEXT("slot")));
                    TestEqual(TEXT("Sitting names the seat"), Sit->Arg, FString(TEXT("3")));
                }
            }
            const FAkUGCRpgLobbySeatRow* Busy = LateView.FindSeat(1);
            if (TestNotNull(TEXT("Seat 1 is listed for an unseated viewer"), Busy))
            {
                TestNull(TEXT("An occupied seat cannot be sat on"),
                    Busy->FindAction(EAkUGCRpgLobbyActionKind::Sit));
                TestNull(TEXT("An unseated viewer gets no ready button"),
                    Busy->FindAction(EAkUGCRpgLobbyActionKind::Ready));
            }
        }
    }
    return true;
}

/**
 * The map list: what a host picks from, and what a guest may only watch.
 *
 * Selecting a map is not "another button on the roster" - it resizes the seat table and clears every ready flag,
 * which is why a guest must never be able to trigger it even if the panel is bugged.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyViewMapsTest,"AkUGC.Core.Rpg.LobbyViewMaps",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyViewMapsTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyViewTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Lobby opened"), OpenDuelLobby(Lobby, Error)))
    {
        return false;
    }

    FAkUGCRpgLobbyView HostView;
    if (!TestTrue(TEXT("Host view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), HostView, &Error)))
    {
        return false;
    }
    TestEqual(TEXT("Both maps are offered"), HostView.Maps.Num(), 2);
    const FAkUGCRpgLobbyMapRow* Selected = HostView.FindMap(1);
    const FAkUGCRpgLobbyMapRow* Other = HostView.FindMap(2);
    if (TestNotNull(TEXT("Map 1 is listed"), Selected) && TestNotNull(TEXT("Map 2 is listed"), Other))
    {
        TestTrue(TEXT("Map 1 is the selected one"), Selected->bSelected);
        TestFalse(TEXT("Map 2 is not selected"), Other->bSelected);
        TestEqual(TEXT("The row carries the content hash"), Selected->ContentHash, FString(TEXT("hash-td")));
        const FAkUGCRpgLobbyAction* Pick = Other->FindAction(EAkUGCRpgLobbyActionKind::SelectMap);
        if (TestNotNull(TEXT("A map row offers selection"), Pick))
        {
            TestEqual(TEXT("Selection uses the map verb"), Pick->Op, FString(TEXT("map")));
            TestEqual(TEXT("Selection is 1-based like the exec verb"), Pick->Arg, FString(TEXT("2")));
            TestTrue(TEXT("The host may select"), Pick->bEnabled);
        }
    }

    FAkUGCRpgLobbyView GuestView;
    if (TestTrue(TEXT("Guest view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("guest")), GuestView, &Error)))
    {
        TestEqual(TEXT("The guest sees the same list"), GuestView.Maps.Num(), 2);
        const FAkUGCRpgLobbyMapRow* GuestPick = GuestView.FindMap(2);
        if (TestNotNull(TEXT("The guest sees map 2"), GuestPick))
        {
            const FAkUGCRpgLobbyAction* Pick = GuestPick->FindAction(EAkUGCRpgLobbyActionKind::SelectMap);
            if (TestNotNull(TEXT("The guest row still carries the verb"), Pick))
            {
                TestFalse(TEXT("But the guest may not use it"), Pick->bEnabled);
            }
        }
    }

    // A started lobby is frozen: no map switch, no seat changes, no start.
    FAkUGCRpgLobbyLaunch Launch;
    if (TestTrue(TEXT("Forced start succeeds"), Lobby.Start(FName(TEXT("host")), true, Launch, &Error)))
    {
        FAkUGCRpgLobbyView StartedView;
        if (TestTrue(TEXT("Started view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), StartedView,
                &Error)))
        {
            TestTrue(TEXT("The view knows the match started"), StartedView.bStarted);
            const FAkUGCRpgLobbyMapRow* Frozen = StartedView.FindMap(2);
            if (TestNotNull(TEXT("Maps stay visible after the start"), Frozen))
            {
                const FAkUGCRpgLobbyAction* Pick = Frozen->FindAction(EAkUGCRpgLobbyActionKind::SelectMap);
                if (TestNotNull(TEXT("The verb is still there"), Pick))
                {
                    TestFalse(TEXT("But it is disabled"), Pick->bEnabled);
                }
            }
            const FAkUGCRpgLobbySeatRow* Row = StartedView.FindSeat(2);
            if (TestNotNull(TEXT("The roster stays visible"), Row))
            {
                TestEqual(TEXT("No seat controls survive the start"), Row->Actions.Num(), 0);
            }
            const FAkUGCRpgLobbyAction* Start = StartedView.FindStartAction();
            if (TestNotNull(TEXT("The start control is listed"), Start))
            {
                TestFalse(TEXT("And it is disabled"), Start->bEnabled);
            }
        }
    }
    return true;
}

/**
 * The start control is a projection of FAkUGCRpgLobby::CanStart, never a second opinion.
 *
 * If the panel decided on its own, it could enable a button whose click the core lobby then refuses - the exact
 * "UI lies about the rules" failure this view model exists to prevent.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyViewStartTest,"AkUGC.Core.Rpg.LobbyViewStart",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyViewStartTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyViewTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Lobby opened"), OpenDuelLobby(Lobby, Error)))
    {
        return false;
    }

    FAkUGCRpgLobbyView Blocked;
    if (!TestTrue(TEXT("Blocked view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), Blocked, &Error)))
    {
        return false;
    }
    TestFalse(TEXT("The lobby cannot start yet"), Blocked.bCanStart);
    TestTrue(TEXT("The hint names the player who is not ready"), Blocked.StartHint.Contains(TEXT("guest")));
    TestEqual(TEXT("Only the host seat is counted as ready"), Blocked.ReadyCount, 0);
    const FAkUGCRpgLobbyAction* BlockedStart = Blocked.FindStartAction();
    if (TestNotNull(TEXT("The start control is listed"), BlockedStart))
    {
        TestFalse(TEXT("A blocked lobby cannot start"), BlockedStart->bEnabled);
        TestEqual(TEXT("Start uses the start verb"), BlockedStart->Op, FString(TEXT("start")));
    }

    if (TestTrue(TEXT("Guest readies up"), Lobby.SetReady(FName(TEXT("guest")), true, &Error)))
    {
        FAkUGCRpgLobbyView Ready;
        if (TestTrue(TEXT("Ready view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), Ready, &Error)))
        {
            TestTrue(TEXT("The lobby can start now"), Ready.bCanStart);
            TestEqual(TEXT("The hint clears out"), Ready.StartHint, FString());
            TestEqual(TEXT("The ready count follows the seats"), Ready.ReadyCount, 1);
            const FAkUGCRpgLobbyAction* Start = Ready.FindStartAction();
            if (TestNotNull(TEXT("The start control is listed"), Start))
            {
                TestTrue(TEXT("The host may start"), Start->bEnabled);
            }
            const FAkUGCRpgLobbySeatRow* GuestRow = Ready.FindSeat(2);
            if (TestNotNull(TEXT("The guest row is listed"), GuestRow))
            {
                // The host never un-readies somebody else: `ready` acts on the caller, so only the guest's own view
                // of its own seat carries that control.
                TestNull(TEXT("The host does not ready other seats"),
                    GuestRow->FindAction(EAkUGCRpgLobbyActionKind::Unready));
            }
        }

        FAkUGCRpgLobbyView GuestReady;
        if (TestTrue(TEXT("Guest view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("guest")), GuestReady, &Error)))
        {
            const FAkUGCRpgLobbyAction* Start = GuestReady.FindStartAction();
            if (TestNotNull(TEXT("The guest sees the start control"), Start))
            {
                TestFalse(TEXT("But only the host can press it"), Start->bEnabled);
            }
            const FAkUGCRpgLobbySeatRow* OwnRow = GuestReady.FindSeat(2);
            if (TestNotNull(TEXT("The guest sees its own row"), OwnRow))
            {
                const FAkUGCRpgLobbyAction* Unready = OwnRow->FindAction(EAkUGCRpgLobbyActionKind::Unready);
                if (TestNotNull(TEXT("A ready guest is offered the opposite verb"), Unready))
                {
                    TestEqual(TEXT("Un-readying uses the ready verb"), Unready->Op, FString(TEXT("ready")));
                    TestEqual(TEXT("Un-readying clears the flag"), Unready->Arg, FString(TEXT("0")));
                }
                TestNull(TEXT("... and not the same one twice"), OwnRow->FindAction(EAkUGCRpgLobbyActionKind::Ready));
            }
        }
    }

    // A closed lobby offers nothing at all: every control is either gone or disabled.
    Lobby.Close(TEXT("host went home"));
    FAkUGCRpgLobbyView Closed;
    if (TestTrue(TEXT("Closed view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), Closed, &Error)))
    {
        TestTrue(TEXT("The view knows the lobby closed"), Closed.bClosed);
        TestEqual(TEXT("The closed reason is carried"), Closed.ClosedReason, FString(TEXT("host went home")));
        const FAkUGCRpgLobbyAction* Start = Closed.FindStartAction();
        if (TestNotNull(TEXT("The start control is still listed"), Start))
        {
            TestFalse(TEXT("A closed lobby cannot start"), Start->bEnabled);
        }
        const FAkUGCRpgLobbyAction* Shuffle = Closed.Toolbar.FindByPredicate(
            [](const FAkUGCRpgLobbyAction& Action) { return Action.Kind == EAkUGCRpgLobbyActionKind::Shuffle; });
        if (TestNotNull(TEXT("Shuffle is still listed"), Shuffle))
        {
            TestFalse(TEXT("Shuffle is disabled"), Shuffle->bEnabled);
        }
        for (const FAkUGCRpgLobbySeatRow& Row : Closed.Seats)
        {
            TestEqual(TEXT("A closed lobby leaves no seat controls"), Row.Actions.Num(), 0);
        }
    }
    return true;
}

/** Chat and the whole-lobby verbs the panel's footer owns. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyViewChatTest,"AkUGC.Core.Rpg.LobbyViewChat",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyViewChatTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyViewTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Lobby opened"), OpenDuelLobby(Lobby, Error)))
    {
        return false;
    }

    FAkUGCRpgLobbyView Empty;
    if (TestTrue(TEXT("Empty chat view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), Empty, &Error)))
    {
        TestEqual(TEXT("No chat yet"), Empty.Chat.Num(), 0);
        const FAkUGCRpgLobbyAction* Say = Empty.Toolbar.FindByPredicate(
            [](const FAkUGCRpgLobbyAction& Action) { return Action.Kind == EAkUGCRpgLobbyActionKind::Say; });
        if (TestNotNull(TEXT("The footer offers chat"), Say))
        {
            TestEqual(TEXT("Chat uses the say verb"), Say->Op, FString(TEXT("say")));
            TestTrue(TEXT("Chat is open in an open lobby"), Say->bEnabled);
        }
        TestNotNull(TEXT("The footer offers a refresh"),
            Empty.Toolbar.FindByPredicate([](const FAkUGCRpgLobbyAction& Action)
            { return Action.Kind == EAkUGCRpgLobbyActionKind::Refresh; }));
        TestNotNull(TEXT("A seated host can leave"),
            Empty.Toolbar.FindByPredicate([](const FAkUGCRpgLobbyAction& Action)
            { return Action.Kind == EAkUGCRpgLobbyActionKind::Leave; }));
    }

    if (TestTrue(TEXT("Host talks"), Lobby.Chat(FName(TEXT("host")), TEXT("hello tower defense"), &Error)))
    {
        FAkUGCRpgLobbyView Spoken;
        if (TestTrue(TEXT("Chat view built"), FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("host")), Spoken,
                &Error)))
        {
            TestEqual(TEXT("One chat line"), Spoken.Chat.Num(), 1);
            if (Spoken.Chat.Num() == 1)
            {
                TestTrue(TEXT("The line carries the seat name"), Spoken.Chat[0].Contains(TEXT("host")));
                TestTrue(TEXT("The line carries the text"), Spoken.Chat[0].Contains(TEXT("hello tower defense")));
            }
        }
    }

    // A 201 character line is refused by the core lobby, so the panel must not be able to grow one either.
    const FString TooLong = FString::ChrN(AkUGCRpgLobbyLimits::MaxChatCharacters + 1, TEXT('x'));
    TestFalse(TEXT("An over-long line is refused"), Lobby.Chat(FName(TEXT("host")), TooLong, &Error));
    TestTrue(TEXT("The refusal names the limit"), Error.Contains(TEXT("200")));
    return true;
}

/**
 * The snapshot now carries the host's map list, because a guest renders the same list the host picks from.
 *
 * Version 1 snapshots predate that field, so the codec keeps reading them: an old peer silently shows an empty
 * list instead of failing to join.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbySnapshotMapsTest,"AkUGC.Core.Rpg.LobbySnapshotMaps",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbySnapshotMapsTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyViewTestsPrivate;
    FString Error;
    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Lobby opened"), OpenDuelLobby(Lobby, Error)))
    {
        return false;
    }

    FString Json;
    if (!TestTrue(TEXT("Snapshot serialized"), Lobby.Serialize(Json, &Error)))
    {
        return false;
    }
    TestTrue(TEXT("The snapshot lists the maps"), Json.Contains(TEXT("\"maps\"")));

    FAkUGCRpgLobby Restored;
    if (TestTrue(TEXT("Snapshot restored"), FAkUGCRpgLobby::Deserialize(Json, Restored, &Error)))
    {
        TestEqual(TEXT("Both maps survive the wire"), Restored.GetMapChoices().Num(), 2);
        TestEqual(TEXT("The chosen map survives"), Restored.GetMapTitle(), FString(TEXT("Tower Defense")));
        TestTrue(TEXT("The host survives"), Restored.IsHost(FName(TEXT("host"))));
        if (Restored.GetMapChoices().Num() == 2)
        {
            TestEqual(TEXT("A map's author survives"), Restored.GetMapChoices()[0].Author, FString(TEXT("age")));
            TestEqual(TEXT("A map's seat count survives"), Restored.GetMapChoices()[0].Seats, 2);
            TestEqual(TEXT("A map's hash survives"), Restored.GetMapChoices()[0].ContentHash,
                FString(TEXT("hash-td")));
        }

        // The mirror is complete enough that the panel renders the same view on both machines.
        FAkUGCRpgLobbyView HostView;
        FAkUGCRpgLobbyView MirrorView;
        const bool bBothBuilt = FAkUGCRpgLobbyView::Build(Lobby, FName(TEXT("guest")), HostView, &Error)
            && FAkUGCRpgLobbyView::Build(Restored, FName(TEXT("guest")), MirrorView, &Error);
        if (TestTrue(TEXT("Both views built"), bBothBuilt))
        {
            TestEqual(TEXT("The mirrored roster has the same size"), MirrorView.Seats.Num(), HostView.Seats.Num());
            TestEqual(TEXT("The mirrored map list has the same size"), MirrorView.Maps.Num(), HostView.Maps.Num());
            TestEqual(TEXT("The mirrored selected map matches"), MirrorView.MapTitle, HostView.MapTitle);
        }
    }

    // A version 1 snapshot (no map list) is still readable; it just offers no maps.
    const FString Legacy = TEXT("{\"format\":\"akugc.rpg.lobby\",\"version\":1,\"host\":\"host\","
        "\"seatCount\":1,\"teamCount\":2,\"mapId\":\"\",\"mapTitle\":\"\",\"mapHash\":\"\",\"started\":false,"
        "\"closed\":false,\"closedReason\":\"\",\"seats\":[{\"slot\":1,\"name\":\"host\",\"team\":1,"
        "\"ready\":false,\"closed\":false,\"host\":true}]}");
    FAkUGCRpgLobby Old;
    if (TestTrue(TEXT("A version 1 snapshot is still accepted"), FAkUGCRpgLobby::Deserialize(Legacy, Old, &Error)))
    {
        TestEqual(TEXT("But it carries no map list"), Old.GetMapChoices().Num(), 0);
        TestTrue(TEXT("Its roster is intact"), Old.IsHost(FName(TEXT("host"))));
    }

    // A map entry that is not an object is corruption, not an empty list.
    const FString BrokenMaps = TEXT("{\"format\":\"akugc.rpg.lobby\",\"version\":2,\"host\":\"host\","
        "\"seatCount\":1,\"teamCount\":2,\"mapId\":\"\",\"mapTitle\":\"\",\"mapHash\":\"\",\"started\":false,"
        "\"closed\":false,\"closedReason\":\"\",\"maps\":[7],\"seats\":[{\"slot\":1,\"name\":\"host\","
        "\"team\":1,\"ready\":false,\"closed\":false,\"host\":true}]}");
    TestFalse(TEXT("A malformed map entry is refused"), FAkUGCRpgLobby::Deserialize(BrokenMaps, Old, &Error));
    TestTrue(FString::Printf(TEXT("The refusal names the map entry, got '%s'"), *Error),
        Error.Contains(TEXT("not an object")));
    return true;
}
#endif
