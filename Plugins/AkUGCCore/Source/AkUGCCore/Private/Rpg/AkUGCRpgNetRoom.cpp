#include "Rpg/AkUGCRpgNetRoom.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
    const TCHAR* const AkUGCRpgNetRoomFormatKey = TEXT("format");
    const TCHAR* const AkUGCRpgNetRoomVersionKey = TEXT("version");
    const TCHAR* const AkUGCRpgNetRoomFrameKey = TEXT("frame");
    const TCHAR* const AkUGCRpgNetRoomCommandsKey = TEXT("commands");
}

// ---------------------------------------------------------------- frame broadcast

bool FAkUGCRpgRoomFrame::Validate(FString* Error) const
{
    auto Fail = [Error](const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    };
    if (Frame < 0)
    {
        return Fail(TEXT("room frame number is negative"));
    }
    if (Commands.Num() <= 0 || Commands.Num() > AkUGCRpgNetLimits::MaxPlayers)
    {
        return Fail(FString::Printf(TEXT("room frame %d carries %d commands (expected 1..%d)"),
            Frame, Commands.Num(), AkUGCRpgNetLimits::MaxPlayers));
    }
    for (const FString& Command : Commands)
    {
        // The whole point of a relay is that it only ever forwards commands it can itself read; a frame that
        // contains something else is either corrupt or hostile and must never reach the simulation.
        FAkUGCRpgNetCommand Parsed;
        FString ParseError;
        if (!FAkUGCRpgNetCommandCodec::Deserialize(Command, Parsed, &ParseError))
        {
            return Fail(FString::Printf(TEXT("room frame %d holds an invalid command: %s"), Frame, *ParseError));
        }
        if (Parsed.Frame != Frame)
        {
            return Fail(FString::Printf(TEXT("room frame %d holds a command for frame %d"), Frame, Parsed.Frame));
        }
    }
    return true;
}

bool FAkUGCRpgRoomFrame::Serialize(const FAkUGCRpgRoomFrame& In, FString& OutJson, FString* Error)
{
    OutJson.Reset();
    if (!In.Validate(Error))
    {
        return false;
    }
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(AkUGCRpgNetRoomFormatKey, AkUGCRpgNetRoomLimits::FrameFormat);
    Root->SetNumberField(AkUGCRpgNetRoomVersionKey, AkUGCRpgNetRoomLimits::FrameFormatVersion);
    Root->SetNumberField(AkUGCRpgNetRoomFrameKey, In.Frame);
    TArray<TSharedPtr<FJsonValue>> Values;
    Values.Reserve(In.Commands.Num());
    for (const FString& Command : In.Commands)
    {
        Values.Add(MakeShared<FJsonValueString>(Command));
    }
    Root->SetArrayField(AkUGCRpgNetRoomCommandsKey, Values);

    FString Text;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        if (Error)
        {
            *Error = TEXT("failed to serialize room frame");
        }
        return false;
    }
    if (Text.Len() > AkUGCRpgNetRoomLimits::MaxFrameJsonBytes)
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("room frame exceeds %d bytes"), AkUGCRpgNetRoomLimits::MaxFrameJsonBytes);
        }
        return false;
    }
    OutJson = MoveTemp(Text);
    return true;
}

