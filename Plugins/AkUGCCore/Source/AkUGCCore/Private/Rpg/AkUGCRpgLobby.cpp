#include "Rpg/AkUGCRpgLobby.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
    const TCHAR* const AkUGCRpgLobbyFormatKey = TEXT("format");
    const TCHAR* const AkUGCRpgLobbyVersionKey = TEXT("version");
    const TCHAR* const AkUGCRpgLobbyHostKey = TEXT("host");
    const TCHAR* const AkUGCRpgLobbySeatCountKey = TEXT("seatCount");
    const TCHAR* const AkUGCRpgLobbyTeamCountKey = TEXT("teamCount");
    const TCHAR* const AkUGCRpgLobbyMapIdKey = TEXT("mapId");
    const TCHAR* const AkUGCRpgLobbyMapTitleKey = TEXT("mapTitle");
    const TCHAR* const AkUGCRpgLobbyMapHashKey = TEXT("mapHash");
    const TCHAR* const AkUGCRpgLobbyStartedKey = TEXT("started");
    const TCHAR* const AkUGCRpgLobbyClosedKey = TEXT("closed");
    const TCHAR* const AkUGCRpgLobbyClosedReasonKey = TEXT("closedReason");
    const TCHAR* const AkUGCRpgLobbySeatsKey = TEXT("seats");
    const TCHAR* const AkUGCRpgLobbySlotKey = TEXT("slot");
    const TCHAR* const AkUGCRpgLobbyNameKey = TEXT("name");
    const TCHAR* const AkUGCRpgLobbyTeamKey = TEXT("team");
    const TCHAR* const AkUGCRpgLobbyReadyKey = TEXT("ready");
    const TCHAR* const AkUGCRpgLobbySeatClosedKey = TEXT("closed");
    const TCHAR* const AkUGCRpgLobbySeatHostKey = TEXT("host");
    const TCHAR* const AkUGCRpgLobbyMapsKey = TEXT("maps");
    const TCHAR* const AkUGCRpgLobbyMapAuthorKey = TEXT("mapAuthor");
    const TCHAR* const AkUGCRpgLobbyMapVersionKey = TEXT("mapVersion");
    const TCHAR* const AkUGCRpgLobbyMapSeatsKey = TEXT("mapSeats");

    inline bool AkUGCRpgLobbyFail(FString* Error, const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    }

    FString AkUGCRpgLobbySerializeObject(const TSharedRef<FJsonObject>& Object)
    {
        FString Out;
        const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
        FJsonSerializer::Serialize(Object, Writer);
        return Out;
    }
}

void FAkUGCRpgLobby::Fail(FString* Error, const FString& Message) const
{
    if (Error)
    {
        *Error = Message;
    }
}

bool FAkUGCRpgLobby::RequireOpen(FString* Error) const
{
    if (bClosed)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby is already closed"));
    }
    if (!bOpen)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("no lobby is open"));
    }
    if (bStarted)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("the match has already started"));
    }
    return true;
}

bool FAkUGCRpgLobby::RequireHost(FName Actor, FString* Error) const
{
    if (!IsHost(Actor))
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is not the host"), *Actor.ToString()));
    }
    return true;
}

void FAkUGCRpgLobby::AddEvent(EAkUGCRpgLobbyEventType Type, FName Player, int32 Slot, const FString& Detail)
{
    FAkUGCRpgLobbyEvent Event;
    Event.Type = Type;
    Event.Player = Player;
    Event.Slot = Slot;
    Event.Detail = Detail;
    Events.Add(MoveTemp(Event));
    // The log exists for the HUD and for the tests; an unbounded one would grow the host's memory all match.
    if (Events.Num() > AkUGCRpgLobbyLimits::MaxChatLines)
    {
        Events.RemoveAt(0, Events.Num() - AkUGCRpgLobbyLimits::MaxChatLines);
    }
}

void FAkUGCRpgLobby::ResizeSeats(int32 NewSeatCount)
{
    const int32 Old = Seats.Num();
    Seats.SetNum(NewSeatCount);
    for (int32 Index = 0; Index < NewSeatCount; ++Index)
    {
        if (Index >= Old)
        {
            FAkUGCRpgLobbySeat& Seat = Seats[Index];
            Seat.Slot = Index + 1;
            Seat.Team = 1;
        }
        // Renumbering keeps "slot number == array index + 1" true, so seat and order can never drift apart.
        Seats[Index].Slot = Index + 1;
    }
}

void FAkUGCRpgLobby::ClearReadyFlags()
{
    for (FAkUGCRpgLobbySeat& Seat : Seats)
    {
        Seat.bReady = false;
    }
}

