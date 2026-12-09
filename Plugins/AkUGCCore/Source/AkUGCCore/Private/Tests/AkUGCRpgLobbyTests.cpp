#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgLobby.h"
#include "Rpg/AkUGCRpgPackage.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgLobbyTestsPrivate
{
    FAkUGCRpgPackEntry Entry(const FGuid& Id, const TCHAR* Title, const TCHAR* Hash)
    {
        FAkUGCRpgPackEntry Pack;
        Pack.Manifest.PackageId = Id;
        Pack.Manifest.Title = Title;
        Pack.Manifest.Author = TEXT("age");
        Pack.Manifest.Version = 1;
        Pack.Manifest.ContentHash = Hash;
        return Pack;
    }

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

    const FGuid TdMapId(11, 0, 0, 1);
    const FGuid DuelMapId(22, 0, 0, 2);
    const FGuid ThirdMapId(33, 0, 0, 3);

    /** A two-seat lobby already holding a host on seat 1 and a guest on seat 2. */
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
 * The map list is what the host sees before the room exists.
 *
 * The rule that matters here is not "it lists maps" but "every machine lists them the same way and a map's seat
 * count comes from the map, not from a guess": a host that invents seats cannot seat the players the map authored.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyMapChoicesTest,"AkUGC.Core.Rpg.LobbyMapChoices",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyMapChoicesTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyTestsPrivate;
    FString Error;

    const TArray<FAkUGCRpgPackEntry> Installed = {
        Entry(DuelMapId, TEXT("Duel"), TEXT("hash-duel")),
        Entry(TdMapId, TEXT("Tower Defense"), TEXT("hash-td")) };
    TMap<FGuid, int32> Seats;
    Seats.Add(TdMapId, 12);
    Seats.Add(DuelMapId, 2);

    TArray<FAkUGCRpgMapChoice> Choices;
    TestTrue(TEXT("Map list built"), FAkUGCRpgLobby::BuildMapChoices(Installed, Seats, Choices, &Error));
    TestEqual(TEXT("Both maps are listed"), Choices.Num(), 2);
    if (Choices.Num() == 2)
    {
        // Sorted by title, not by install order: file system order must never leak into the lobby.
        TestEqual(TEXT("First map is Duel"), Choices[0].Title, FString(TEXT("Duel")));
        TestEqual(TEXT("Second map is Tower Defense"), Choices[1].Title, FString(TEXT("Tower Defense")));
        TestEqual(TEXT("Seat count comes from the map"), Choices[1].Seats, 12);
        TestEqual(TEXT("Hash is carried over"), Choices[1].ContentHash, FString(TEXT("hash-td")));
    }

    TArray<FAkUGCRpgMapChoice> NoSeats;
    TestTrue(TEXT("Unknown seat count is accepted"), FAkUGCRpgLobby::BuildMapChoices(Installed, {}, NoSeats, &Error));
    TestEqual(TEXT("Unreadable seat count is reported as zero"), NoSeats[0].Seats, 0);

    TArray<FAkUGCRpgPackEntry> BadHash = { Entry(DuelMapId, TEXT("Duel"), TEXT("")) };
    TArray<FAkUGCRpgMapChoice> Ignored;
    TestFalse(TEXT("A map without a content hash is refused"),
        FAkUGCRpgLobby::BuildMapChoices(BadHash, Seats, Ignored, &Error));
    TestTrue(TEXT("The refusal names the hash"), Error.Contains(TEXT("content hash")));

    TArray<FAkUGCRpgPackEntry> NoTitle = { Entry(DuelMapId, TEXT(""), TEXT("hash")) };
    TestFalse(TEXT("A map without a title is refused"),
        FAkUGCRpgLobby::BuildMapChoices(NoTitle, Seats, Ignored, &Error));

    FAkUGCRpgLobby Lobby;
    TestTrue(TEXT("Lobby opens"), Lobby.Open(FName(TEXT("host")), 2, 2, &Error));
    TestTrue(TEXT("Map list accepted"), Lobby.SetMapChoices(Choices, &Error));
    TestFalse(TEXT("A guest may not pick the map"),
        Lobby.SelectMap(FName(TEXT("stranger")), TdMapId, &Error));
    TestTrue(TEXT("The refusal names the host rule"), Error.Contains(TEXT("not the host")));
    TestFalse(TEXT("An unlisted map is refused"), Lobby.SelectMap(FName(TEXT("host")), ThirdMapId, &Error));
    TestTrue(TEXT("The refusal names the map"), Error.Contains(TEXT("is not in the lobby's map list")));
    TestFalse(TEXT("A lobby without a map cannot start"), Lobby.CanStart(&Error));
    TestTrue(TEXT("The refusal names the missing map"), Error.Contains(TEXT("no map")));
    return true;
}