bool FAkUGCRpgRoomFrame::Deserialize(const FString& Json, FAkUGCRpgRoomFrame& Out, FString* Error)
{
    auto Fail = [Error](const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    };
    if (Json.Len() > AkUGCRpgNetRoomLimits::MaxFrameJsonBytes)
    {
        return Fail(FString::Printf(TEXT("room frame exceeds %d bytes"), AkUGCRpgNetRoomLimits::MaxFrameJsonBytes));
    }
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return Fail(TEXT("room frame is not valid JSON"));
    }
    FString Format;
    if (!Root->TryGetStringField(AkUGCRpgNetRoomFormatKey, Format) || Format != AkUGCRpgNetRoomLimits::FrameFormat)
    {
        return Fail(TEXT("room frame does not carry the RPG room format marker"));
    }
    double Version = 0.0;
    if (!Root->TryGetNumberField(AkUGCRpgNetRoomVersionKey, Version)
        || FMath::RoundToInt(Version) != AkUGCRpgNetRoomLimits::FrameFormatVersion)
    {
        return Fail(TEXT("room frame format version is not supported"));
    }
    double FrameNumber = 0.0;
    if (!Root->TryGetNumberField(AkUGCRpgNetRoomFrameKey, FrameNumber))
    {
        return Fail(TEXT("room frame has no frame number"));
    }
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    if (!Root->TryGetArrayField(AkUGCRpgNetRoomCommandsKey, Values) || !Values)
    {
        return Fail(TEXT("room frame has no command list"));
    }
    FAkUGCRpgRoomFrame Parsed;
    Parsed.Frame = FMath::RoundToInt(FrameNumber);
    Parsed.Commands.Reserve(Values->Num());
    for (const TSharedPtr<FJsonValue>& Value : *Values)
    {
        FString Command;
        if (!Value.IsValid() || !Value->TryGetString(Command))
        {
            return Fail(TEXT("room frame holds a non-text command"));
        }
        Parsed.Commands.Add(MoveTemp(Command));
    }
    if (!Parsed.Validate(Error))
    {
        return false;
    }
    Out = MoveTemp(Parsed);
    return true;
}

// ---------------------------------------------------------------- host relay

bool FAkUGCRpgRoomRelay::Configure(const TArray<FName>& PlayerIds, int32 InFrameMilliseconds,
    double InPeerTimeoutSeconds, int32 InMaxTimeoutsBeforeDrop, FString* Error)
{
    if (!Session.Configure(PlayerIds, InFrameMilliseconds, Error))
    {
        return false;
    }
    if (InPeerTimeoutSeconds < AkUGCRpgNetRoomLimits::MinPeerTimeoutSeconds
        || InPeerTimeoutSeconds > AkUGCRpgNetRoomLimits::MaxPeerTimeoutSeconds)
    {
        Fail(Error, FString::Printf(TEXT("peer timeout %.2fs is outside %.2f..%.2f"),
            InPeerTimeoutSeconds, AkUGCRpgNetRoomLimits::MinPeerTimeoutSeconds,
            AkUGCRpgNetRoomLimits::MaxPeerTimeoutSeconds));
        return false;
    }
    if (InMaxTimeoutsBeforeDrop < 1 || InMaxTimeoutsBeforeDrop > AkUGCRpgNetRoomLimits::MaxTimeoutsBeforeDrop)
    {
        Fail(Error, FString::Printf(TEXT("drop threshold %d is outside 1..%d"),
            InMaxTimeoutsBeforeDrop, AkUGCRpgNetRoomLimits::MaxTimeoutsBeforeDrop));
        return false;
    }
    Players = PlayerIds;
    Peers.Reset();
    HostHashes.Reset();
    Events.Reset();
    PeerTimeoutSeconds = InPeerTimeoutSeconds;
    MaxTimeoutsBeforeDrop = InMaxTimeoutsBeforeDrop;
    AccumulatedSeconds = 0.0;
    ReleasedFrames = 0;
    bConfigured = true;
    bClosed = false;
    bDesync = false;
    DesyncDetail.Reset();
    return true;
}

void FAkUGCRpgRoomRelay::CloseRoom()
{
    if (!bClosed)
    {
        bClosed = true;
        AddEvent(EAkUGCRpgRoomEventType::RoomClosed, INDEX_NONE, NAME_None, INDEX_NONE,
            bDesync ? DesyncDetail : FString(TEXT("room closed")));
    }
}

FAkUGCRpgRoomRelay::FPeer* FAkUGCRpgRoomRelay::FindPeer(int32 ConnectionId)
{
    return Peers.FindByPredicate([ConnectionId](const FPeer& Peer) { return Peer.ConnectionId == ConnectionId; });
}