FAkUGCRpgLobbySeat* FAkUGCRpgLobby::FindSeatMutable(FName Player)
{
    if (Player.IsNone())
    {
        return nullptr;
    }
    return Seats.FindByPredicate([Player](const FAkUGCRpgLobbySeat& Seat) { return Seat.Player == Player; });
}

const FAkUGCRpgLobbySeat* FAkUGCRpgLobby::FindSeat(FName Player) const
{
    if (Player.IsNone())
    {
        return nullptr;
    }
    return Seats.FindByPredicate([Player](const FAkUGCRpgLobbySeat& Seat) { return Seat.Player == Player; });
}

FAkUGCRpgLobbySeat* FAkUGCRpgLobby::FindSlotMutable(int32 Slot)
{
    return Seats.IsValidIndex(Slot - 1) ? &Seats[Slot - 1] : nullptr;
}

const FAkUGCRpgLobbySeat* FAkUGCRpgLobby::FindSeatBySlot(int32 Slot) const
{
    return Seats.IsValidIndex(Slot - 1) ? &Seats[Slot - 1] : nullptr;
}

int32 FAkUGCRpgLobby::GetPlayerCount() const
{
    int32 Count = 0;
    for (const FAkUGCRpgLobbySeat& Seat : Seats)
    {
        Count += Seat.IsOccupied() ? 1 : 0;
    }
    return Count;
}

bool FAkUGCRpgLobby::Open(FName HostPlayer, int32 InSeatCount, int32 InTeamCount, FString* Error)
{
    if (HostPlayer.IsNone())
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby needs a host player name"));
    }
    if (InSeatCount < AkUGCRpgLobbyLimits::MinSeats || InSeatCount > AkUGCRpgLobbyLimits::MaxSeats)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby seat count %d is out of range %d..%d"),
            InSeatCount, AkUGCRpgLobbyLimits::MinSeats, AkUGCRpgLobbyLimits::MaxSeats));
    }
    if (InTeamCount < AkUGCRpgLobbyLimits::MinTeams || InTeamCount > AkUGCRpgLobbyLimits::MaxTeams)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby team count %d is out of range %d..%d"),
            InTeamCount, AkUGCRpgLobbyLimits::MinTeams, AkUGCRpgLobbyLimits::MaxTeams));
    }
    MapChoices.Reset();
    Events.Reset();
    ChatLog.Reset();
    Map = FAkUGCRpgMapChoice();
    ClosedReason.Reset();
    Host = HostPlayer;
    TeamCount = InTeamCount;
    bOpen = true;
    bClosed = false;
    bStarted = false;
    Seats.Reset();
    ResizeSeats(InSeatCount);
    // The host owns seat 1, like war3: the room's own seat is never up for grabs.
    Seats[0].Player = Host;
    Seats[0].bHost = true;
    Seats[0].bClosed = false;
    Seats[0].bReady = false;
    AddEvent(EAkUGCRpgLobbyEventType::PlayerJoined, Host, 1, TEXT("host seated"));
    return true;
}

void FAkUGCRpgLobby::Close(const FString& Reason)
{
    if (bClosed)
    {
        return;
    }
    bClosed = true;
    bOpen = false;
    ClosedReason = Reason;
    AddEvent(EAkUGCRpgLobbyEventType::LobbyClosed, Host, INDEX_NONE, Reason);
}

bool FAkUGCRpgLobby::BuildMapChoices(const TArray<FAkUGCRpgPackEntry>& Entries,
    const TMap<FGuid, int32>& SeatsByPackage, TArray<FAkUGCRpgMapChoice>& OutChoices, FString* Error)
{
    OutChoices.Reset();
    if (Entries.Num() > AkUGCRpgLobbyLimits::MaxMapChoices)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("map list holds %d entries (limit %d)"),
            Entries.Num(), AkUGCRpgLobbyLimits::MaxMapChoices));
    }
    for (const FAkUGCRpgPackEntry& Entry : Entries)
    {
        FAkUGCRpgMapChoice Choice;
        Choice.PackageId = Entry.Manifest.PackageId;
        Choice.Title = Entry.Manifest.Title;
        Choice.Author = Entry.Manifest.Author;
        Choice.Version = Entry.Manifest.Version;
        Choice.ContentHash = Entry.Manifest.ContentHash;
        if (!Choice.PackageId.IsValid())
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("map choice '%s' has no package id"),
                *Choice.Title));
        }
        if (Choice.Title.IsEmpty())
        {
            return AkUGCRpgLobbyFail(Error, TEXT("map choice has no title"));
        }
        if (Choice.ContentHash.IsEmpty())
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("map choice '%s' has no content hash"),
                *Choice.Title));
        }
        // Seat count comes from the map's own document (the caller read it); a manifest does not carry it, and
        // guessing here would silently cap a 12-seat map at the default lobby size.
        const int32* Seats = SeatsByPackage.Find(Choice.PackageId);
        Choice.Seats = Seats ? FMath::Clamp(*Seats, 0, AkUGCRpgLobbyLimits::MaxSeats) : 0;
        OutChoices.Add(MoveTemp(Choice));
    }
    // Deterministic order: title, then id. The list order must not depend on the file system or on insertion.
    OutChoices.Sort([](const FAkUGCRpgMapChoice& A, const FAkUGCRpgMapChoice& B)
    {
        const int32 ByTitle = A.Title.Compare(B.Title, ESearchCase::CaseSensitive);
        return ByTitle != 0 ? ByTitle < 0 : A.PackageId.ToString() < B.PackageId.ToString();
    });
    return true;
}