/**
 * Seats, teams, ready flags and the host's departure.
 *
 * war3's lobby is a small state machine with surprisingly sharp edges - a seat is not a row you drag around, a
 * closed seat is not a free seat, and the room dies with its host - and every one of those edges changes what the
 * frame-0 seat order will be.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyRosterTest,"AkUGC.Core.Rpg.LobbyRoster",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyRosterTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyTestsPrivate;
    FString Error;

    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Open lobby"), OpenDuelLobby(Lobby, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("Two players seated"), Lobby.GetPlayerCount(), 2);
    TestTrue(TEXT("The host owns seat 1"), Lobby.IsHost(FName(TEXT("host"))));

    TestFalse(TEXT("A duplicate name is refused"), Lobby.Join(FName(TEXT("guest")), &Error));
    TestTrue(TEXT("The refusal names the duplicate"), Error.Contains(TEXT("already in this lobby")));
    TestFalse(TEXT("A full lobby refuses more players"), Lobby.Join(FName(TEXT("third")), &Error));
    TestTrue(TEXT("The refusal names the capacity"), Error.Contains(TEXT("lobby is full")));

    TestTrue(TEXT("Guest leaves"), Lobby.Leave(FName(TEXT("guest")), &Error));
    TestTrue(TEXT("Guest rejoins"), Lobby.Join(FName(TEXT("guest")), &Error));
    const FAkUGCRpgLobbySeat* GuantSeat = Lobby.FindSeat(FName(TEXT("guest")));
    if (TestNotNull(TEXT("The guest has a seat"), GuantSeat))
    {
        TestEqual(TEXT("The rejoin took the lowest free seat"), GuantSeat->Slot, 2);
    }

    TestFalse(TEXT("A player may not move someone else"),
        Lobby.SetSeat(FName(TEXT("guest")), FName(TEXT("host")), 1, &Error));
    TestTrue(TEXT("The refusal names the permission"), Error.Contains(TEXT("may not move")));
    TestFalse(TEXT("The host seat cannot be moved"),
        Lobby.SetSeat(FName(TEXT("host")), FName(TEXT("host")), 2, &Error));
    TestFalse(TEXT("An out-of-range seat is refused"),
        Lobby.SetSeat(FName(TEXT("host")), FName(TEXT("guest")), 9, &Error));
    TestTrue(TEXT("The refusal names the range"), Error.Contains(TEXT("out of range")));

    TestFalse(TEXT("A team beyond the team count is refused"),
        Lobby.SetTeam(FName(TEXT("guest")), FName(TEXT("guest")), 3, &Error));
    TestTrue(TEXT("The refusal names the team range"), Error.Contains(TEXT("team 3 is out of range")));
    TestTrue(TEXT("Guest chooses team 2"), Lobby.SetTeam(FName(TEXT("guest")), FName(TEXT("guest")), 2, &Error));
    const FAkUGCRpgLobbySeat* TeamSeat = Lobby.FindSeat(FName(TEXT("guest")));
    if (TestNotNull(TEXT("Guest still has a seat"), TeamSeat))
    {
        TestEqual(TEXT("Team stored"), TeamSeat->Team, 2);
    }

    TestTrue(TEXT("Guest readies up"), Lobby.SetReady(FName(TEXT("guest")), true, &Error));
    const FAkUGCRpgLobbySeat* ReadySeat = Lobby.FindSeat(FName(TEXT("guest")));
    if (TestNotNull(TEXT("Guest still seated before the ready check"), ReadySeat))
    {
        TestTrue(TEXT("Ready stored"), ReadySeat->bReady);
    }
    TestFalse(TEXT("A chat line longer than the cap is refused"),
        Lobby.Chat(FName(TEXT("guest")), FString::ChrN(AkUGCRpgLobbyLimits::MaxChatCharacters + 1, TEXT('x')),
            &Error));
    TestTrue(TEXT("Guest chats"), Lobby.Chat(FName(TEXT("guest")), TEXT("  gl hf  "), &Error));
    TestEqual(TEXT("Chat log holds the trimmed line"), Lobby.GetChatLog().Last(),
        FString(TEXT("guest: gl hf")));

    // A team change invalidates the player's ready flag: the host must not start on a stale confirmation.
    TestTrue(TEXT("Guest changes team"), Lobby.SetTeam(FName(TEXT("guest")), FName(TEXT("guest")), 1, &Error));
    const FAkUGCRpgLobbySeat* StaleSeat = Lobby.FindSeat(FName(TEXT("guest")));
    if (TestNotNull(TEXT("Guest still seated after the team change"), StaleSeat))
    {
        TestFalse(TEXT("Changing team clears ready"), StaleSeat->bReady);
    }

    // Closing a taken seat kicks its player, which is what war3's "closed slot" means.
    TestFalse(TEXT("Only the host closes seats"),
        Lobby.SetSeatClosed(FName(TEXT("guest")), 2, true, &Error));
    TestTrue(TEXT("The refusal names the host rule"), Error.Contains(TEXT("not the host")));
    TestTrue(TEXT("Host closes the guest's seat"), Lobby.SetSeatClosed(FName(TEXT("host")), 2, true, &Error));
    TestEqual(TEXT("The closed seat lost its player"), Lobby.GetPlayerCount(), 1);
    TestFalse(TEXT("A closed seat is not handed out"), Lobby.Join(FName(TEXT("third")), &Error));
    TestTrue(TEXT("The refusal names the closed seat"), Error.Contains(TEXT("lobby is full")));

    TestTrue(TEXT("Host leaves"), Lobby.Leave(FName(TEXT("host")), &Error));
    TestTrue(TEXT("The room dies with its host"), Lobby.IsClosed());
    TestFalse(TEXT("A closed lobby refuses joins"), Lobby.Join(FName(TEXT("third")), &Error));

    FAkUGCRpgLobby Random;
    TestTrue(TEXT("Open a four-seat lobby"), Random.Open(FName(TEXT("host")), 4, 2, &Error));
    TestTrue(TEXT("Second player"), Random.Join(FName(TEXT("p2")), &Error));
    TestTrue(TEXT("Third player"), Random.Join(FName(TEXT("p3")), &Error));
    TestTrue(TEXT("Teams reshuffled"), Random.RandomizeTeams(FName(TEXT("host")), &Error));
    TestEqual(TEXT("Round robin: seat 1 gets team 1"), Random.GetSeats()[0].Team, 1);
    TestEqual(TEXT("Round robin: seat 2 gets team 2"), Random.GetSeats()[1].Team, 2);
    TestEqual(TEXT("Round robin: seat 3 gets team 1 again"), Random.GetSeats()[2].Team, 1);
    return true;
}

/**
 * Starting the match is the only exit of the lobby, so every refusal has to happen before it and be explicable.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyStartTest,"AkUGC.Core.Rpg.LobbyStart",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyStartTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyTestsPrivate;
    FString Error;

    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Open lobby"), OpenDuelLobby(Lobby, Error)))
    {
        AddError(Error);
        return false;
    }

    TestFalse(TEXT("An unready guest blocks the start"), Lobby.CanStart(&Error));
    TestTrue(TEXT("The refusal names the player"), Error.Contains(TEXT("'guest' is not ready")));

    FAkUGCRpgLobbyLaunch Launch;
    TestFalse(TEXT("Starting without ready flags is refused"), Lobby.Start(FName(TEXT("host")), false, Launch, &Error));
    TestFalse(TEXT("A guest may not force the start"),
        Lobby.Start(FName(TEXT("guest")), true, Launch, &Error));
    TestTrue(TEXT("The refusal names the host rule"), Error.Contains(TEXT("not the host")));

    TestTrue(TEXT("Guest readies up"), Lobby.SetReady(FName(TEXT("guest")), true, &Error));
    TestTrue(TEXT("The lobby can start"), Lobby.CanStart(&Error));
    TestTrue(TEXT("Host starts the match"), Lobby.Start(FName(TEXT("host")), false, Launch, &Error));
    TestEqual(TEXT("Launch carries the map id"), Launch.PackageId, TdMapId);
    TestEqual(TEXT("Launch carries the map hash"), Launch.ContentHash, FString(TEXT("hash-td")));
    TestEqual(TEXT("Seat order is the launch order"), Launch.Players.Num(), 2);
    if (Launch.Players.Num() == 2)
    {
        TestEqual(TEXT("Seat 1 is the host"), Launch.Players[0], FName(TEXT("host")));
        TestEqual(TEXT("Seat 2 is the guest"), Launch.Players[1], FName(TEXT("guest")));
        TestEqual(TEXT("Teams are carried alongside"), Launch.Teams.Num(), Launch.Players.Num());
    }
    TestTrue(TEXT("The lobby reports itself started"), Lobby.IsStarted());
    TestFalse(TEXT("A started lobby refuses more joins"), Lobby.Join(FName(TEXT("late")), &Error));

    // Changing the map clears every ready flag: a different map is a different match.
    FAkUGCRpgLobby Remapped;
    TestTrue(TEXT("Open a remap lobby"), OpenDuelLobby(Remapped, Error));
    TestTrue(TEXT("Guest readies up before the remap"), Remapped.SetReady(FName(TEXT("guest")), true, &Error));
    TestTrue(TEXT("Host picks the other map"), Remapped.SelectMap(FName(TEXT("host")), DuelMapId, &Error));
    const FAkUGCRpgLobbySeat* RemappedSeat = Remapped.FindSeat(FName(TEXT("guest")));
    if (TestNotNull(TEXT("The guest is still seated after the remap"), RemappedSeat))
    {
        TestFalse(TEXT("A map change clears ready flags"), RemappedSeat->bReady);
    }

    // Forced start: war3 lets the host pull a map up alone; the map is still mandatory, ready flags are not.
    FAkUGCRpgLobby Forced;
    TestTrue(TEXT("Open a four-seat lobby"), Forced.Open(FName(TEXT("host")), 4, 2, &Error));
    TestTrue(TEXT("Map list for the forced lobby"), Forced.SetMapChoices({
            Choice(TdMapId, TEXT("Tower Defense"), 2, TEXT("hash-td")),
            Choice(ThirdMapId, TEXT("Big Field"), 4, TEXT("hash-big")) }, &Error));
    TestFalse(TEXT("Forced start still needs a map"), Forced.Start(FName(TEXT("host")), true, Launch, &Error));
    TestTrue(TEXT("The forced refusal names the map"), Error.Contains(TEXT("no map")));

    TestTrue(TEXT("Second player joins"), Forced.Join(FName(TEXT("p2")), &Error));
    TestTrue(TEXT("Third player joins"), Forced.Join(FName(TEXT("p3")), &Error));
    TestFalse(TEXT("A map with fewer seats than taken players is refused"),
        Forced.SelectMap(FName(TEXT("host")), TdMapId, &Error));
    TestTrue(TEXT("The refusal names the taken seat"), Error.Contains(TEXT("seat 3 is taken")));
    TestTrue(TEXT("A four-seat map is accepted"), Forced.SelectMap(FName(TEXT("host")), ThirdMapId, &Error));
    TestEqual(TEXT("The lobby grew to the map's seat count"), Forced.GetSeatCount(), 4);
    TestTrue(TEXT("Forced start ignores ready flags"), Forced.Start(FName(TEXT("host")), true, Launch, &Error));
    TestEqual(TEXT("The forced launch seats everybody"), Launch.Players.Num(), 3);
    TestEqual(TEXT("The forced launch carries the new map"), Launch.ContentHash, FString(TEXT("hash-big")));
    return true;
}

/**
 * The snapshot is what a joining guest renders, so a snapshot the host cannot read back is a broken lobby.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLobbyCodecTest,"AkUGC.Core.Rpg.LobbyCodec",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLobbyCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgLobbyTestsPrivate;
    FString Error;

    FAkUGCRpgLobby Lobby;
    if (!TestTrue(TEXT("Open lobby"), OpenDuelLobby(Lobby, Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("Guest readies up"), Lobby.SetReady(FName(TEXT("guest")), true, &Error));

    FString Json;
    if (!TestTrue(TEXT("Snapshot serialized"), Lobby.Serialize(Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("Snapshot names its format"), Json.Contains(TEXT("akugc.rpg.lobby")));

    FAkUGCRpgLobby Restored;
    if (!TestTrue(TEXT("Snapshot deserialized"), FAkUGCRpgLobby::Deserialize(Json, Restored, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("Seat count survives"), Restored.GetSeatCount(), Lobby.GetSeatCount());
    TestEqual(TEXT("Team count survives"), Restored.GetTeamCount(), Lobby.GetTeamCount());
    TestEqual(TEXT("Host survives"), Restored.GetHost(), Lobby.GetHost());
    TestEqual(TEXT("Map id survives"), Restored.GetMapId(), TdMapId);
    TestEqual(TEXT("Map hash survives"), Restored.GetMapHash(), FString(TEXT("hash-td")));
    const FAkUGCRpgLobbySeat* RestoredGuest = Restored.FindSeat(FName(TEXT("guest")));
    if (TestNotNull(TEXT("The guest seat survives the round trip"), RestoredGuest))
    {
        TestTrue(TEXT("Ready flag survives"), RestoredGuest->bReady);
        TestEqual(TEXT("The second seat keeps its player"), RestoredGuest->Slot, 2);
    }

    FAkUGCRpgLobby Ignored;
    TestFalse(TEXT("Foreign json is refused"), FAkUGCRpgLobby::Deserialize(TEXT("{\"hello\":1}"), Ignored, &Error));
    TestTrue(TEXT("The refusal names the format"), Error.Contains(TEXT("format")));
    TestFalse(TEXT("Broken json is refused"), FAkUGCRpgLobby::Deserialize(TEXT("{oops"), Ignored, &Error));

    // The exact spacing of the writer is its own business, so the version digit is found rather than assumed.
    FString BadVersion = Json;
    const int32 VersionAt = BadVersion.Find(TEXT("\"version\""));
    if (TestTrue(TEXT("The snapshot has a version field"), VersionAt != INDEX_NONE))
    {
        int32 DigitAt = INDEX_NONE;
        for (int32 Index = VersionAt; Index < BadVersion.Len(); ++Index)
        {
            if (FChar::IsDigit(BadVersion[Index]))
            {
                DigitAt = Index;
                break;
            }
        }
        if (TestTrue(TEXT("The version field holds a number"), DigitAt != INDEX_NONE))
        {
            BadVersion[DigitAt] = TEXT('9');
            TestFalse(TEXT("An unknown version is refused"), FAkUGCRpgLobby::Deserialize(BadVersion, Ignored, &Error));
            TestTrue(TEXT("The refusal names the version"), Error.Contains(TEXT("version 9")));
        }
    }

    // Two seats claiming the same player, and a host that is not seated, are corruption - not lobby states.
    FString DuplicateSeat = FString::Printf(TEXT("{\"format\":\"akugc.rpg.lobby\",\"version\":1,"
        "\"host\":\"host\",\"seatCount\":2,\"teamCount\":2,\"mapId\":\"%s\",\"mapTitle\":\"Tower Defense\","
        "\"mapHash\":\"hash-td\",\"started\":false,\"closed\":false,\"closedReason\":\"\",\"seats\":["
        "{\"slot\":1,\"name\":\"host\",\"team\":1,\"ready\":false,\"closed\":false,\"host\":true},"
        "{\"slot\":1,\"name\":\"guest\",\"team\":1,\"ready\":false,\"closed\":false,\"host\":false}]}"),
        *TdMapId.ToString());
    TestFalse(TEXT("A seat listed twice is refused"), FAkUGCRpgLobby::Deserialize(DuplicateSeat, Ignored, &Error));
    TestTrue(TEXT("The refusal names the double seat"), Error.Contains(TEXT("twice")));

    const FString Hostless = TEXT("{\"format\":\"akugc.rpg.lobby\",\"version\":1,\"host\":\"host\","
        "\"seatCount\":1,\"teamCount\":2,\"mapId\":\"\",\"mapTitle\":\"\",\"mapHash\":\"\",\"started\":false,"
        "\"closed\":false,\"closedReason\":\"\",\"seats\":[{\"slot\":1,\"name\":\"guest\",\"team\":1,"
        "\"ready\":false,\"closed\":false,\"host\":false}]}");
    TestFalse(TEXT("A snapshot that does not seat its host is refused"),
        FAkUGCRpgLobby::Deserialize(Hostless, Ignored, &Error));
    TestTrue(TEXT("The refusal names the missing host"), Error.Contains(TEXT("does not seat its host")));
    return true;
}
#endif