const FAkUGCRpgRoomRelay::FPeer* FAkUGCRpgRoomRelay::FindPeer(int32 ConnectionId) const
{
    return Peers.FindByPredicate([ConnectionId](const FPeer& Peer) { return Peer.ConnectionId == ConnectionId; });
}

const FAkUGCRpgRoomRelay::FPeer* FAkUGCRpgRoomRelay::FindPeer(FName Player) const
{
    return Peers.FindByPredicate([Player](const FPeer& Peer) { return Peer.Player == Player; });
}

FAkUGCRpgRoomRelay::FPeer* FAkUGCRpgRoomRelay::FindPeer(FName Player)
{
    return Peers.FindByPredicate([Player](const FPeer& Peer) { return Peer.Player == Player; });
}

void FAkUGCRpgRoomRelay::AddEvent(EAkUGCRpgRoomEventType Type, int32 ConnectionId, FName Player, int32 Frame,
    const FString& Detail)
{
    if (Events.Num() >= AkUGCRpgNetRoomLimits::MaxRoomEvents)
    {
        Events.RemoveAt(0, Events.Num() - AkUGCRpgNetRoomLimits::MaxRoomEvents + 1);
    }
    FAkUGCRpgRoomEvent Event;
    Event.Type = Type;
    Event.ConnectionId = ConnectionId;
    Event.Player = Player;
    Event.Frame = Frame;
    Event.Detail = Detail;
    Event.Slot = Player.IsNone() ? INDEX_NONE : Players.IndexOfByKey(Player);
    Events.Add(MoveTemp(Event));
}

void FAkUGCRpgRoomRelay::Fail(FString* Error, const FString& Message) const
{
    if (Error)
    {
        *Error = Message;
    }
}

bool FAkUGCRpgRoomRelay::Join(int32 ConnectionId, FAkUGCRpgRoomSlot& OutSlot, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room is not configured"));
        return false;
    }
    if (bClosed)
    {
        Fail(Error, TEXT("room is closed"));
        return false;
    }
    if (ConnectionId == INDEX_NONE)
    {
        Fail(Error, TEXT("connection id is invalid"));
        return false;
    }
    if (FindPeer(ConnectionId))
    {
        Fail(Error, FString::Printf(TEXT("connection %d already joined"), ConnectionId));
        return false;
    }
    // Leaving frees the slot again, which is what lets a reconnecting player step back into their own seat
    // instead of being handed a stranger's units.
    for (const FName& Player : Players)
    {
        if (FindPeer(Player))
        {
            continue;
        }
        FPeer Peer;
        Peer.ConnectionId = ConnectionId;
        Peer.Player = Player;
        Peers.Add(Peer);
        OutSlot.Slot = Players.IndexOfByKey(Player);
        OutSlot.Player = Player;
        AddEvent(EAkUGCRpgRoomEventType::PeerJoined, ConnectionId, Player, INDEX_NONE,
            FString::Printf(TEXT("connection %d took slot %d"), ConnectionId, OutSlot.Slot));
        return true;
    }
    Fail(Error, FString::Printf(TEXT("room is full (%d slots)"), Players.Num()));
    return false;
}

bool FAkUGCRpgRoomRelay::Reconnect(int32 ConnectionId, FName Player, FAkUGCRpgRoomSlot& OutSlot, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room is not configured"));
        return false;
    }
    if (bClosed)
    {
        Fail(Error, TEXT("room is closed"));
        return false;
    }
    if (ConnectionId == INDEX_NONE)
    {
        Fail(Error, TEXT("connection id is invalid"));
        return false;
    }
    const int32 Slot = Players.IndexOfByKey(Player);
    if (Slot == INDEX_NONE)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is not a seat in this room"), *Player.ToString()));
        return false;
    }
    const FPeer* Existing = FindPeer(Player);
    if (Existing && !Existing->bDropped)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is still connected as connection %d"), *Player.ToString(),
            Existing->ConnectionId));
        return false;
    }
    if (FindPeer(ConnectionId))
    {
        Fail(Error, FString::Printf(TEXT("connection %d already joined"), ConnectionId));
        return false;
    }
    // The seat is reclaimed, not reassigned: same slot index, same units, clean lag state.
    Peers.RemoveAll([Player](const FPeer& Candidate) { return Candidate.Player == Player; });
    FPeer Peer;
    Peer.ConnectionId = ConnectionId;
    Peer.Player = Player;
    Peers.Add(Peer);
    OutSlot.Slot = Slot;
    OutSlot.Player = Player;
    AddEvent(EAkUGCRpgRoomEventType::PeerReconnected, ConnectionId, Player, INDEX_NONE,
        FString::Printf(TEXT("connection %d reclaimed slot %d"), ConnectionId, Slot));
    return true;
}