bool FAkUGCRpgLobby::SetMapChoices(const TArray<FAkUGCRpgMapChoice>& InChoices, FString* Error)
{
    if (!RequireOpen(Error))
    {
        return false;
    }
    if (InChoices.Num() > AkUGCRpgLobbyLimits::MaxMapChoices)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("map list holds %d entries (limit %d)"),
            InChoices.Num(), AkUGCRpgLobbyLimits::MaxMapChoices));
    }
    TSet<FString> Seen;
    for (const FAkUGCRpgMapChoice& Choice : InChoices)
    {
        if (!Choice.PackageId.IsValid())
        {
            return AkUGCRpgLobbyFail(Error, TEXT("map choice has no package id"));
        }
        if (Choice.Title.IsEmpty())
        {
            return AkUGCRpgLobbyFail(Error, TEXT("map choice has no title"));
        }
        const FString Id = Choice.PackageId.ToString();
        if (Seen.Contains(Id))
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("map '%s' is listed twice"), *Choice.Title));
        }
        Seen.Add(Id);
    }
    MapChoices = InChoices;
    return true;
}

bool FAkUGCRpgLobby::SelectMap(FName Actor, const FGuid& PackageId, FString* Error)
{
    if (!RequireOpen(Error) || !RequireHost(Actor, Error))
    {
        return false;
    }
    const FAkUGCRpgMapChoice* Choice = MapChoices.FindByPredicate(
        [&PackageId](const FAkUGCRpgMapChoice& Entry) { return Entry.PackageId == PackageId; });
    if (!Choice)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("map %s is not in the lobby's map list"),
            *PackageId.ToString()));
    }
    // A map authors its own seat count; the lobby shrinks or grows to it, which is why a map is only accepted
    // while nobody sits beyond the seats it offers.
    const int32 NewSeatCount = Choice->Seats > 0 ? FMath::Clamp(Choice->Seats, AkUGCRpgLobbyLimits::MinSeats,
        AkUGCRpgLobbyLimits::MaxSeats) : Seats.Num();
    int32 HighestOccupied = 0;
    for (const FAkUGCRpgLobbySeat& Seat : Seats)
    {
        if (Seat.IsOccupied())
        {
            HighestOccupied = FMath::Max(HighestOccupied, Seat.Slot);
        }
    }
    if (HighestOccupied > NewSeatCount)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("map '%s' has %d seats but seat %d is taken"),
            *Choice->Title, NewSeatCount, HighestOccupied));
    }
    Map = *Choice;
    ResizeSeats(NewSeatCount);
    // A different map is a different match: everybody has to look at it again before the host may start.
    ClearReadyFlags();
    AddEvent(EAkUGCRpgLobbyEventType::MapSelected, Actor, INDEX_NONE,
        FString::Printf(TEXT("%s (%d seats)"), *Map.Title, Seats.Num()));
    return true;
}

bool FAkUGCRpgLobby::Join(FName Player, FString* Error)
{
    if (!RequireOpen(Error))
    {
        return false;
    }
    if (Player.IsNone())
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby needs a player name"));
    }
    if (FindSeat(Player))
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is already in this lobby"),
            *Player.ToString()));
    }
    FAkUGCRpgLobbySeat* Seat = Seats.FindByPredicate([](const FAkUGCRpgLobbySeat& InSeat)
    {
        return !InSeat.IsOccupied() && !InSeat.bClosed;
    });
    if (!Seat)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby is full (%d seats)"), Seats.Num()));
    }
    Seat->Player = Player;
    Seat->bHost = false;
    Seat->bReady = false;
    AddEvent(EAkUGCRpgLobbyEventType::PlayerJoined, Player, Seat->Slot, TEXT("joined"));
    return true;
}

