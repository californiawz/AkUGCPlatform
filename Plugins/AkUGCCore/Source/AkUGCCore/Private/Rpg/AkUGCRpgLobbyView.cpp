#include "Rpg/AkUGCRpgLobbyView.h"

namespace
{
    inline bool AkUGCRpgLobbyViewFail(FString* Error, const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    }

    inline FString AkUGCRpgLobbyViewInt(int32 Value)
    {
        return FString::FromInt(Value);
    }

    inline FAkUGCRpgLobbyAction AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind Kind, const TCHAR* Op,
        const FString& Arg, bool bEnabled = true)
    {
        FAkUGCRpgLobbyAction Action;
        Action.Kind = Kind;
        Action.Op = Op;
        Action.Arg = Arg;
        Action.bEnabled = bEnabled;
        return Action;
    }
}

const FAkUGCRpgLobbyAction* FAkUGCRpgLobbySeatRow::FindAction(EAkUGCRpgLobbyActionKind Kind) const
{
    return Actions.FindByPredicate([Kind](const FAkUGCRpgLobbyAction& Action) { return Action.Kind == Kind; });
}

const FAkUGCRpgLobbyAction* FAkUGCRpgLobbyMapRow::FindAction(EAkUGCRpgLobbyActionKind Kind) const
{
    return Actions.FindByPredicate([Kind](const FAkUGCRpgLobbyAction& Action) { return Action.Kind == Kind; });
}

const FAkUGCRpgLobbySeatRow* FAkUGCRpgLobbyView::FindSeat(int32 Slot) const
{
    return Seats.FindByPredicate([Slot](const FAkUGCRpgLobbySeatRow& Row) { return Row.Slot == Slot; });
}

const FAkUGCRpgLobbyMapRow* FAkUGCRpgLobbyView::FindMap(int32 Index) const
{
    return Maps.FindByPredicate([Index](const FAkUGCRpgLobbyMapRow& Row) { return Row.Index == Index; });
}

const FAkUGCRpgLobbyAction* FAkUGCRpgLobbyView::FindStartAction() const
{
    return StartActions.FindByPredicate(
        [](const FAkUGCRpgLobbyAction& Action) { return Action.Kind == EAkUGCRpgLobbyActionKind::Start; });
}