bool FAkUGCRpgRoomRelay::Leave(int32 ConnectionId, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room is not configured"));
        return false;
    }
    const FPeer* Peer = FindPeer(ConnectionId);
    if (!Peer)
    {
        Fail(Error, FString::Printf(TEXT("connection %d has not joined"), ConnectionId));
        return false;
    }
    const FName Player = Peer->Player;
    Peers.RemoveAll([ConnectionId](const FPeer& Candidate) { return Candidate.ConnectionId == ConnectionId; });
    // A leaving player must not stall the match: their slot is NoOp'd for every frame still owed.
    Session.Idle(Player);
    AddEvent(EAkUGCRpgRoomEventType::PeerLeft, ConnectionId, Player, INDEX_NONE,
        FString::Printf(TEXT("connection %d left"), ConnectionId));
    return true;
}

TArray<int32> FAkUGCRpgRoomRelay::GetConnectionIds() const
{
    TArray<int32> Ids;
    Ids.Reserve(Peers.Num());
    for (const FPeer& Peer : Peers)
    {
        if (!Peer.bDropped)
        {
            Ids.Add(Peer.ConnectionId);
        }
    }
    return Ids;
}

bool FAkUGCRpgRoomRelay::FindSlot(int32 ConnectionId, FAkUGCRpgRoomSlot& OutSlot) const
{
    for (const FPeer& Peer : Peers)
    {
        if (Peer.ConnectionId == ConnectionId)
        {
            OutSlot.Slot = Players.IndexOfByKey(Peer.Player);
            OutSlot.Player = Peer.Player;
            return true;
        }
    }
    return false;
}

int32 FAkUGCRpgRoomRelay::FindConnection(FName Player) const
{
    const FPeer* Peer = FindPeer(Player);
    return Peer ? Peer->ConnectionId : INDEX_NONE;
}

FName FAkUGCRpgRoomRelay::GetPlayerForConnection(int32 ConnectionId) const
{
    const FPeer* Peer = FindPeer(ConnectionId);
    return Peer ? Peer->Player : NAME_None;
}

bool FAkUGCRpgRoomRelay::IsDropped(FName Player) const
{
    const FPeer* Peer = FindPeer(Player);
    return Peer && Peer->bDropped;
}

int32 FAkUGCRpgRoomRelay::GetTimeoutCount(FName Player) const
{
    const FPeer* Peer = FindPeer(Player);
    return Peer ? Peer->Timeouts : 0;
}

bool FAkUGCRpgRoomRelay::Submit(int32 ConnectionId, const FString& CommandJson, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room is not configured"));
        return false;
    }
    if (bClosed)
    {
        Fail(Error, TEXT("room is closed"));
        return false;
    }
    FPeer* Peer = FindPeer(ConnectionId);
    if (!Peer)
    {
        Fail(Error, FString::Printf(TEXT("connection %d has not joined"), ConnectionId));
        return false;
    }
    if (Spectators.Contains(Peer->Player))
    {
        // A spectator keeps talking to the room so it stays in sync; what it says is simply not applied. Refusing the
        // command outright would make the watcher fall behind and stop receiving the very frames it is watching.
        return Session.Idle(Peer->Player, Error);
    }
    if (Peer->bDropped)
    {
        Fail(Error, FString::Printf(TEXT("'%s' was dropped and can no longer drive anything"),
            *Peer->Player.ToString()));
        return false;
    }
    FAkUGCRpgNetCommand Command;
    if (!FAkUGCRpgNetCommandCodec::Deserialize(CommandJson, Command, Error))
    {
        return false;
    }
    if (Command.Player != Peer->Player)
    {
        // Rewriting the slot would hide a cheating client; refusing it names the problem instead.
        Fail(Error, FString::Printf(TEXT("connection %d owns '%s' but its command names '%s'"),
            ConnectionId, *Peer->Player.ToString(), *Command.Player.ToString()));
        return false;
    }
    return Session.SubmitCommand(Command, Error);
}