bool FAkUGCRpgLobby::Leave(FName Actor, FString* Error)
{
    if (!RequireOpen(Error))
    {
        return false;
    }
    FAkUGCRpgLobbySeat* Seat = FindSeatMutable(Actor);
    if (!Seat)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is not in this lobby"), *Actor.ToString()));
    }
    const int32 Slot = Seat->Slot;
    Seat->Player = FName();
    Seat->bReady = false;
    Seat->bHost = false;
    AddEvent(EAkUGCRpgLobbyEventType::PlayerLeft, Actor, Slot, TEXT("left"));
    if (Actor == Host)
    {
        // war3 does not migrate the host: when the host closes the room, the room is gone.
        Close(TEXT("the host left"));
    }
    return true;
}

bool FAkUGCRpgLobby::SetSeat(FName Actor, FName Target, int32 Slot, FString* Error)
{
    if (!RequireOpen(Error))
    {
        return false;
    }
    if (!IsHost(Actor) && Actor != Target)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' may not move '%s'"), *Actor.ToString(),
            *Target.ToString()));
    }
    if (Target == Host)
    {
        // The host owns the room, not a movable row: moving it would leave the lobby without a host seat.
        return AkUGCRpgLobbyFail(Error, TEXT("the host's seat cannot be moved"));
    }
    FAkUGCRpgLobbySeat* Seat = FindSeatMutable(Target);
    if (!Seat)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is not in this lobby"), *Target.ToString()));
    }
    FAkUGCRpgLobbySeat* Destination = FindSlotMutable(Slot);
    if (!Destination)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("seat %d is out of range 1..%d"), Slot, Seats.Num()));
    }
    if (Destination == Seat)
    {
        return true;
    }
    if (Destination->bHost || Destination->Player == Host)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("the host's seat cannot be taken"));
    }
    if (Destination->IsOccupied())
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("seat %d is taken by '%s'"), Slot,
            *Destination->Player.ToString()));
    }
    if (Destination->bClosed)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("seat %d is closed"), Slot));
    }
    const int32 From = Seat->Slot;
    // Swapping would reorder the application order silently, so the seat is emptied and refilled instead.
    const FName Player = Seat->Player;
    Seat->Player = FName();
    Seat->bReady = false;
    Destination->Player = Player;
    Destination->bReady = false;
    Destination->bHost = false;
    Destination->bClosed = false;
    AddEvent(EAkUGCRpgLobbyEventType::SeatChanged, Target, Slot,
        FString::Printf(TEXT("seat %d -> %d"), From, Slot));
    return true;
}

bool FAkUGCRpgLobby::SetTeam(FName Actor, FName Target, int32 Team, FString* Error)
{
    if (!RequireOpen(Error))
    {
        return false;
    }
    if (!IsHost(Actor) && Actor != Target)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' may not choose '%s's team"), *Actor.ToString(),
            *Target.ToString()));
    }
    if (Team < 1 || Team > TeamCount)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("team %d is out of range 1..%d"), Team, TeamCount));
    }
    FAkUGCRpgLobbySeat* Seat = FindSeatMutable(Target);
    if (!Seat)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is not in this lobby"), *Target.ToString()));
    }
    if (Seat->Team == Team)
    {
        return true;
    }
    Seat->Team = Team;
    // A team change is a different match for that player, so the host may not start on a stale ready flag.
    Seat->bReady = false;
    AddEvent(EAkUGCRpgLobbyEventType::TeamChanged, Target, Seat->Slot,
        FString::Printf(TEXT("team %d"), Team));
    return true;
}

bool FAkUGCRpgLobby::SetReady(FName Actor, bool bReady, FString* Error)
{
    if (!RequireOpen(Error))
    {
        return false;
    }
    FAkUGCRpgLobbySeat* Seat = FindSeatMutable(Actor);
    if (!Seat)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is not in this lobby"), *Actor.ToString()));
    }
    if (bReady && !HasMap())
    {
        return AkUGCRpgLobbyFail(Error, TEXT("choose a map before readying up"));
    }
    if (Seat->bReady == bReady)
    {
        return true;
    }
    Seat->bReady = bReady;
    AddEvent(EAkUGCRpgLobbyEventType::ReadyChanged, Actor, Seat->Slot, bReady ? TEXT("ready") : TEXT("not ready"));
    return true;
}