bool FAkUGCRpgLobbyView::Build(const FAkUGCRpgLobby& Lobby, FName Viewer, FAkUGCRpgLobbyView& Out, FString* Error)
{
    Out = FAkUGCRpgLobbyView();
    if (Lobby.GetHost().IsNone() || Lobby.GetSeats().Num() == 0)
    {
        return AkUGCRpgLobbyViewFail(Error, TEXT("the lobby is not open"));
    }

    Out.bOpen = Lobby.IsOpen();
    Out.bClosed = Lobby.IsClosed();
    Out.bStarted = Lobby.IsStarted();
    Out.Viewer = Viewer;
    Out.Host = Lobby.GetHost();
    Out.bViewerIsHost = Lobby.IsHost(Viewer);
    Out.MapTitle = Lobby.GetMapTitle();
    Out.MapHash = Lobby.GetMapHash();
    Out.ClosedReason = Lobby.GetClosedReason();
    Out.SeatCount = Lobby.GetSeatCount();
    Out.TeamCount = Lobby.GetTeamCount();
    Out.PlayerCount = Lobby.GetPlayerCount();
    Out.bCanStart = Lobby.CanStart(&Out.StartHint);
    if (Out.bCanStart)
    {
        Out.StartHint.Reset();
    }

    // A viewer that is not seated anywhere may still sit down: `slot <n>` is the verb the host also honours over
    // the wire, so an unseated guest gets the same control as anybody else instead of a dead panel.
    const FAkUGCRpgLobbySeat* OwnSeat = Viewer.IsNone() ? nullptr : Lobby.FindSeat(Viewer);
    const bool bSeated = OwnSeat != nullptr;
    const bool bFrozen = Out.bStarted || Out.bClosed;

    for (const FAkUGCRpgLobbySeat& Seat : Lobby.GetSeats())
    {
        FAkUGCRpgLobbySeatRow Row;
        Row.Slot = Seat.Slot;
        Row.Player = Seat.Player;
        Row.Team = Seat.Team;
        Row.bReady = Seat.bReady;
        Row.bClosed = Seat.bClosed;
        Row.bHost = Seat.bHost;
        Row.bEmpty = !Seat.IsOccupied();
        Row.bSelf = bSeated && Seat.Player == Viewer;
        if (Row.bEmpty)
        {
            Row.Player = FName();
        }
        else if (Row.bReady)
        {
            ++Out.ReadyCount;
        }

        if (!bFrozen)
        {
            if (Row.bSelf)
            {
                Row.Actions.Add(Row.bReady
                    ? AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Unready, TEXT("ready"), TEXT("0"))
                    : AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Ready, TEXT("ready"), TEXT("1")));
                if (Row.Team > AkUGCRpgLobbyLimits::MinTeams)
                {
                    Row.Actions.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::TeamDown, TEXT("team"),
                        AkUGCRpgLobbyViewInt(Row.Team - 1)));
                }
                if (Row.Team < Out.TeamCount)
                {
                    Row.Actions.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::TeamUp, TEXT("team"),
                        AkUGCRpgLobbyViewInt(Row.Team + 1)));
                }
            }
            else if (!bSeated && Row.bEmpty && !Row.bClosed)
            {
                Row.Actions.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Sit, TEXT("slot"),
                    AkUGCRpgLobbyViewInt(Row.Slot)));
            }

            // The host owns the seat table: it can shuffle anybody's team and open or close any seat. A guest keeps
            // its hands off other rows, because the rule that stops it also stops a forged intent on the host.
            if (Out.bViewerIsHost && !Row.bSelf)
            {
                if (!Row.bEmpty && !Row.bClosed)
                {
                    const FString Name = Row.Player.ToString();
                    if (Row.Team > AkUGCRpgLobbyLimits::MinTeams)
                    {
                        Row.Actions.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::TeamDown, TEXT("moveteam"),
                            FString::Printf(TEXT("%s %d"), *Name, Row.Team - 1)));
                    }
                    if (Row.Team < Out.TeamCount)
                    {
                        Row.Actions.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::TeamUp, TEXT("moveteam"),
                            FString::Printf(TEXT("%s %d"), *Name, Row.Team + 1)));
                    }
                }
                Row.Actions.Add(Row.bClosed
                    ? AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::ReopenSeat, TEXT("reopen"),
                        AkUGCRpgLobbyViewInt(Row.Slot))
                    : AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::CloseSeat, TEXT("close"),
                        AkUGCRpgLobbyViewInt(Row.Slot)));
            }
        }
        Out.Seats.Add(MoveTemp(Row));
    }

    Out.Toolbar.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Refresh, TEXT("show"), FString()));
    if (Out.bViewerIsHost)
    {
        Out.Toolbar.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Shuffle, TEXT("shuffle"), FString(),
            !bFrozen));
    }
    if (bSeated)
    {
        Out.Toolbar.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Leave, TEXT("leave"), FString(),
            !Out.bStarted));
    }
    // Chat stays open after the match starts: war3 keeps talking in the room while the game is running.
    Out.Toolbar.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Say, TEXT("say"), FString(), !Out.bClosed));

    Out.StartActions.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::Start, TEXT("start"), FString(),
        Out.bViewerIsHost && Out.bCanStart && !bFrozen));

    int32 Index = 0;
    for (const FAkUGCRpgMapChoice& Choice : Lobby.GetMapChoices())
    {
        ++Index;
        FAkUGCRpgLobbyMapRow Row;
        Row.Index = Index;
        Row.PackageId = Choice.PackageId;
        Row.Title = Choice.Title;
        Row.Author = Choice.Author;
        Row.Version = Choice.Version;
        Row.Seats = Choice.Seats;
        Row.ContentHash = Choice.ContentHash;
        Row.bSelected = Lobby.HasMap() && Choice.PackageId == Lobby.GetMapId();
        Row.Actions.Add(AkUGCRpgLobbyViewMake(EAkUGCRpgLobbyActionKind::SelectMap, TEXT("map"),
            AkUGCRpgLobbyViewInt(Index), Out.bViewerIsHost && !bFrozen));
        Out.Maps.Add(MoveTemp(Row));
    }

    Out.Chat = Lobby.GetChatLog();
    return true;
}

FString FAkUGCRpgLobbyView::RowsSignature() const
{
    // Same idea as FAkUGCRpgLobby::Signature: short, stable and diffable. Actions are folded in as "kind:enabled"
    // so two panels that offer different buttons cannot accidentally agree.
    FString Out = FString::Printf(TEXT("open=%d closed=%d started=%d viewer=%s host=%s self=%d canstart=%d hint=%s map=%s"),
        bOpen ? 1 : 0, bClosed ? 1 : 0, bStarted ? 1 : 0, *Viewer.ToString(), *Host.ToString(),
        bViewerIsHost ? 1 : 0, bCanStart ? 1 : 0, *StartHint, *MapTitle);
    for (const FAkUGCRpgLobbySeatRow& Row : Seats)
    {
        Out += FString::Printf(TEXT(";s%d=%s/t%d/%d/%d/%d/%d"), Row.Slot, *Row.Player.ToString(), Row.Team,
            Row.bReady ? 1 : 0, Row.bClosed ? 1 : 0, Row.bHost ? 1 : 0, Row.bSelf ? 1 : 0);
        for (const FAkUGCRpgLobbyAction& Action : Row.Actions)
        {
            Out += FString::Printf(TEXT("{%d:%d}"), static_cast<int32>(Action.Kind), Action.bEnabled ? 1 : 0);
        }
    }
    for (const FAkUGCRpgLobbyMapRow& Row : Maps)
    {
        Out += FString::Printf(TEXT(";m%d=%s/%d"), Row.Index, *Row.Title, Row.bSelected ? 1 : 0);
        for (const FAkUGCRpgLobbyAction& Action : Row.Actions)
        {
            Out += FString::Printf(TEXT("{%d:%d}"), static_cast<int32>(Action.Kind), Action.bEnabled ? 1 : 0);
        }
    }
    for (const FAkUGCRpgLobbyAction& Action : StartActions)
    {
        Out += FString::Printf(TEXT(";go{%d:%d}"), static_cast<int32>(Action.Kind), Action.bEnabled ? 1 : 0);
    }
    return Out;
}