bool FAkUGCRpgRoomRelay::SubmitHost(FName Player, EAkUGCRpgNetCommandType Type, FName Actor, FName Key,
    FName Target, FVector Location, int32 Slot, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room is not configured"));
        return false;
    }
    if (bClosed)
    {
        Fail(Error, TEXT("room is closed"));
        return false;
    }
    const FPeer* Peer = FindPeer(Player);
    if (Peer && Peer->bDropped)
    {
        Fail(Error, FString::Printf(TEXT("'%s' was dropped and can no longer drive anything"),
            *Player.ToString()));
        return false;
    }
    return Session.QueueLocal(Player, Type, Actor, Key, Target, Location, Slot, Error);
}

bool FAkUGCRpgRoomRelay::SetSpectator(FName Player, bool bSpectator, FString* Error)
{
    if (Players.IndexOfByKey(Player) == INDEX_NONE)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is not a seat in this room"), *Player.ToString()));
        return false;
    }
    if (bSpectator)
    {
        Spectators.Add(Player);
    }
    else
    {
        Spectators.Remove(Player);
    }
    AddEvent(EAkUGCRpgRoomEventType::PeerLeft, FindPeer(Player) ? FindPeer(Player)->ConnectionId : INDEX_NONE, Player,
        INDEX_NONE, bSpectator ? TEXT("now spectating") : TEXT("playing again"));
    return true;
}