bool FAkUGCRpgLobby::SetSeatClosed(FName Actor, int32 Slot, bool bCloseSeat, FString* Error)
{
    if (!RequireOpen(Error) || !RequireHost(Actor, Error))
    {
        return false;
    }
    FAkUGCRpgLobbySeat* Seat = FindSlotMutable(Slot);
    if (!Seat)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("seat %d is out of range 1..%d"), Slot, Seats.Num()));
    }
    if (Seat->bHost || Seat->Player == Host)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("the host may not close its own seat"));
    }
    if (Seat->bClosed == bCloseSeat)
    {
        return true;
    }
    Seat->bClosed = bCloseSeat;
    if (bCloseSeat && Seat->IsOccupied())
    {
        // Closing a taken seat kicks its player: a closed seat is not a place anybody may sit.
        const FName Kicked = Seat->Player;
        Seat->Player = FName();
        Seat->bReady = false;
        AddEvent(EAkUGCRpgLobbyEventType::PlayerLeft, Kicked, Slot, TEXT("seat closed"));
    }
    AddEvent(EAkUGCRpgLobbyEventType::SeatChanged, Actor, Slot, bCloseSeat ? TEXT("closed") : TEXT("open"));
    return true;
}

bool FAkUGCRpgLobby::RandomizeTeams(FName Actor, FString* Error)
{
    if (!RequireOpen(Error) || !RequireHost(Actor, Error))
    {
        return false;
    }
    // Deterministic on purpose: round-robin over seat order. A random shuffle would look nicer and be one more
    // thing two machines could disagree about.
    int32 Next = 1;
    for (FAkUGCRpgLobbySeat& Seat : Seats)
    {
        if (!Seat.IsOccupied())
        {
            continue;
        }
        Seat.Team = Next;
        Seat.bReady = false;
        Next = Next % TeamCount + 1;
    }
    AddEvent(EAkUGCRpgLobbyEventType::TeamChanged, Actor, INDEX_NONE, TEXT("teams reshuffled"));
    return true;
}

bool FAkUGCRpgLobby::Chat(FName Actor, const FString& Text, FString* Error)
{
    if (!RequireOpen(Error))
    {
        return false;
    }
    if (!FindSeat(Actor))
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is not in this lobby"), *Actor.ToString()));
    }
    const FString Trimmed = Text.TrimStartAndEnd();
    if (Trimmed.IsEmpty())
    {
        return AkUGCRpgLobbyFail(Error, TEXT("chat line is empty"));
    }
    if (Trimmed.Len() > AkUGCRpgLobbyLimits::MaxChatCharacters)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("chat line is longer than %d characters"),
            AkUGCRpgLobbyLimits::MaxChatCharacters));
    }
    ChatLog.Add(FString::Printf(TEXT("%s: %s"), *Actor.ToString(), *Trimmed));
    if (ChatLog.Num() > AkUGCRpgLobbyLimits::MaxChatLines)
    {
        ChatLog.RemoveAt(0, ChatLog.Num() - AkUGCRpgLobbyLimits::MaxChatLines);
    }
    AddEvent(EAkUGCRpgLobbyEventType::Chat, Actor, INDEX_NONE, Trimmed);
    return true;
}

bool FAkUGCRpgLobby::CanStart(FString* Error) const
{
    if (bStarted)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("the match has already started"));
    }
    if (bClosed || !bOpen)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby is already closed"));
    }
    if (!HasMap())
    {
        return AkUGCRpgLobbyFail(Error, TEXT("the lobby has no map"));
    }
    const FAkUGCRpgLobbySeat* HostSeat = FindSeat(Host);
    if (!HostSeat)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("the lobby has no host"));
    }
    if (GetPlayerCount() <= 0)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("nobody is seated"));
    }
    for (const FAkUGCRpgLobbySeat& Seat : Seats)
    {
        if (!Seat.IsOccupied())
        {
            continue;
        }
        if (Seat.Team < 1 || Seat.Team > TeamCount)
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is on team %d, outside 1..%d"),
                *Seat.Player.ToString(), Seat.Team, TeamCount));
        }
        // The host is the one starting, so it never has to ready up itself; every guest does.
        if (Seat.Player != Host && !Seat.bReady)
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("'%s' is not ready"), *Seat.Player.ToString()));
        }
    }
    return true;
}

bool FAkUGCRpgLobby::Start(FName Actor, bool bForce, FAkUGCRpgLobbyLaunch& OutLaunch, FString* Error)
{
    if (!RequireHost(Actor, Error))
    {
        return false;
    }
    if (bForce)
    {
        if (!RequireOpen(Error))
        {
            return false;
        }
        if (!HasMap())
        {
            return AkUGCRpgLobbyFail(Error, TEXT("the lobby has no map"));
        }
    }
    else if (!CanStart(Error))
    {
        return false;
    }
    OutLaunch = FAkUGCRpgLobbyLaunch();
    OutLaunch.PackageId = Map.PackageId;
    OutLaunch.ContentHash = Map.ContentHash;
    for (const FAkUGCRpgLobbySeat& Seat : Seats)
    {
        if (!Seat.IsOccupied())
        {
            continue;
        }
        OutLaunch.Players.Add(Seat.Player);
        OutLaunch.Teams.Add(Seat.Team);
    }
    bStarted = true;
    AddEvent(EAkUGCRpgLobbyEventType::MatchStarted, Actor, INDEX_NONE,
        FString::Printf(TEXT("%s with %d players"), *Map.Title, OutLaunch.Players.Num()));
    return true;
}

bool FAkUGCRpgLobby::Serialize(FString& OutJson, FString* Error) const
{
    OutJson.Reset();
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(AkUGCRpgLobbyFormatKey, AkUGCRpgLobbyLimits::Format);
    Root->SetNumberField(AkUGCRpgLobbyVersionKey, AkUGCRpgLobbyLimits::FormatVersion);
    Root->SetStringField(AkUGCRpgLobbyHostKey, Host.ToString());
    Root->SetNumberField(AkUGCRpgLobbySeatCountKey, Seats.Num());
    Root->SetNumberField(AkUGCRpgLobbyTeamCountKey, TeamCount);
    Root->SetStringField(AkUGCRpgLobbyMapIdKey, Map.PackageId.ToString());
    Root->SetStringField(AkUGCRpgLobbyMapTitleKey, Map.Title);
    Root->SetStringField(AkUGCRpgLobbyMapHashKey, Map.ContentHash);
    Root->SetBoolField(AkUGCRpgLobbyStartedKey, bStarted);
    Root->SetBoolField(AkUGCRpgLobbyClosedKey, bClosed);
    Root->SetStringField(AkUGCRpgLobbyClosedReasonKey, ClosedReason);
    TArray<TSharedPtr<FJsonValue>> SeatValues;
    for (const FAkUGCRpgLobbySeat& Seat : Seats)
    {
        const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
        Entry->SetNumberField(AkUGCRpgLobbySlotKey, Seat.Slot);
        Entry->SetStringField(AkUGCRpgLobbyNameKey, Seat.Player.ToString());
        Entry->SetNumberField(AkUGCRpgLobbyTeamKey, Seat.Team);
        Entry->SetBoolField(AkUGCRpgLobbyReadyKey, Seat.bReady);
        Entry->SetBoolField(AkUGCRpgLobbySeatClosedKey, Seat.bClosed);
        Entry->SetBoolField(AkUGCRpgLobbySeatHostKey, Seat.bHost);
        SeatValues.Add(MakeShared<FJsonValueObject>(Entry));
    }
    Root->SetArrayField(AkUGCRpgLobbySeatsKey, SeatValues);
    // The map list travels with the snapshot: a guest renders the host's list, so both machines show the same
    // titles and seat counts. It is a read-only mirror - only the host ever selects out of it.
    TArray<TSharedPtr<FJsonValue>> MapValues;
    for (const FAkUGCRpgMapChoice& Choice : MapChoices)
    {
        const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(AkUGCRpgLobbyMapIdKey, Choice.PackageId.ToString());
        Entry->SetStringField(AkUGCRpgLobbyMapTitleKey, Choice.Title);
        Entry->SetStringField(AkUGCRpgLobbyMapAuthorKey, Choice.Author);
        Entry->SetNumberField(AkUGCRpgLobbyMapVersionKey, Choice.Version);
        Entry->SetNumberField(AkUGCRpgLobbyMapSeatsKey, Choice.Seats);
        Entry->SetStringField(AkUGCRpgLobbyMapHashKey, Choice.ContentHash);
        MapValues.Add(MakeShared<FJsonValueObject>(Entry));
    }
    Root->SetArrayField(AkUGCRpgLobbyMapsKey, MapValues);
    OutJson = AkUGCRpgLobbySerializeObject(Root);
    if (OutJson.Len() > AkUGCRpgLobbyLimits::MaxSnapshotBytes)
    {
        OutJson.Reset();
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot is longer than %d bytes"),
            AkUGCRpgLobbyLimits::MaxSnapshotBytes));
    }
    return true;
}