bool FAkUGCRpgRoomRelay::Tick(double DeltaSeconds, FAkUGCRpgRuntime& Runtime,
    TArray<FAkUGCRpgRoomFrame>& OutFrames, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room is not configured"));
        return false;
    }
    if (bClosed)
    {
        // A closed room is a dead match, not an error: the caller keeps ticking and gets no frames.
        return true;
    }
    if (DeltaSeconds < 0.0 || !FMath::IsFinite(DeltaSeconds))
    {
        Fail(Error, TEXT("room tick received an invalid delta time"));
        return false;
    }
    const int32 Frame = Session.GetFrame();
    const double FrameSeconds = Session.GetFrameSeconds();

    // Empty seats never stall a match: an unoccupied slot is simply idle, which is what war3's lobby does when
    // a player slot is left open. Only an occupied slot can hold the clock hostage, and only until its timeout.
    for (const FName& Player : Players)
    {
        if (Spectators.Contains(Player) && !Session.HasCommand(Frame, Player))
        {
            // A spectator never owes a command: the frame is stamped NoOp on its behalf instead of waiting.
            if (!Session.Idle(Player, Error))
            {
                return false;
            }
            continue;
        }
        if (!FindPeer(Player) && !Session.HasCommand(Frame, Player))
        {
            if (!Session.Idle(Player, Error))
            {
                return false;
            }
        }
    }

    // Lag guard: whoever still owes a command for the frame we are on is given PeerTimeoutSeconds, then
    // spoken for, so a silent or disconnected peer degrades into "idle" instead of hanging the whole match.
    for (FPeer& Peer : Peers)
    {
        if (Session.HasCommand(Frame, Peer.Player))
        {
            Peer.LagSeconds = 0.0;
            continue;
        }
        Peer.LagSeconds += DeltaSeconds;
        if (Peer.LagSeconds < PeerTimeoutSeconds)
        {
            continue;
        }
        if (!Session.Idle(Peer.Player, Error))
        {
            return false;
        }
        Peer.LagSeconds = 0.0;
        if (Peer.bDropped)
        {
            continue; // already declared gone; it keeps being spoken for, silently.
        }
        ++Peer.Timeouts;
        AddEvent(EAkUGCRpgRoomEventType::PeerTimedOut, Peer.ConnectionId, Peer.Player, Frame,
            FString::Printf(TEXT("'%s' missed frame %d"), *Peer.Player.ToString(), Frame));
        if (Peer.Timeouts >= MaxTimeoutsBeforeDrop)
        {
            Peer.bDropped = true;
            AddEvent(EAkUGCRpgRoomEventType::PeerDropped, Peer.ConnectionId, Peer.Player, Frame,
                FString::Printf(TEXT("'%s' dropped after %d timeouts"), *Peer.Player.ToString(), Peer.Timeouts));
        }
    }

    AccumulatedSeconds += DeltaSeconds;
    // A long hitch must not let the clock run away: catching up is capped, the rest is dropped like war3 does.
    AccumulatedSeconds = FMath::Min(AccumulatedSeconds,
        FrameSeconds * static_cast<double>(AkUGCRpgNetLimits::MaxFrameLag));

    int32 Released = 0;
    const int32 FrameBefore = Session.GetFrame();
    const int32 ReleasedBefore = ReleasedFrames;
    while (Released < AkUGCRpgNetRoomLimits::MaxFramesPerTick
        && AccumulatedSeconds >= FrameSeconds
        && Session.CountReadyFrames() > 0)
    {
        const int32 DueFrame = Session.GetFrame();
        // Run the frame first, then broadcast exactly what ran: a frame that was sent with the pre-demotion command
        // list would make every peer apply a different world than the host - which is what a spectator replaying from
        // frame 0 then hashed differently at frame 82.
        TArray<FAkUGCRpgNetCommand> Applied;
        if (!Session.Advance(Runtime, Error, &Applied))
        {
            return false;
        }
        FAkUGCRpgRoomFrame Broadcast;
        Broadcast.Frame = DueFrame;
        Broadcast.Commands.Reserve(Applied.Num());
        for (const FAkUGCRpgNetCommand& Command : Applied)
        {
            FString Json;
            if (!FAkUGCRpgNetCommandCodec::Serialize(Command, Json, Error))
            {
                return false;
            }
            Broadcast.Commands.Add(MoveTemp(Json));
        }
        HostHashes.Add(DueFrame, Session.GetFrameHash());
        while (HostHashes.Num() > AkUGCRpgNetRoomLimits::HostHashHistory)
        {
            int32 Oldest = MAX_int32;
            for (const TPair<int32, FString>& Pair : HostHashes)
            {
                Oldest = FMath::Min(Oldest, Pair.Key);
            }
            HostHashes.Remove(Oldest);
        }
        OutFrames.Add(MoveTemp(Broadcast));
        AccumulatedSeconds -= FrameSeconds;
        ++Released;
        ++ReleasedFrames;
    }
    // Invariant: the session may only advance over frames that were actually handed out. A frame that is advanced
    // without being released never reaches the peers, never enters the host's resend history and breaks the
    // recorder's contiguity - which is exactly how a spectator got stuck on a frame nobody could send it.
    const int32 Advanced = Session.GetFrame() - FrameBefore;
    const int32 ReleasedNow = ReleasedFrames - ReleasedBefore;
    if (Advanced != ReleasedNow)
    {
        Fail(Error, FString::Printf(TEXT("relay advanced %d frame(s) but released %d"), Advanced, ReleasedNow));
        return false;
    }
    return true;
}

bool FAkUGCRpgRoomRelay::ExportState(const FAkUGCRpgRuntime& Runtime, FAkUGCRpgStatePack& Out, FString* Error) const
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room relay is not configured"));
        return false;
    }
    if (Session.GetFrame() <= 0)
    {
        Fail(Error, TEXT("no frame has run yet, so there is no state to export"));
        return false;
    }
    if (!FAkUGCRpgStateCodec::Encode(Runtime.GetSnapshot(), Out.State, Error))
    {
        return false;
    }
    // The session counts the *next* frame; the state belongs to the one that just finished.
    Out.Frame = Session.GetFrame() - 1;
    Out.Hash = Session.GetFrameHash();
    return Out.IsValid(Error);
}