bool FAkUGCRpgLobby::Deserialize(const FString& Json, FAkUGCRpgLobby& Out, FString* Error)
{
    if (Json.Len() > AkUGCRpgLobbyLimits::MaxSnapshotBytes)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot is longer than %d bytes"),
            AkUGCRpgLobbyLimits::MaxSnapshotBytes));
    }
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot is not valid json"));
    }
    FString Format;
    if (!Root->TryGetStringField(AkUGCRpgLobbyFormatKey, Format) || Format != AkUGCRpgLobbyLimits::Format)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot has an unknown format"));
    }
    int32 Version = 0;
    if (!Root->TryGetNumberField(AkUGCRpgLobbyVersionKey, Version)
        || Version < AkUGCRpgLobbyLimits::MinReadableFormatVersion
        || Version > AkUGCRpgLobbyLimits::FormatVersion)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot version %d is not supported"),
            Version));
    }
    FAkUGCRpgLobby Lobby;
    FString HostName;
    if (!Root->TryGetStringField(AkUGCRpgLobbyHostKey, HostName) || HostName.IsEmpty())
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot has no host"));
    }
    int32 SeatCount = 0;
    int32 InTeamCount = 0;
    if (!Root->TryGetNumberField(AkUGCRpgLobbySeatCountKey, SeatCount)
        || SeatCount < AkUGCRpgLobbyLimits::MinSeats || SeatCount > AkUGCRpgLobbyLimits::MaxSeats)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot seat count %d is out of range"),
            SeatCount));
    }
    if (!Root->TryGetNumberField(AkUGCRpgLobbyTeamCountKey, InTeamCount)
        || InTeamCount < AkUGCRpgLobbyLimits::MinTeams || InTeamCount > AkUGCRpgLobbyLimits::MaxTeams)
    {
        return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot team count %d is out of range"),
            InTeamCount));
    }
    Lobby.Host = FName(*HostName);
    Lobby.TeamCount = InTeamCount;
    Lobby.ResizeSeats(SeatCount);
    const TArray<TSharedPtr<FJsonValue>>* SeatValues = nullptr;
    if (!Root->TryGetArrayField(AkUGCRpgLobbySeatsKey, SeatValues) || !SeatValues)
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot has no seats"));
    }
    for (const TSharedPtr<FJsonValue>& Value : *SeatValues)
    {
        const TSharedPtr<FJsonObject> Entry = Value.IsValid() ? Value->AsObject() : nullptr;
        if (!Entry.IsValid())
        {
            return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot holds a seat that is not an object"));
        }
        int32 Slot = 0;
        if (!Entry->TryGetNumberField(AkUGCRpgLobbySlotKey, Slot) || !Lobby.Seats.IsValidIndex(Slot - 1))
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot seat %d is out of range"), Slot));
        }
        FAkUGCRpgLobbySeat& Seat = Lobby.Seats[Slot - 1];
        if (Seat.IsOccupied())
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot lists seat %d twice"), Slot));
        }
        FString Name;
        Entry->TryGetStringField(AkUGCRpgLobbyNameKey, Name);
        Seat.Player = Name.IsEmpty() ? FName() : FName(*Name);
        Entry->TryGetNumberField(AkUGCRpgLobbyTeamKey, Seat.Team);
        Entry->TryGetBoolField(AkUGCRpgLobbyReadyKey, Seat.bReady);
        Entry->TryGetBoolField(AkUGCRpgLobbySeatClosedKey, Seat.bClosed);
        Entry->TryGetBoolField(AkUGCRpgLobbySeatHostKey, Seat.bHost);
        if (Seat.bHost && Seat.Player != Lobby.Host)
        {
            return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot marks a seat as host but names someone else"));
        }
        if (Seat.Player.IsNone() && (Seat.bReady || Seat.bHost))
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot seat %d is empty but ready"),
                Slot));
        }
    }
    if (!Lobby.FindSeat(Lobby.Host))
    {
        return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot does not seat its host"));
    }
    // Players are unique by name: two seats claiming the same player is a corrupt snapshot, not a lobby state.
    TSet<FName> Seen;
    for (const FAkUGCRpgLobbySeat& Seat : Lobby.Seats)
    {
        if (!Seat.IsOccupied())
        {
            continue;
        }
        if (Seen.Contains(Seat.Player))
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot lists '%s' twice"),
                *Seat.Player.ToString()));
        }
        Seen.Add(Seat.Player);
    }
    FString MapId;
    Root->TryGetStringField(AkUGCRpgLobbyMapIdKey, MapId);
    if (!MapId.IsEmpty())
    {
        FGuid Parsed;
        if (!FGuid::Parse(MapId, Parsed))
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot map id '%s' is not a guid"),
                *MapId));
        }
        Lobby.Map.PackageId = Parsed;
        Root->TryGetStringField(AkUGCRpgLobbyMapTitleKey, Lobby.Map.Title);
        Root->TryGetStringField(AkUGCRpgLobbyMapHashKey, Lobby.Map.ContentHash);
        Lobby.Map.Seats = SeatCount;
    }
    Root->TryGetBoolField(AkUGCRpgLobbyStartedKey, Lobby.bStarted);
    Root->TryGetBoolField(AkUGCRpgLobbyClosedKey, Lobby.bClosed);
    Root->TryGetStringField(AkUGCRpgLobbyClosedReasonKey, Lobby.ClosedReason);
    // Version 1 snapshots predate the map list, so a missing array is a valid (empty) list, not an error.
    const TArray<TSharedPtr<FJsonValue>>* MapValues = nullptr;
    if (Root->TryGetArrayField(AkUGCRpgLobbyMapsKey, MapValues) && MapValues)
    {
        if (MapValues->Num() > AkUGCRpgLobbyLimits::MaxMapChoices)
        {
            return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot lists %d maps, cap is %d"),
                MapValues->Num(), AkUGCRpgLobbyLimits::MaxMapChoices));
        }
        for (const TSharedPtr<FJsonValue>& Value : *MapValues)
        {
            // Type-check before touching AsObject(): the engine's AsObject() only logs on a mismatch and hands back
            // an empty object, which would let a corrupt map list through as "a map with no id".
            if (!Value.IsValid() || Value->Type != EJson::Object)
            {
                return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot holds a map that is not an object"));
            }
            const TSharedPtr<FJsonObject> Entry = Value->AsObject();
            if (!Entry.IsValid())
            {
                return AkUGCRpgLobbyFail(Error, TEXT("lobby snapshot holds a map that is not an object"));
            }
            FString MapIdText;
            FAkUGCRpgMapChoice Choice;
            if (!Entry->TryGetStringField(AkUGCRpgLobbyMapIdKey, MapIdText) || !FGuid::Parse(MapIdText, Choice.PackageId))
            {
                return AkUGCRpgLobbyFail(Error, FString::Printf(TEXT("lobby snapshot map id '%s' is not a guid"),
                    *MapIdText));
            }
            Entry->TryGetStringField(AkUGCRpgLobbyMapTitleKey, Choice.Title);
            Entry->TryGetStringField(AkUGCRpgLobbyMapAuthorKey, Choice.Author);
            Entry->TryGetNumberField(AkUGCRpgLobbyMapVersionKey, Choice.Version);
            Entry->TryGetNumberField(AkUGCRpgLobbyMapSeatsKey, Choice.Seats);
            Entry->TryGetStringField(AkUGCRpgLobbyMapHashKey, Choice.ContentHash);
            Lobby.MapChoices.Add(Choice);
        }
    }
    Lobby.bOpen = !Lobby.bClosed;
    Out = MoveTemp(Lobby);
    return true;
}