bool FAkUGCRpgRoomRelay::ReportHash(FName Player, int32 Frame, const FString& Hash, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room is not configured"));
        return false;
    }
    if (bDesync)
    {
        Fail(Error, FString::Printf(TEXT("room already desynced at frame %d: %s"), Session.GetDesyncFrame(),
            *DesyncDetail));
        return false;
    }
    if (Players.IndexOfByKey(Player) == INDEX_NONE)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is not a slot of this room"), *Player.ToString()));
        return false;
    }
    FString HostHash;
    if (!FindHostHash(Frame, HostHash))
    {
        // Pruned or never released; nothing to compare against, and staying quiet beats a false desync report.
        return true;
    }
    if (HostHash == Hash)
    {
        return true;
    }
    bDesync = true;
    Session.CompareRemoteHash(Frame, Hash, nullptr);
    DesyncDetail = FString::Printf(TEXT("'%s' hashed frame %d as %s, host has %s"),
        *Player.ToString(), Frame, *Hash, *HostHash);
    AddEvent(EAkUGCRpgRoomEventType::Desync, FindConnection(Player), Player, Frame, DesyncDetail);
    CloseRoom();
    Fail(Error, DesyncDetail);
    return false;
}

bool FAkUGCRpgRoomRelay::FindHostHash(int32 Frame, FString& OutHash) const
{
    if (const FString* Hash = HostHashes.Find(Frame))
    {
        OutHash = *Hash;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- peer client

bool FAkUGCRpgRoomClient::Configure(const TArray<FName>& PlayerIds, FName InLocalPlayer,
    int32 InFrameMilliseconds, FString* Error)
{
    if (!Session.Configure(PlayerIds, InFrameMilliseconds, Error))
    {
        return false;
    }
    if (PlayerIds.IndexOfByKey(InLocalPlayer) == INDEX_NONE)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is not a slot of this room"), *InLocalPlayer.ToString()));
        return false;
    }
    LocalPlayer = InLocalPlayer;
    Buffered.Reset();
    bConfigured = true;
    return true;
}

void FAkUGCRpgRoomClient::Fail(FString* Error, const FString& Message) const
{
    if (Error)
    {
        *Error = Message;
    }
}

bool FAkUGCRpgRoomClient::VerifyMapHash(const FString& HostMapHash, FString* Error) const
{
    if (HostMapHash.IsEmpty())
    {
        Fail(Error, TEXT("host did not send a map hash"));
        return false;
    }
    if (LocalMapHash.IsEmpty())
    {
        Fail(Error, TEXT("local map hash is unknown; cannot verify the host's map"));
        return false;
    }
    if (!HostMapHash.Equals(LocalMapHash, ESearchCase::IgnoreCase))
    {
        Fail(Error, FString::Printf(TEXT("map hash mismatch: host %s, local %s"),
            *HostMapHash, *LocalMapHash));
        return false;
    }
    return true;
}

bool FAkUGCRpgRoomClient::HasPendingGap() const
{
    return Buffered.Num() > 0 && !Buffered.Contains(Session.GetFrame());
}

bool FAkUGCRpgRoomClient::ReceiveFrame(const FAkUGCRpgRoomFrame& InFrame, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room client is not configured"));
        return false;
    }
    if (!InFrame.Validate(Error))
    {
        return false;
    }
    if (InFrame.Commands.Num() != Session.GetPlayerCount())
    {
        Fail(Error, FString::Printf(TEXT("frame %d carries %d commands but the room has %d slots"),
            InFrame.Frame, InFrame.Commands.Num(), Session.GetPlayerCount()));
        return false;
    }
    if (InFrame.Frame < Session.GetFrame())
    {
        Fail(Error, FString::Printf(TEXT("frame %d is already history (peer is at frame %d)"),
            InFrame.Frame, Session.GetFrame()));
        return false;
    }
    if (Buffered.Contains(InFrame.Frame))
    {
        Fail(Error, FString::Printf(TEXT("frame %d was already received"), InFrame.Frame));
        return false;
    }
    if (InFrame.Frame > Session.GetFrame() + AkUGCRpgNetRoomLimits::MaxBufferedFrames
        || Buffered.Num() >= AkUGCRpgNetRoomLimits::MaxBufferedFrames)
    {
        Fail(Error, FString::Printf(TEXT("frame %d is too far ahead of the peer (frame %d)"),
            InFrame.Frame, Session.GetFrame()));
        return false;
    }
    Buffered.Add(InFrame.Frame, InFrame);
    return true;
}

bool FAkUGCRpgRoomClient::ReceiveFrameJson(const FString& Json, FString* Error)
{
    FAkUGCRpgRoomFrame Parsed;
    if (!FAkUGCRpgRoomFrame::Deserialize(Json, Parsed, Error))
    {
        return false;
    }
    return ReceiveFrame(Parsed, Error);
}

bool FAkUGCRpgRoomClient::AdoptState(const FAkUGCRpgStatePack& Pack, FAkUGCRpgRuntime& Runtime, FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room client is not configured"));
        return false;
    }
    if (!Pack.IsValid(Error))
    {
        return false;
    }
    FAkUGCRpgSnapshot State;
    if (!FAkUGCRpgStateCodec::Decode(Pack.State, State, Error))
    {
        return false;
    }
    // Imported into a copy first: the same world on two processes must hash the same, and a pack that does not must
    // leave this peer's simulation exactly as it was - not half replaced and then refused.
    FAkUGCRpgRuntime Candidate = Runtime;
    if (!Candidate.ImportState(State, Error))
    {
        return false;
    }
    const FString LocalHash = FAkUGCRpgStateHasher::Hash(Candidate);
    if (LocalHash != Pack.Hash)
    {
        Fail(Error, FString::Printf(
            TEXT("adopted state of frame %d hashes %s locally but %s on the host"), Pack.Frame, *LocalHash, *Pack.Hash));
        return false;
    }
    Runtime = MoveTemp(Candidate);
    if (!Session.AdoptState(Pack.Frame, Pack.Hash, Error))
    {
        return false;
    }
    // History is the host's; only frames after the adoption can still be applied here.
    for (auto It = Buffered.CreateIterator(); It; ++It)
    {
        if (It.Key() <= Pack.Frame)
        {
            It.RemoveCurrent();
        }
    }
    return true;
}

bool FAkUGCRpgRoomClient::ApplyReady(FAkUGCRpgRuntime& Runtime, TArray<FAkUGCRpgRoomApplyReport>& OutReports,
    FString* Error)
{
    if (!bConfigured)
    {
        Fail(Error, TEXT("room client is not configured"));
        return false;
    }
    while (const FAkUGCRpgRoomFrame* Next = Buffered.Find(Session.GetFrame()))
    {
        if (Next->Commands.Num() != Session.GetPlayerCount())
        {
            Fail(Error, FString::Printf(TEXT("frame %d carries %d commands but the room has %d slots"),
                Next->Frame, Next->Commands.Num(), Session.GetPlayerCount()));
            return false;
        }
        const int32 AppliedFrame = Next->Frame;
        const TArray<FString> Commands = Next->Commands;
        for (const FString& Command : Commands)
        {
            // Same entry point the host uses, so ownership and liveness rules are identical on both sides.
            if (!Session.Submit(Command, Error))
            {
                return false;
            }
        }
        if (!Session.Advance(Runtime, Error))
        {
            return false;
        }
        FAkUGCRpgRoomApplyReport Report;
        Report.Frame = AppliedFrame;
        Report.Hash = Session.GetFrameHash();
        OutReports.Add(MoveTemp(Report));
        Buffered.Remove(AppliedFrame);
    }
    return true;
}