FString FAkUGCRpgLobby::Signature() const
{
    // Not JSON on purpose: this string is only ever compared or logged, so it stays short and diffable. It carries
    // exactly what the wire carries - the chat log is local colour, not lobby state, and is left out.
    FString Out = FString::Printf(TEXT("host=%s seats=%d teams=%d players=%d map=%s hash=%s title=%s started=%d closed=%d"),
        *Host.ToString(), Seats.Num(), TeamCount, GetPlayerCount(), *Map.PackageId.ToString(), *Map.ContentHash,
        *Map.Title, bStarted ? 1 : 0, bClosed ? 1 : 0);
    for (const FAkUGCRpgLobbySeat& Seat : Seats)
    {
        Out += FString::Printf(TEXT(";s%d=%s/%d/%d/%d/%d"), Seat.Slot, *Seat.Player.ToString(), Seat.Team,
            Seat.bReady ? 1 : 0, Seat.bClosed ? 1 : 0, Seat.bHost ? 1 : 0);
    }
    for (const FAkUGCRpgMapChoice& Choice : MapChoices)
    {
        Out += FString::Printf(TEXT(";m%s=%s/%d/%d"), *Choice.PackageId.ToString(), *Choice.Title, Choice.Version,
            Choice.Seats);
    }
    return Out;
}
