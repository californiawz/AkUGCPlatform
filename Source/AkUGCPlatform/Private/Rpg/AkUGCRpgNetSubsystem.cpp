#include "Rpg/AkUGCRpgNetSubsystem.h"
#include "Rpg/AkUGCRpgPlayerController.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgLobbyView.h"
#include "Rpg/AkUGCRpgSpectator.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Rpg/AkUGCRpgStatePack.h"
#include "Rpg/AkUGCRpgPackage.h"
#include "Rpg/AkUGCRpgWorldSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Stats/Stats.h"

namespace AkUGCRpgNetRecipe
{
    /** 20 commands a second: the war3-ish cadence, and what every peer is told to use. */
    inline constexpr int32 FrameMilliseconds = 50;
    inline constexpr double PeerTimeoutSeconds = 1.0;
    inline constexpr int32 MaxTimeoutsBeforeDrop = 3;
    /** A guest stamps its intent this many frames ahead so it still arrives before the frame is due. */
    inline constexpr int32 GuestLeadFrames = 2;
    /** Relay tick is drained at most this many times per engine tick, matching the core catch-up cap. */
    inline constexpr int32 MaxDrainPerTick = AkUGCRpgNetRoomLimits::MaxFramesPerTick;
    /** Archive file name pattern; the timestamp keeps every finished match instead of overwriting the last one. */
    inline constexpr const TCHAR* ReplayFilePrefix = TEXT("Match_");
}

bool UAkUGCRpgNetSubsystem::LobbyProbeRequested()
{
    // A static local keeps the parse out of every frame path and out of the subsystem's lifetime rules: the
    // command line cannot change while the process runs.
    static const bool bRequested = []
    {
        FString Value;
        if (!FParse::Value(FCommandLine::Get(), TEXT("RpgLobbyProbe="), Value))
        {
            return false;
        }
        return !Value.IsEmpty() && Value != TEXT("0") && !Value.Equals(TEXT("off"), ESearchCase::IgnoreCase);
    }();
    return bRequested;
}

bool UAkUGCRpgNetSubsystem::LobbyProbeBadTicketRequested()
{
    static const bool bRequested = []
    {
        FString Value;
        return FParse::Value(FCommandLine::Get(), TEXT("RpgLobbyProbeForgedTicket="), Value)
            && !Value.IsEmpty() && Value != TEXT("0");
    }();
    return bRequested;
}

EAkUGCRpgRoomRole UAkUGCRpgNetSubsystem::RequestedRole()
{
    FString Value;
    if (!FParse::Value(FCommandLine::Get(), TEXT("RpgNet="), Value))
    {
        return EAkUGCRpgRoomRole::None;
    }
    if (Value.Equals(TEXT("host"), ESearchCase::IgnoreCase))
    {
        return EAkUGCRpgRoomRole::Host;
    }
    if (Value.Equals(TEXT("join"), ESearchCase::IgnoreCase) || Value.Equals(TEXT("client"), ESearchCase::IgnoreCase))
    {
        return EAkUGCRpgRoomRole::Guest;
    }
    return EAkUGCRpgRoomRole::None;
}

const TCHAR* UAkUGCRpgNetSubsystem::RoleName(EAkUGCRpgRoomRole InRole)
{
    switch (InRole)
    {
    case EAkUGCRpgRoomRole::Host: return TEXT("host");
    case EAkUGCRpgRoomRole::Guest: return TEXT("guest");
    default: return TEXT("standalone");
    }
}

void UAkUGCRpgNetSubsystem::Deinitialize()
{
    FinishRecording(TEXT("shutdown"));
    Lobby.Close(TEXT("shutdown"));
    LobbyJson.Reset();
    LobbyPlayers.Reset();
    Relay.CloseRoom();
    Super::Deinitialize();
}

bool UAkUGCRpgNetSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UAkUGCRpgNetSubsystem::IsTickable() const
{
    // The probe runs before any room exists (the host has to open the lobby first), so it is its own reason to tick.
    return (Role != EAkUGCRpgRoomRole::None || LobbyProbeRequested()) && !IsTemplate() && GetWorld() != nullptr;
}

TStatId UAkUGCRpgNetSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UAkUGCRpgNetSubsystem, STATGROUP_Tickables);
}

UAkUGCRpgWorldSubsystem* UAkUGCRpgNetSubsystem::Rpg() const
{
    UWorld* World = GetWorld();
    return World ? World->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
}

AAkUGCRpgPlayerController* UAkUGCRpgNetSubsystem::LocalController() const
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return nullptr;
    }
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        if (auto* PC = Cast<AAkUGCRpgPlayerController>(It->Get()); PC && PC->IsLocalController())
        {
            return PC;
        }
    }
    return nullptr;
}

void UAkUGCRpgNetSubsystem::NoteStatus(const FString& InStatus)
{
    if (Status == InStatus)
    {
        return;
    }
    Status = InStatus;
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] %s: %s"), RoleName(Role), *Status);
}

bool UAkUGCRpgNetSubsystem::StartHost(FString& Error)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        Error = TEXT("no rpg world subsystem");
        return false;
    }
    if (Role != EAkUGCRpgRoomRole::None)
    {
        Error = TEXT("a room is already running on this machine");
        return false;
    }
    TArray<FName> Players;
    for (const FAkUGCRpgPlayerDefinition& Player : RpgSubsystem->GetDocument().Players)
    {
        Players.Add(Player.Id);
    }
    if (!Relay.Configure(Players, AkUGCRpgNetRecipe::FrameMilliseconds, AkUGCRpgNetRecipe::PeerTimeoutSeconds,
        AkUGCRpgNetRecipe::MaxTimeoutsBeforeDrop, &Error))
    {
        return false;
    }
    // The host takes the first seat. Remote joins land on the remaining ones in join order, like a war3 lobby.
    FAkUGCRpgRoomSlot Slot;
    if (!Relay.Join(0, Slot, &Error))
    {
        return false;
    }
    LocalPlayer = Slot.Player;
    Role = EAkUGCRpgRoomRole::Host;
    // The map hash peers compare is the canonical document hash, the same value a map package publishes, so a
    // guest can never be a different build of the same map without everyone noticing before frame 0.
    MapHash = FString();
    {
        FString DocumentJson;
        FString HashError;
        if (FAkUGCRpgDocumentCodec::ToJson(RpgSubsystem->GetDocument(), DocumentJson, &HashError))
        {
            MapHash = FAkUGCRpgPackageCodec::ComputeContentHash(DocumentJson, &HashError);
        }
        if (MapHash.IsEmpty())
        {
            NoteStatus(FString::Printf(TEXT("map hash unavailable: %s"), *HashError));
        }
    }
    // Recording must never be able to stop a match, so a refusal is a warning and the room runs on.
    FString RecordError;
    if (!Recorder.Begin(Players, MapHash, AkUGCRpgNetRecipe::FrameMilliseconds, &RecordError))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] recording disabled: %s"), *RecordError);
        Recorder.Reset();
    }
    RpgSubsystem->SetExternalClock(true);
    NoteStatus(FString::Printf(TEXT("hosting '%s' as '%s' for %d slots"),
        *RpgSubsystem->GetDocument().DisplayName, *LocalPlayer.ToString(), Players.Num()));
    return true;
}

bool UAkUGCRpgNetSubsystem::StartGuest(FName PlayerId, const TArray<FName>& RoomPlayers,
    const FString& LocalMapHash, const FString& HostMapHash, FString& Error)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        Error = TEXT("no rpg world subsystem");
        return false;
    }
    TArray<FName> Players = RoomPlayers;
    if (Players.Num() == 0)
    {
        for (const FAkUGCRpgPlayerDefinition& Player : RpgSubsystem->GetDocument().Players)
        {
            Players.Add(Player.Id);
        }
    }
    if (Players.Num() == 0)
    {
        // A document with no authored players still has one seat: the one this machine just took. Without this the
        // room would configure zero command slots and every frame would be rejected as "not a slot of this room".
        Players.Add(PlayerId);
    }
    if (!Client.Configure(Players, PlayerId, AkUGCRpgNetRecipe::FrameMilliseconds, &Error))
    {
        return false;
    }
    // Map consistency, before a single frame: war3 refuses to start when the peers' maps differ, because the same
    // command list applied to different worlds desyncs on frame 0 and looks like a network bug.
    MapHash = LocalMapHash.IsEmpty() ? HostMapHash : LocalMapHash;
    Client.SetMapHash(MapHash);
    if (!HostMapHash.IsEmpty() && !Client.VerifyMapHash(HostMapHash, &Error))
    {
        Client = FAkUGCRpgRoomClient();
        return false;
    }
    LocalPlayer = PlayerId;
    LastSentFrame = Client.GetFrame() - 1;
    Role = EAkUGCRpgRoomRole::Guest;
    // Silence counts from here: a guest that never receives a frame has to end up Waiting, not "fine".
    Link.Begin(GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0);
    RpgSubsystem->SetExternalClock(true);
    NoteStatus(FString::Printf(TEXT("joined as '%s'"), *LocalPlayer.ToString()));
    GuestPumpFrames();
    return true;
}

void UAkUGCRpgNetSubsystem::StopRoom(const FString& Reason)
{
    if (Role == EAkUGCRpgRoomRole::None)
    {
        return;
    }
    NoteStatus(FString::Printf(TEXT("stopped: %s"), *Reason));
    FinishRecording(Reason);
    Role = EAkUGCRpgRoomRole::None;
    bHasPendingInput = false;
    Client = FAkUGCRpgRoomClient();
    // The room is gone, so this machine is an ordinary client again: it may no longer load or start a world on its
    // own, and the clock goes back to the world subsystem.
    if (auto* RpgSubsystem = Rpg())
    {
        RpgSubsystem->SetExternalClock(false);
        RpgSubsystem->SetClientSimulation(false);
    }
}

bool UAkUGCRpgNetSubsystem::SubmitLocalInput(EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
    const FVector& Location, int32 SlotInInventory, bool bAttackMove, const TArray<FName>& ExtraUnits)
{
    if (!IsActive())
    {
        return false;
    }
    PendingInput = FAkUGCRpgNetCommand();
    PendingInput.Type = Type;
    PendingInput.Actor = Actor;
    PendingInput.Key = Key;
    PendingInput.Target = Target;
    PendingInput.Location = Location;
    PendingInput.Slot = SlotInInventory;
    PendingInput.bAttackMove = bAttackMove;
    PendingInput.ExtraUnits = ExtraUnits;
    bHasPendingInput = true;
    if (Role == EAkUGCRpgRoomRole::Guest)
    {
        // A guest cannot wait for the clock: the command has to leave now to arrive before the frame runs.
        GuestPumpFrames();
    }
    return true;
}

void UAkUGCRpgNetSubsystem::HostFlushInput()
{
    if (!Relay.IsConfigured() || Relay.IsClosed())
    {
        return;
    }
    const int32 Frame = Relay.GetSession().GetFrame();
    if (Relay.GetSession().HasCommand(Frame, LocalPlayer))
    {
        return; // Already spoken for this frame; the pending intent rides the next one.
    }
    FAkUGCRpgNetCommand Command = bHasPendingInput ? PendingInput : FAkUGCRpgNetCommand();
    Command.Player = LocalPlayer;
    FString Error;
    if (!Relay.SubmitHost(LocalPlayer, Command.Type, Command.Actor, Command.Key, Command.Target,
        Command.Location, Command.Slot, &Error))
    {
        // A rejected local intent must not be retried forever: keeping it pending wedges this slot, and a slot that
        // never speaks stops the whole room (the clock simply stops at that frame). Drop it and let the next frame
        // carry a NoOp instead.
        bHasPendingInput = false;
        NoteStatus(FString::Printf(TEXT("local command rejected and dropped: %s"), *Error));
        return;
    }
    if (bHasPendingInput)
    {
        bHasPendingInput = false;
    }
}

void UAkUGCRpgNetSubsystem::GuestPumpFrames()
{
    if (Role != EAkUGCRpgRoomRole::Guest || !Client.IsConfigured())
    {
        return;
    }
    // One command per slot per frame: the guest fills every frame up to its lead, using its intent where it has
    // one and an explicit idle where it does not, so the host never waits on a silent peer.
    const int32 Target = Client.GetFrame() + AkUGCRpgNetRecipe::GuestLeadFrames;
    for (int32 Frame = LastSentFrame + 1; Frame <= Target; ++Frame)
    {
        FAkUGCRpgNetCommand Command;
        if (bHasPendingInput && Frame == Target)
        {
            Command = PendingInput;
            bHasPendingInput = false;
        }
        Command.Frame = Frame;
        Command.Player = LocalPlayer;
        if (!SendGuestCommand(Command))
        {
            return;
        }
        LastSentFrame = Frame;
    }
}

bool UAkUGCRpgNetSubsystem::SendGuestCommand(const FAkUGCRpgNetCommand& Command)
{
    FString Json;
    FString Error;
    if (!FAkUGCRpgNetCommandCodec::Serialize(Command, Json, &Error))
    {
        NoteStatus(FString::Printf(TEXT("local command not sendable: %s"), *Error));
        return false;
    }
    if (AAkUGCRpgPlayerController* PC = LocalController())
    {
        PC->ServerRpgCommand(Json);
        return true;
    }
    return false;
}

void UAkUGCRpgNetSubsystem::Tick(float DeltaTime)
{
    if (LobbyProbeRequested())
    {
        LobbyProbeTick(DeltaTime);
    }
    if (Role == EAkUGCRpgRoomRole::Host)
    {
        // The ACK flow needs a clock of its own: a chunk that never gets an answer is resent from here.
        PumpRejoinChunks();
        HostTick(DeltaTime);
    }
    else if (Role == EAkUGCRpgRoomRole::Guest)
    {
        GuestTick(DeltaTime);
    }
}

void UAkUGCRpgNetSubsystem::HostTick(float DeltaTime)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        return;
    }
    DrainEvents();
    if (Relay.IsClosed())
    {
        return;
    }
    HostFlushInput();
    for (int32 Pass = 0; Pass < AkUGCRpgNetRecipe::MaxDrainPerTick; ++Pass)
    {
        TArray<FAkUGCRpgRoomFrame> Released;
        FString Error;
        if (!Relay.Tick(Pass == 0 ? DeltaTime : 0.0, RpgSubsystem->GetRuntimeMutable(), Released, &Error))
        {
            NoteStatus(FString::Printf(TEXT("relay tick rejected: %s"), *Error));
            break;
        }
        if (Released.Num() == 0)
        {
            break;
        }
        for (const FAkUGCRpgRoomFrame& Frame : Released)
        {
            BroadcastFrame(Frame);
        }
        if (Recorder.IsRecording())
        {
            FString RecordError;
            if (!Recorder.AppendAll(Released, &RecordError))
            {
                // A recorder that lost the log must not silently produce a replay of a different match.
                UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] recording stopped: %s"), *RecordError);
                Recorder.Reset();
            }
        }
        RpgSubsystem->RefreshPresentation();
        HostFlushInput();
    }
    DrainEvents();
    // A deduplicated status line hides the one number that matters when something stops: whether the clock moved.
    // Once a second, unconditionally.
    static double NextMeterSeconds = 0.0;
    const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    if (Now >= NextMeterSeconds)
    {
        NextMeterSeconds = Now + 1.0;
        FString Waiting;
        for (const FName& Player : Relay.GetSession().WaitingFor(Relay.GetSession().GetFrame()))
        {
            Waiting += Waiting.IsEmpty() ? Player.ToString() : FString::Printf(TEXT(",%s"), *Player.ToString());
        }
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNetMeter] host frame=%d released=%d peers=%d/%d recording=%d history=%d..%d "
            "waiting=[%s]"), Relay.GetSession().GetFrame(), Relay.GetReleasedFrames(), Relay.GetConnectionCount(),
            Relay.GetSession().GetPlayerCount(), Recorder.IsRecording() ? 1 : 0, History.GetOldestFrame(),
            History.GetNewestFrame(), *Waiting);
    }
}

void UAkUGCRpgNetSubsystem::GuestTick(float DeltaTime)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem || !Client.IsConfigured())
    {
        return;
    }
    const double NowSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    // A spectator whose hole has aged out of the host's history cannot be served a resend: the only repair left is a
    // replay, so it asks to be re-admitted (as a spectator) and catches up from frame 0.
    if (Link.IsSpectating() && Client.HasPendingGap() && Client.GetBufferedFrames() > 0
        && NowSeconds >= ResyncCooldownSeconds)
    {
        ResyncCooldownSeconds = NowSeconds + 3.0;
        if (AAkUGCRpgPlayerController* PC = LocalController())
        {
            bResyncAsSpectator = true;
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] spectator resync requested at frame %d (%d buffered)"),
                Client.GetFrame(), Client.GetBufferedFrames());
            PC->ServerRpgRejoin(GetLocalLobbyName().ToString(), GetRejoinTicket());
        }
    }
    // A hole in the frame stream is the guest's problem to solve: it knows exactly which frame it is missing, so it
    // asks for it (throttled, bounded) instead of waiting for a timeout that would end the room.
    Link.Tick(NowSeconds);
    if (Client.HasPendingGap() && LocalController())
    {
        FString ResendError;
        if (ResendPolicy.ShouldRequest(Client.GetFrame(), GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0,
                &ResendError))
        {
            RecoveringFrame = Client.GetFrame();
            LocalController()->ServerRpgFrameRequest(RecoveringFrame,
                RecoveringFrame + AkUGCRpgResendLimits::MaxPerResend - 1);
        }
        else if (ResendPolicy.IsAbandoned() && RecoveringFrame != INDEX_NONE)
        {
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] gap abandoned at frame %d: %s"), RecoveringFrame,
                *ResendError);
            // The player is now genuinely waiting: the picture is frozen and nothing local can fix it.
            Link.NoteGapAbandoned(FString::Printf(TEXT("正在等待主机补发第 %d 帧"), RecoveringFrame), NowSeconds);
            RecoveringFrame = INDEX_NONE;
        }
    }
    else if (RecoveringFrame != INDEX_NONE && !Client.HasPendingGap())
    {
        // The hole closed - either a late frame arrived or the host answered. This is the RECOVERED evidence.
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] RECOVERED frame %d after %d request(s), applied=%d"),
            RecoveringFrame, ResendPolicy.GetAttempts(), Client.GetAppliedFrames());
        Link.NoteFrameApplied(NowSeconds);
        ResendPolicy.NoteRecovered();
        RecoveringFrame = INDEX_NONE;
    }
    TArray<FAkUGCRpgRoomApplyReport> Reports;
    FString Error;
    if (!Client.ApplyReady(RpgSubsystem->GetRuntimeMutable(), Reports, &Error))
    {
        // A gap, a rejected command or a desync: the guest holds its frame until the host sends what is missing.
        NoteStatus(FString::Printf(TEXT("holding at frame %d: %s"), Client.GetFrame(), *Error));
        return;
    }
    if (Reports.Num() == 0)
    {
        return;
    }
    if (Reports.Num() > 0)
    {
        // Proof, not hope: the link is live because a frame applied.
        Link.NoteFrameApplied(NowSeconds);
    }
    RpgSubsystem->RefreshPresentation();
    // Each committed frame becomes an interpolation sample: the guest draws between frames, never the raw steps.
    // -RpgNetDrop / -RpgNetStall sit exactly here: they damage the picture path, never the committed frame list,
    // because a committed frame that was really lost would end the room instead of stuttering it.
    EnsureFaultConfigured();
    // A stall-only run has no drop percentage, so the injector is not "enabled" until the stall arms itself.
    if (FaultInjector.IsEnabled() || FaultStallSeconds > 0.0)
    {
        ApplyInterpFaults(Client.GetFrame());
    }
    else
    {
        RpgSubsystem->PushInterpolationSample(Client.GetFrame(),
            Client.GetFrame() * (AkUGCRpgNetRecipe::FrameMilliseconds / 1000.0));
    }
    if (AAkUGCRpgPlayerController* PC = LocalController())
    {
        // A spectator reports its hash like any other peer: the frame it runs is a replay of the host's own command
        // list, so a divergence is a real bug and hiding it would only postpone it. (Round 65 made the room broadcast
        // the *applied* command list, which is what made this equivalence hold.)
        if (Link.IsSpectating())
        {
            SpectatorHashesReported += Reports.Num();
        }
        for (const FAkUGCRpgRoomApplyReport& Report : Reports)
        {
            PC->ServerRpgHash(Report.Frame, Report.Hash);
        }
    }
    // A spectator still sends its (idle) commands: the relay ignores them, but staying in the slot keeps this
    // machine caught up with the frame stream - which is the only way it can keep watching.
    GuestPumpFrames();
    if (Link.IsSpectating())
    {
        NoteStatus(FString::Printf(TEXT("spectating at frame %d (%d buffered, %d hashes reported)"), Client.GetFrame(),
            Client.GetBufferedFrames(), SpectatorHashesReported));
    }
    else
    {
        NoteStatus(FString::Printf(TEXT("frame %d (%d buffered)"), Client.GetFrame(), Client.GetBufferedFrames()));
    }
}

void UAkUGCRpgNetSubsystem::BroadcastFrame(const FAkUGCRpgRoomFrame& Frame)
{
    FString Json;
    FString Error;
    if (!FAkUGCRpgRoomFrame::Serialize(Frame, Json, &Error))
    {
        NoteStatus(FString::Printf(TEXT("frame %d not broadcastable: %s"), Frame.Frame, *Error));
        return;
    }
    // Keep what we just sent: delivery has no acknowledgement, so the only way to answer "I lost frame 41" is to
    // still hold frame 41. The ring is bounded - somebody further behind than that needs a timeout, not a replay.
    History.Add(Frame);
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        auto* PC = Cast<AAkUGCRpgPlayerController>(It->Get());
        if (!PC || PC->IsLocalController() || !ConnectionIds.Contains(PC))
        {
            continue;
        }
        PC->ClientRpgFrame(Json);
    }
}

int32 UAkUGCRpgNetSubsystem::ConnectionIdFor(AAkUGCRpgPlayerController* PC)
{
    if (const int32* Found = ConnectionIds.Find(PC))
    {
        return *Found;
    }
    const int32 Id = NextConnectionId++;
    ConnectionIds.Add(PC, Id);
    return Id;
}

FName UAkUGCRpgNetSubsystem::PlayerFor(AAkUGCRpgPlayerController* PC) const
{
    const int32* Found = ConnectionIds.Find(PC);
    return Found ? Relay.GetPlayerForConnection(*Found) : NAME_None;
}

bool UAkUGCRpgNetSubsystem::HostAccept(AAkUGCRpgPlayerController* PC, const FString& RequestedSlot)
{
    if (!PC || !IsHosting())
    {
        return false;
    }
    if (IsLobbyPhase())
    {
        // Before frame 0 there is no relay to seat anybody in: the lobby is the only authority on who is in,
        // which is exactly war3's separation between the lobby and the game that follows it.
        const FName* Known = LobbyPlayers.Find(PC);
        if (Known)
        {
            BroadcastLobbyState();
            return true;
        }
        FName Name = RequestedSlot.IsEmpty() ? NAME_None : FName(*RequestedSlot);
        if (Name.IsNone() || Lobby.FindSeat(Name))
        {
            Name = FName(*FString::Printf(TEXT("player_%d"), NextLobbyGuestId++));
        }
        FString JoinError;
        if (!Lobby.Join(Name, &JoinError))
        {
            Name = FName(*FString::Printf(TEXT("player_%d"), NextLobbyGuestId++));
            if (!Lobby.Join(Name, &JoinError))
            {
                NoteStatus(FString::Printf(TEXT("lobby join refused: %s"), *JoinError));
                PC->ClientRpgClosed(JoinError);
                return false;
            }
        }
        LobbyPlayers.Add(PC, Name);
        // The guest has to be able to find its own row: the host invented the name, so the host says it out loud.
        PC->ClientRpgLobbySeat(Name.ToString());
        // And it gets a rejoin ticket: a name is not an identity, a ticket is.
        const FString Ticket = Tickets.Issue(Name, ConnectionIdFor(PC));
        PC->ClientRpgTicket(Lobby.FindSeat(Name) ? Lobby.FindSeat(Name)->Slot : 0, Ticket);
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] TICKET seat='%s' issued"), *Name.ToString());
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] '%s' joined the lobby"), *Name.ToString());
        BroadcastLobbyState();
        return true;
    }
    const int32 ConnectionId = ConnectionIdFor(PC);
    FAkUGCRpgRoomSlot Existing;
    if (Relay.FindSlot(ConnectionId, Existing))
    {
        return false; // Already seated: a duplicate join must not consume a second player slot.
    }
    FAkUGCRpgRoomSlot Slot;
    FString Error;
    // A guest that names its seat is either a stranger asking for an occupied slot or a player coming back after
    // the lag guard gave up on them. The relay decides which; both cases end up in the same seat map.
    const FName Requested = RequestedSlot.IsEmpty() ? NAME_None : FName(*RequestedSlot);
    const bool bReclaim = !Requested.IsNone() && Relay.FindConnection(Requested) != INDEX_NONE;
    if (bReclaim ? !Relay.Reconnect(ConnectionId, Requested, Slot, &Error)
        : !Relay.Join(ConnectionId, Slot, &Error))
    {
        NoteStatus(FString::Printf(TEXT("join refused: %s"), *Error));
        PC->ClientRpgClosed(Error);
        return false;
    }
    // The join carries the map, exactly like war3 handing every peer the same terrain: a peer that has to fetch
    // the document separately could quietly replay a different world.
    FString DocumentJson;
    TArray<FString> RoomPlayers;
    if (auto* RpgSubsystem = Rpg())
    {
        FAkUGCRpgDocumentCodec::ToJson(RpgSubsystem->GetDocument(), DocumentJson, &Error);
        for (const FAkUGCRpgPlayerDefinition& Definition : RpgSubsystem->GetDocument().Players)
        {
            RoomPlayers.Add(Definition.Id.ToString());
        }
    }
    PC->ClientRpgJoined(Slot.Slot, Slot.Player.ToString(), RoomPlayers, DocumentJson, MapHash);
    NoteStatus(FString::Printf(TEXT("'%s' joined on connection %d slot %d"),
        *Slot.Player.ToString(), ConnectionId, Slot.Slot));
    DrainEvents();
    return true;
}

void UAkUGCRpgNetSubsystem::HostDrop(AAkUGCRpgPlayerController* PC)
{
    if (Role != EAkUGCRpgRoomRole::Host || !PC)
    {
        return;
    }
    const int32* Found = ConnectionIds.Find(PC);
    if (!Found)
    {
        return;
    }
    FString Error;
    Relay.Leave(*Found, &Error);
    ConnectionIds.Remove(PC);
    DrainEvents();
}

bool UAkUGCRpgNetSubsystem::HostSubmit(AAkUGCRpgPlayerController* PC, const FString& CommandJson)
{
    if (Role != EAkUGCRpgRoomRole::Host || !PC)
    {
        return false;
    }
    const int32* Found = ConnectionIds.Find(PC);
    if (!Found)
    {
        return false;
    }
    FString Error;
    if (!Relay.Submit(*Found, CommandJson, &Error))
    {
        NoteStatus(FString::Printf(TEXT("command refused: %s"), *Error));
        return false;
    }
    return true;
}

bool UAkUGCRpgNetSubsystem::HostReportHash(AAkUGCRpgPlayerController* PC, int32 Frame, const FString& Hash)
{
    if (Role != EAkUGCRpgRoomRole::Host || !PC)
    {
        return false;
    }
    const FName Player = PlayerFor(PC);
    if (Player.IsNone())
    {
        return false;
    }
    FString Error;
    if (!Relay.ReportHash(Player, Frame, Hash, &Error))
    {
        // The relay already latched the mismatch and closed the room; everybody has to hear about it.
        NoteStatus(FString::Printf(TEXT("desync: %s"), *Error));
        bDesync = true;
        BroadcastDesync(Error);
        BroadcastClosed(Error);
        return false;
    }
    return true;
}

void UAkUGCRpgNetSubsystem::GuestJoined(int32 Slot, FName PlayerId, const TArray<FName>& RoomPlayers,
    const FString& DocumentJson, const FString& HostMapHash)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        return;
    }
    // This machine is about to simulate a world it has no authority over, which is exactly what a lockstep guest
    // is; the switch has to be on before the document is loaded or the world subsystem refuses it.
    RpgSubsystem->SetClientSimulation(true);
    // And the world must not advance on its own for even one tick: the only thing that may move it is a host frame.
    RpgSubsystem->SetExternalClock(true);
    FString Error;
    // The host's document is the map: the guest replays that world, not whatever it happened to have loaded.
    if (!DocumentJson.IsEmpty()
        && !(RpgSubsystem->LoadProjectJson(DocumentJson, Error) && RpgSubsystem->StartProject(Error)))
    {
        NoteStatus(FString::Printf(TEXT("join refused by the local document: %s"), *Error));
        return;
    }
    // Hash the document this machine just loaded, not the one it had before: the comparison has to be about the
    // world that will actually be simulated here.
    FString LocalMapHash;
    if (!DocumentJson.IsEmpty())
    {
        ComputeMapHash(DocumentJson, LocalMapHash);
    }
    if (!StartGuest(PlayerId, RoomPlayers, LocalMapHash, HostMapHash, Error))
    {
        NoteStatus(FString::Printf(TEXT("cannot start guest: %s"), *Error));
        return;
    }
    NoteStatus(FString::Printf(TEXT("seated on slot %d as '%s'"), Slot, *PlayerId.ToString()));
}

void UAkUGCRpgNetSubsystem::GuestReceiveFrame(const FString& FrameJson)
{
    if (Role != EAkUGCRpgRoomRole::Guest)
    {
        return;
    }
    if (bApplyingReplay)
    {
        // A live frame that arrives mid-replay is ahead of the replay we are applying. Buffering it means it will be
        // applied before the frames that logically precede it, which is exactly how a rebuilt world ends up hashing
        // differently from the host's. The replay will catch up to the frontier on its own.
        ++FramesDroppedDuringReplay;
        return;
    }
    if (!bTransportDropConfigured)
    {
        bTransportDropConfigured = true;
        FString Value, EveryValue;
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgNetFrameDrop="), Value))
        {
            TransportDropPercent = FMath::Clamp(FCString::Atod(*Value), 0.0, 100.0);
            TransportRandom.Initialize(20260134);
        }
        FString LimitValue;
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgNetFrameDropLimit="), LimitValue))
        {
            // A finite burst: the guest gets kicked, then the wire recovers and a rejoin has something to rejoin into.
            TransportDropLimit = FMath::Max(0, FCString::Atoi(*LimitValue));
        }
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgNetFrameDropEvery="), EveryValue))
        {
            // Deterministic loss: every Nth frame, so an acceptance run knows exactly when the hole appears instead
            // of hoping the dice cooperate inside a two-second window.
            TransportDropEvery = FMath::Max(0, FCString::Atoi(*EveryValue));
        }
        if (TransportDropPercent > 0.0 || TransportDropEvery > 0)
        {
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNetFault] transport drop armed at %.1f%% every=%d"),
                TransportDropPercent, TransportDropEvery);
        }
    }
    ++TransportSeen;
    const bool bRolled = TransportDropPercent > 0.0 && TransportRandom.FRand() * 100.0 < TransportDropPercent;
    const bool bEveryNth = TransportDropEvery > 0 && TransportSeen % TransportDropEvery == 0;
    if (bRolled || bEveryNth)
    {
        // The wire really lost it: nothing is buffered, and the room will notice the hole on its own.
        ++TransportDropped;
        NoteStatus(FString::Printf(TEXT("frame dropped in transit (%d so far)"), TransportDropped));
        if (TransportDropLimit > 0 && TransportDropped >= TransportDropLimit)
        {
            // The burst is over: stop dropping so the room (and any rejoin) can run normally again.
            TransportDropPercent = 0.0;
            TransportDropEvery = 0;
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNetFault] transport drop limit reached after %d frames"),
                TransportDropped);
        }
        return;
    }
    FString Error;
    if (!Client.ReceiveFrameJson(FrameJson, &Error))
    {
        NoteStatus(FString::Printf(TEXT("frame rejected: %s"), *Error));
    }
}

bool UAkUGCRpgNetSubsystem::HostRejoin(AAkUGCRpgPlayerController* PC, FName Player, const FString& Ticket,
    FString& OutMessage)
{
    if (Role != EAkUGCRpgRoomRole::Host || !PC || Player.IsNone())
    {
        OutMessage = TEXT("only the host re-admits a player");
        return false;
    }
    // A rejoin hands back a seat that already holds somebody's units: the ticket is the only thing that makes
    // "I am guest" mean anything, because the name itself is self-reported.
    FString TicketError;
    if (!Tickets.Verify(Player, Ticket, &TicketError))
    {
        OutMessage = TicketError;
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] rejoin refused: %s"), *TicketError);
        return false;
    }
    FAkUGCRpgRoomSlot Slot;
    FString Error;
    const int32 ConnectionId = ConnectionIdFor(PC);
    // A kicked peer is still known to the relay under the same connection id (it was dropped from pacing, not
    // disconnected), and Reconnect is written for a *fresh* connection reclaiming a seat. Release the old entry
    // first so the seat can be reclaimed under the connection that is actually talking to us.
    // A spectator that asks for a resync must come back as a spectator: the replay is a repair of its view, not a
    // promotion back into the match.
    const bool bWasSpectator = Relay.IsSpectator(Player);
    FAkUGCRpgRoomSlot Holding;
    if (Relay.FindSlot(ConnectionId, Holding))
    {
        Relay.Leave(ConnectionId, &Error);
    }
    if (!Relay.Reconnect(ConnectionId, Player, Slot, &Error))
    {
        OutMessage = Error;
        return false;
    }
    if (bWasSpectator)
    {
        Relay.SetSpectator(Player, true);
    }
    // The replay comes from the recorder, not from the 64-frame retransmission ring: a guest that has been away
    // longer than that would otherwise get a replay with a hole at the start, which is a different match.
    // The recorder is the preferred source (it has the whole match), but a match that recorded nothing must not make
    // rejoining impossible: the last HistoryFrames broadcasts are enough as long as the replay starts inside them.
    FAkUGCRpgRejoinBuffer Plan;
    bool bPlanned = AkUGCRpgBuildRejoinPlan(Recorder.GetReplay(), Recorder.GetFrameCount() - 1, Plan, &Error);
    if (!bPlanned)
    {
        TArray<FAkUGCRpgRoomFrame> Held;
        const int32 Newest = History.GetNewestFrame();
        if (Newest >= 0)
        {
            History.Collect(0, Newest, Held, AkUGCRpgResendLimits::HistoryFrames);
        }
        const int32 HeldCount = Held.Num();
        FAkUGCRpgReplay Fallback;
        Fallback.Frames = MoveTemp(Held);
        bPlanned = Fallback.Frames.Num() > 0 && AkUGCRpgBuildRejoinPlan(Fallback, -1, Plan, &Error);
        if (bPlanned)
        {
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] rejoin replay served from the %d-frame history (recorder empty)"),
                HeldCount);
        }
    }
    if (!bPlanned)
    {
        OutMessage = Error;
        return false;
    }
    // -RpgRejoinChunk=<n> lets an acceptance run force several chunks out of a short match.
    static const int32 ChunkSize = []
    {
        FString Value;
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinChunk="), Value))
        {
            return FMath::Clamp(FCString::Atoi(*Value), 1, AkUGCRpgLinkLimits::MaxRejoinFrames);
        }
        return AkUGCRpgLinkLimits::ChunkFrames;
    }();
    const TArray<FAkUGCRpgRejoinChunk> Chunks = AkUGCRpgSplitRejoinChunks(Plan, ChunkSize);
    FString DocumentJson;
    auto* RpgSubsystem = Rpg();
    if (RpgSubsystem)
    {
        FAkUGCRpgDocumentCodec::ToJson(RpgSubsystem->GetDocument(), DocumentJson, &Error);
    }
    TArray<FString> RoomPlayers;
    for (const FName& RoomPlayer : Relay.GetSession().GetPlayers())
    {
        RoomPlayers.Add(RoomPlayer.ToString());
    }
    PC->ClientRpgRejoin(Slot.Slot, Slot.Player.ToString(), RoomPlayers, DocumentJson, MapHash, Plan.Num());
    // One chunk in flight: the rest go out only when the guest says the previous one landed.
    RejoinChunks = Chunks;
    RejoinTarget = PC;
    static const int32 WindowSize = []
    {
        FString Value;
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinWindow="), Value))
        {
            return FMath::Clamp(FCString::Atoi(*Value), 1, AkUGCRpgLinkLimits::MaxRejoinFrames);
        }
        return AkUGCRpgLinkLimits::ChunkWindow;
    }();
    // Adaptive: the RTO follows the measured round trip and the window grows on clean ACKs, halves on a timeout.
    RejoinSender.Begin(RejoinChunks, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0, WindowSize, true);
    PumpRejoinChunks();
    OutMessage = FString::Printf(TEXT("re-admitted at frame %d with %d recorded frame(s) in %d chunk(s)"),
        Plan.GetLastFrame() + 1, Plan.Num(), Chunks.Num());
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] %s"), *OutMessage);
    return true;
}

void UAkUGCRpgNetSubsystem::GuestRejoinFailed(const FString& Reason)
{
    Link.NoteRejoinFailed(Reason);
    UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] rejoin FAILED: %s"), *Reason);
    NoteStatus(FString::Printf(TEXT("rejoin failed: %s"), *Reason));
}

void UAkUGCRpgNetSubsystem::GuestTicket(int32 Seat, const FString& Token)
{
    LocalTicket = Token;
    LocalTicketSeat = Seat;
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] rejoin ticket received for seat %d"), Seat);
}

void UAkUGCRpgNetSubsystem::GuestRejoin(int32 Slot, FName PlayerId, const TArray<FName>& RoomPlayers,
    const FString& DocumentJson, const FString& MapHash0, int32 TotalFrames)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        return;
    }
    RpgSubsystem->SetClientSimulation(true);
    RpgSubsystem->SetExternalClock(true);
    FString Error;
    if (!DocumentJson.IsEmpty()
        && !(RpgSubsystem->LoadProjectJson(DocumentJson, Error) && RpgSubsystem->StartProject(Error)))
    {
        NoteStatus(FString::Printf(TEXT("rejoin refused by the local document: %s"), *Error));
        return;
    }
    FString LocalMapHash;
    if (!DocumentJson.IsEmpty())
    {
        ComputeMapHash(DocumentJson, LocalMapHash);
    }
    if (!StartGuest(PlayerId, RoomPlayers, LocalMapHash, MapHash0, Error))
    {
        NoteStatus(FString::Printf(TEXT("cannot rejoin: %s"), *Error));
        return;
    }
    // The replay arrives in chunks (see GuestRejoinChunk): the header only says how much is coming.
    bApplyingReplay = true;
    RejoinProgress.Begin(TotalFrames);
    RejoinReceived.Reset();
    PendingRejoinFrameChunks.Reset();
    NextRejoinChunk = 0;
    Link.NoteRejoinProgress(0, TotalFrames);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] rejoin header: %d recorded frame(s) incoming"), TotalFrames);
}

void UAkUGCRpgNetSubsystem::GuestRejoinChunk(int32 Index, int32 ChunkCount, const TArray<FString>& Frames)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        return;
    }
    // Chunks can arrive out of order (that is what the window is for), but frames must be applied in order: hold
    // this chunk until the hole in front of it is filled, then drain as many as the buffer allows.
    if (RejoinReceived.Num() <= Index)
    {
        RejoinReceived.SetNum(Index + 1);
    }
    RejoinReceived[Index] = true;
    PendingRejoinFrameChunks.Add(Index, Frames);

    FString Error;
    TArray<FAkUGCRpgRoomApplyReport> Reports;
    while (const TArray<FString>* Due = PendingRejoinFrameChunks.Find(NextRejoinChunk))
    {
        const TArray<FString> ChunkFrames = *Due;
        for (const FString& FrameJson : ChunkFrames)
        {
            if (!Client.ReceiveFrameJson(FrameJson, &Error))
            {
                NoteStatus(FString::Printf(TEXT("rejoin chunk %d stopped: %s"), NextRejoinChunk, *Error));
                break;
            }
            if (!Client.ApplyReady(RpgSubsystem->GetRuntimeMutable(), Reports, &Error))
            {
                NoteStatus(FString::Printf(TEXT("rejoin chunk %d failed: %s"), NextRejoinChunk, *Error));
                break;
            }
        }
        PendingRejoinFrameChunks.Remove(NextRejoinChunk);
        ++NextRejoinChunk;
        FString ProgressError;
        RejoinProgress.NoteChunkApplied(ChunkFrames.Num(), &ProgressError);
    }
    RpgSubsystem->RefreshPresentation();
    Link.NoteRejoinProgress(RejoinProgress.GetApplied(), RejoinProgress.GetTotal());
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] REJOIN chunk %d/%d received (applied %d/%d frames, next %d)"),
        Index + 1, ChunkCount, RejoinProgress.GetApplied(), RejoinProgress.GetTotal(), NextRejoinChunk);

    // Report what this machine actually holds, not only what it applied: the host must be able to skip the chunks
    // that are already here, including those still waiting behind a hole.
    int32 Highest = INDEX_NONE;
    for (int32 Held = 0; Held < RejoinReceived.Num(); ++Held)
    {
        if (RejoinReceived[Held])
        {
            Highest = Held;
        }
    }
    if (AAkUGCRpgPlayerController* PC = LocalController(); Highest != INDEX_NONE)
    {
        PC->ServerRpgRejoinAck(Highest, static_cast<int32>(AkUGCRpgEncodeSack(RejoinReceived, Highest)));
    }
    if (NextRejoinChunk < ChunkCount)
    {
        return;
    }
    // Every chunk applied, in order: the replay is history and this guest is back on the host's frontier.
    bApplyingReplay = false;
    LastSentFrame = Client.GetFrame() - 1;
    if (bResyncAsSpectator)
    {
        // A repaired spectator stays a spectator: it watches, it does not play.
        bResyncAsSpectator = false;
        Link.NoteDegradedToSpectator(TEXT("观战中：视图已重新同步"));
        if (AAkUGCRpgPlayerController* PC = LocalController())
        {
            PC->ServerRpgSpectate();
        }
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] SPECTATOR RESYNCED at frame %d"), Client.GetFrame());
        NoteStatus(FString::Printf(TEXT("spectator resynced at frame %d"), Client.GetFrame()));
        return;
    }
    Link.Begin(GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] REJOINED frame=%d replayed=%d of %d applied=%d"), Client.GetFrame(),
        RejoinProgress.GetApplied(), RejoinProgress.GetTotal(), Client.GetAppliedFrames());
    NoteStatus(FString::Printf(TEXT("rejoined at frame %d"), Client.GetFrame()));
}

bool UAkUGCRpgNetSubsystem::HostExportState(AAkUGCRpgPlayerController* PC, FName Player, const FString& Ticket,
    FString& OutPackJson, FString& OutMessage)
{
    if (Role != EAkUGCRpgRoomRole::Host || !PC || Player.IsNone())
    {
        OutMessage = TEXT("only the host exports a state");
        return false;
    }
    // Same identity check as a rejoin: the pack is a whole authoritative world, so handing it out on a self-reported
    // name would let anyone watch (and, worse, mirror) a match they were never seated in.
    FString TicketError;
    if (!Tickets.Verify(Player, Ticket, &TicketError))
    {
        OutMessage = TicketError;
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] state export refused: %s"), *TicketError);
        return false;
    }
    UAkUGCRpgWorldSubsystem* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        OutMessage = TEXT("no simulation is running");
        return false;
    }
    FAkUGCRpgStatePack Pack;
    FString Error;
    if (!Relay.ExportState(RpgSubsystem->GetRuntimeMutable(), Pack, &Error))
    {
        OutMessage = Error;
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] state export refused: %s"), *Error);
        return false;
    }
    if (!FAkUGCRpgStatePack::Serialize(Pack, OutPackJson, &Error))
    {
        OutMessage = Error;
        return false;
    }
    OutMessage = FString::Printf(TEXT("state of frame %d (%d bytes)"), Pack.Frame, Pack.State.Num());
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] state export for '%s': frame=%d bytes=%d hash=%s"),
        *Player.ToString(), Pack.Frame, Pack.State.Num(), *Pack.Hash);
    return true;
}

bool UAkUGCRpgNetSubsystem::GuestAdoptState(const FString& PackJson, FString& OutMessage)
{
    if (Role != EAkUGCRpgRoomRole::Guest)
    {
        OutMessage = TEXT("only a guest adopts a state");
        return false;
    }
    UAkUGCRpgWorldSubsystem* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        OutMessage = TEXT("no simulation is running");
        return false;
    }
    FAkUGCRpgStatePack Pack;
    FString Error;
    if (!FAkUGCRpgStatePack::Deserialize(PackJson, Pack, &Error))
    {
        OutMessage = Error;
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] state adopt refused: %s"), *Error);
        return false;
    }
    if (!Client.AdoptState(Pack, RpgSubsystem->GetRuntimeMutable(), &Error))
    {
        OutMessage = Error;
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] state adopt refused: %s"), *Error);
        return false;
    }
    // Presentation follows the simulation: the adopted frame is a fresh anchor, so the interpolator must not blend
    // across the gap between where this machine was and where the host already is.
    RpgSubsystem->RefreshPresentation();
    OutMessage = FString::Printf(TEXT("adopted frame %d"), Pack.Frame);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] STATE ADOPTED frame=%d hash=%s next=%d"), Pack.Frame, *Pack.Hash,
        Client.GetFrame());
    NoteStatus(FString::Printf(TEXT("adopted the host state at frame %d"), Pack.Frame));
    return true;
}

bool UAkUGCRpgNetSubsystem::HostSpectate(AAkUGCRpgPlayerController* PC, FString& OutMessage)
{
    if (Role != EAkUGCRpgRoomRole::Host || !PC)
    {
        OutMessage = TEXT("only the host can put a seat into spectator mode");
        return false;
    }
    const FName Player = PlayerFor(PC);
    FString Error;
    if (!Relay.SetSpectator(Player, true, &Error))
    {
        OutMessage = Error;
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] spectate refused: %s"), *Error);
        return false;
    }
    OutMessage = FString::Printf(TEXT("'%s' is now spectating"), *Player.ToString());
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] %s (%d spectator(s))"), *OutMessage, Relay.GetSpectatorCount());
    return true;
}

bool UAkUGCRpgNetSubsystem::HostResendFrames(AAkUGCRpgPlayerController* PC, int32 From, int32 To,
    FString& OutMessage)
{
    ++ResendRequests;
    if (Role != EAkUGCRpgRoomRole::Host || !PC)
    {
        OutMessage = TEXT("only the host answers resend requests");
        return false;
    }
    TArray<FAkUGCRpgRoomFrame> Frames;
    const int32 Count = History.Collect(From, To, Frames);
    if (Count == 0)
    {
        OutMessage = FString::Printf(TEXT("frames %d..%d are no longer held (ring has %d..%d)"), From, To,
            History.GetOldestFrame(), History.GetNewestFrame());
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] resend refused: %s"), *OutMessage);
        return false;
    }
    for (const FAkUGCRpgRoomFrame& Frame : Frames)
    {
        FString Json;
        FString Error;
        if (FAkUGCRpgRoomFrame::Serialize(Frame, Json, &Error))
        {
            PC->ClientRpgFrame(Json);
            ++ResentFrames;
        }
    }
    OutMessage = FString::Printf(TEXT("resent %d frame(s) %d..%d"), Count, Frames[0].Frame, Frames.Last().Frame);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] %s"), *OutMessage);
    return true;
}

void UAkUGCRpgNetSubsystem::GuestDesync(const FString& Detail)
{
    bDesync = true;
    NoteStatus(FString::Printf(TEXT("desync: %s"), *Detail));
}

void UAkUGCRpgNetSubsystem::GuestClosed(const FString& Reason)
{
    const FString Why = Reason.IsEmpty() ? TEXT("closed by the host") : Reason;
    // Terminal for this connection: the HUD keeps saying so until the player joins again.
    Link.NoteKicked(Why);
    UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] KICKED: %s"), *Why);
    StopRoom(Why);
}

void UAkUGCRpgNetSubsystem::BroadcastDesync(const FString& Detail)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        if (auto* PC = Cast<AAkUGCRpgPlayerController>(It->Get()); PC && !PC->IsLocalController())
        {
            PC->ClientRpgDesync(Detail);
        }
    }
}

void UAkUGCRpgNetSubsystem::BroadcastClosed(const FString& Reason)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        if (auto* PC = Cast<AAkUGCRpgPlayerController>(It->Get()); PC && !PC->IsLocalController())
        {
            PC->ClientRpgClosed(Reason);
        }
    }
}

bool UAkUGCRpgNetSubsystem::ComputeMapHash(const FString& DocumentJson, FString& OutHash) const
{
    OutHash.Reset();
    FString Error;
    FAkUGCRpgDocument Parsed;
    if (!FAkUGCRpgDocumentCodec::FromJson(DocumentJson, Parsed, &Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] map hash skipped: %s"), *Error);
        return false;
    }
    FString Canonical;
    if (!FAkUGCRpgDocumentCodec::ToJson(Parsed, Canonical, &Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] map hash skipped: %s"), *Error);
        return false;
    }
    OutHash = FAkUGCRpgPackageCodec::ComputeContentHash(Canonical, &Error);
    if (OutHash.IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] map hash skipped: %s"), *Error);
        return false;
    }
    return true;
}

void UAkUGCRpgNetSubsystem::FinishRecording(const FString& Reason)
{
    if (!Recorder.IsRecording())
    {
        return;
    }
    const int32 Captured = Recorder.GetFrameCount();
    if (Captured <= 0)
    {
        // Nothing was released, so there is no match to archive; an empty file would only confuse a player.
        Recorder.Reset();
        return;
    }
    FAkUGCRpgReplay Replay;
    FString Error;
    if (!Recorder.Finish(Relay.GetSession().GetFrameHash(), Replay, &Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] replay not written: %s"), *Error);
        Recorder.Reset();
        return;
    }
    const FString FileName = FString::Printf(TEXT("%s%s.rpgrep.json"), AkUGCRpgNetRecipe::ReplayFilePrefix,
        *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
    const FString Path = FAkUGCRpgReplay::ReplayDirectory() / FileName;
    if (!FAkUGCRpgReplay::SaveFile(Replay, Path, &Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] replay not written: %s"), *Error);
        return;
    }
    LastReplayPath = Path;
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] replay of %d frames saved to %s (%s)"), Captured, *Path, *Reason);
}

void UAkUGCRpgNetSubsystem::DrainEvents()
{
    if (Role != EAkUGCRpgRoomRole::Host)
    {
        return;
    }
    for (const FAkUGCRpgRoomEvent& Event : Relay.GetEvents())
    {
        switch (Event.Type)
        {
        case EAkUGCRpgRoomEventType::PeerJoined:
        case EAkUGCRpgRoomEventType::PeerLeft:
        case EAkUGCRpgRoomEventType::PeerReconnected:
        case EAkUGCRpgRoomEventType::PeerTimedOut:
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] peer event %d: %s"), static_cast<int32>(Event.Type),
                *Event.Detail);
            break;
        case EAkUGCRpgRoomEventType::PeerDropped:
        {
            // A dropped peer keeps its seat and idles: the match must not freeze because somebody unplugged. The
            // peer itself is told why, because its own HUD has to say something more useful than "disconnected".
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] %s"), *Event.Detail);
            const FString Reason = FString::Printf(TEXT("主机判定你超时（%s）"), *Event.Detail);
            if (UWorld* World = GetWorld())
            {
                for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
                {
                    auto* PC = Cast<AAkUGCRpgPlayerController>(It->Get());
                    if (PC && !PC->IsLocalController() && PlayerFor(PC) == Event.Player)
                    {
                        PC->ClientRpgClosed(Reason);
                    }
                }
            }
            break;
        }
        case EAkUGCRpgRoomEventType::Desync:
            bDesync = true;
            BroadcastDesync(Event.Detail);
            BroadcastClosed(Event.Detail);
            break;
        case EAkUGCRpgRoomEventType::RoomClosed:
            BroadcastClosed(Event.Detail);
            break;
        }
    }
    Relay.ClearEvents();
}


// --- 房间大厅 (war3 lobby): the seam between FAkUGCRpgLobby and this machine's players.
namespace AkUGCRpgNetLobbyText
{
    /** Deterministic id for the map a session already runs, so the same document lists the same choice forever. */
    FGuid GuidFromText(const FString& Text)
    {
        const FTCHARToUTF8 Utf8(*Text);
        uint32 A = 2166136261u;
        uint32 B = 2166136261u ^ 0x9E3779B9u;
        uint32 C = 2246822519u;
        uint32 D = 3266489917u;
        for (int32 Index = 0; Index < Utf8.Length(); ++Index)
        {
            const uint8 Byte = static_cast<uint8>(Utf8.Get()[Index]);
            A = (A ^ Byte) * 16777619u;
            B = (B ^ Byte) * 2246822519u;
            C = (C ^ Byte) * 3266489917u;
            D = (D ^ Byte) * 668265263u;
        }
        return FGuid(A, B, C, D);
    }

    TArray<FString> Tokens(const FString& Arg)
    {
        TArray<FString> Out;
        Arg.ParseIntoArrayWS(Out);
        return Out;
    }

    FString SeatName(const FAkUGCRpgLobbySeat& Seat)
    {
        return Seat.Player.IsNone() ? FString(TEXT("-")) : Seat.Player.ToString();
    }

    /** One rendering for host and guest, so a screenshot of the lobby means the same thing on both machines. */
    FString Describe(const FAkUGCRpgLobby& InLobby)
    {
        if (!InLobby.IsOpen() && !InLobby.IsClosed())
        {
            return FString(TEXT("lobby: none (RpgLobby open starts one on the host)"));
        }
        FString Out = FString::Printf(TEXT("lobby: %s, %d/%d players, %d teams, host '%s'"),
            InLobby.IsStarted() ? TEXT("started") : (InLobby.IsClosed() ? TEXT("closed") : TEXT("open")),
            InLobby.GetPlayerCount(), InLobby.GetSeatCount(), InLobby.GetTeamCount(),
            *InLobby.GetHost().ToString());
        Out += InLobby.HasMap()
            ? FString::Printf(TEXT("\nmap: %s [%s]"), *InLobby.GetMapTitle(), *InLobby.GetMapHash().Left(12))
            : FString(TEXT("\nmap: none"));
        for (const FAkUGCRpgLobbySeat& Seat : InLobby.GetSeats())
        {
            Out += FString::Printf(TEXT("\n  slot %d | %s | team %d | %s%s%s"), Seat.Slot + 1, *SeatName(Seat),
                Seat.Team + 1, Seat.bHost ? TEXT("host ") : TEXT(""),
                Seat.bReady ? TEXT("ready") : TEXT("not-ready"), Seat.bClosed ? TEXT(" closed") : TEXT(""));
        }
        const TArray<FAkUGCRpgMapChoice>& Choices = InLobby.GetMapChoices();
        if (Choices.Num() > 0)
        {
            Out += TEXT("\nmaps:");
            for (int32 Index = 0; Index < Choices.Num(); ++Index)
            {
                const FAkUGCRpgMapChoice& Choice = Choices[Index];
                Out += FString::Printf(TEXT("\n  [%d] %s v%d (%d seats)"), Index + 1, *Choice.Title,
                    Choice.Version, Choice.Seats);
            }
        }
        for (const FString& Line : InLobby.GetChatLog())
        {
            Out += FString::Printf(TEXT("\nchat: %s"), *Line);
        }
        return Out;
    }
}

FName UAkUGCRpgNetSubsystem::ResolveHostName() const
{
    FString Value;
    if (FParse::Value(FCommandLine::Get(), TEXT("RpgPlayer="), Value) && !Value.IsEmpty())
    {
        return FName(*Value);
    }
    return FName(TEXT("host"));
}

bool UAkUGCRpgNetSubsystem::IsHosting() const
{
    return Role == EAkUGCRpgRoomRole::Host || (Lobby.IsOpen() && !Lobby.IsClosed());
}

bool UAkUGCRpgNetSubsystem::IsLobbyPhase() const
{
    return Lobby.IsOpen() && !Lobby.IsClosed() && !Lobby.IsStarted();
}

void UAkUGCRpgNetSubsystem::RefreshLobbyJson()
{
    FString Error;
    FString Json;
    if (!Lobby.Serialize(Json, &Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] snapshot unavailable: %s"), *Error);
        LobbyJson.Reset();
        return;
    }
    LobbyJson = Json;
}

void UAkUGCRpgNetSubsystem::BroadcastLobbyState()
{
    RefreshLobbyJson();
    UWorld* World = GetWorld();
    if (!World || LobbyJson.IsEmpty())
    {
        return;
    }
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        auto* PC = Cast<AAkUGCRpgPlayerController>(It->Get());
        if (!PC || PC->IsLocalController())
        {
            continue;
        }
        PC->ClientRpgLobbyState(LobbyJson);
    }
    if (LobbyProbeRequested())
    {
        // One line per broadcast, so the acceptance run sees the room exactly as it was sent.
        LobbyProbeLogSnapshot(TEXT("host"));
    }
}

FString UAkUGCRpgNetSubsystem::DescribeLobby() const
{
    // A guest never owns a lobby: whatever it last received is the whole truth it is allowed to read.
    const FAkUGCRpgLobby& Source = GetActiveLobby();
    return AkUGCRpgNetLobbyText::Describe(Source);
}

const FAkUGCRpgLobby& UAkUGCRpgNetSubsystem::GetActiveLobby() const
{
    // A fresh GuestLobby is neither open nor closed, which is exactly what "I have not received a snapshot yet"
    // looks like; anything else means the host has answered at least once.
    const bool bHasGuestSnapshot = GuestLobby.IsOpen() || GuestLobby.IsClosed();
    return bHasGuestSnapshot ? GuestLobby : Lobby;
}

FName UAkUGCRpgNetSubsystem::GetLocalLobbyName() const
{
    // Authority owns the lobby from the moment it opens, which is before Role becomes Host: the relay is only
    // configured at frame 0, so keying off Role would leave a hosting machine anonymous for the whole lobby phase.
    const UWorld* World = GetWorld();
    if (Role == EAkUGCRpgRoomRole::Host || (World && World->GetNetMode() != NM_Client && Lobby.IsOpen()))
    {
        return Lobby.GetHost();
    }
    return GuestSeatName;
}

bool UAkUGCRpgNetSubsystem::ResolveMapChoice(const FString& Arg, FGuid& OutId, FString& OutError) const
{
    const TArray<FAkUGCRpgMapChoice>& Choices = Lobby.GetMapChoices();
    const int32 Index = FCString::Atoi(*Arg);
    if (Index >= 1 && Index <= Choices.Num())
    {
        OutId = Choices[Index - 1].PackageId;
        return true;
    }
    for (const FAkUGCRpgMapChoice& Choice : Choices)
    {
        if (Choice.Title.Equals(Arg, ESearchCase::IgnoreCase)
            || Choice.PackageId.ToString().Equals(Arg, ESearchCase::IgnoreCase))
        {
            OutId = Choice.PackageId;
            return true;
        }
    }
    OutError = FString::Printf(TEXT("unknown map '%s'"), *Arg);
    return false;
}

bool UAkUGCRpgNetSubsystem::OpenLobby(FString& Error, int32 RequestedSeats)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        Error = TEXT("no rpg world subsystem");
        return false;
    }
    if (IsHosting())
    {
        Error = TEXT("this machine already hosts a lobby or a room");
        return false;
    }
    const FAkUGCRpgDocument& Document = RpgSubsystem->GetDocument();
    int32 Teams = 1;
    for (const FAkUGCRpgPlayerDefinition& Player : Document.Players)
    {
        Teams = FMath::Max(Teams, Player.Team + 1);
    }
    Teams = FMath::Clamp(Teams, AkUGCRpgLobbyLimits::MinTeams, AkUGCRpgLobbyLimits::MaxTeams);
    const int32 Authored = Document.Players.Num();
    const int32 Seats = FMath::Clamp(FMath::Max(RequestedSeats > 0 ? RequestedSeats : Authored,
        AkUGCRpgLobbyLimits::MinSeats), AkUGCRpgLobbyLimits::MinSeats, AkUGCRpgLobbyLimits::MaxSeats);
    const FName HostName = ResolveHostName();
    if (!Lobby.Open(HostName, Seats, Teams, &Error))
    {
        return false;
    }
    // A lobby is not a simulation. The host's world stops the moment a room exists, because every tick it kept for
    // itself during the lobby is a state no guest can ever reproduce - that is exactly a frame-0 desync.
    RpgSubsystem->SetExternalClock(true);

    // The map list is what this machine actually has installed. A package manifest does not carry a seat count,
    // so each package's document is read to know how many seats choosing it must open.
    TArray<FAkUGCRpgPackEntry> Installed;
    TArray<FString> Warnings;
    FAkUGCRpgPackLibrary::ListInstalled(Installed, &Warnings);
    for (const FString& Warning : Warnings)
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] map list: %s"), *Warning);
    }
    TMap<FGuid, int32> SeatsByPackage;
    for (const FAkUGCRpgPackEntry& Entry : Installed)
    {
        FAkUGCRpgPackage Package;
        FString ReadError;
        FAkUGCRpgDocument Parsed;
        if (!FAkUGCRpgPackLibrary::ReadFile(Entry.Path, Package, &ReadError)
            || !FAkUGCRpgDocumentCodec::FromJson(Package.DocumentJson, Parsed, &ReadError))
        {
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] map '%s' skipped: %s"), *Entry.Manifest.Title, *ReadError);
            continue;
        }
        SeatsByPackage.Add(Entry.Manifest.PackageId, Parsed.Players.Num());
    }
    TArray<FAkUGCRpgMapChoice> Choices;
    FString BuildError;
    if (!FAkUGCRpgLobby::BuildMapChoices(Installed, SeatsByPackage, Choices, &BuildError))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] map list: %s"), *BuildError);
    }

    // The map this session already runs is offered first: a host must be able to start without packaging the
    // document first, exactly like war3 lets you start a map you just opened in the editor.
    FString DocumentJson;
    FString CanonicalError;
    FGuid DefaultMap;
    if (FAkUGCRpgDocumentCodec::ToJson(Document, DocumentJson, &CanonicalError))
    {
        FAkUGCRpgMapChoice Current;
        Current.ContentHash = FAkUGCRpgPackageCodec::ComputeContentHash(DocumentJson, &CanonicalError);
        Current.PackageId = AkUGCRpgNetLobbyText::GuidFromText(
            Current.ContentHash.IsEmpty() ? Document.DisplayName : Current.ContentHash);
        Current.Title = FString::Printf(TEXT("%s (loaded map)"), *Document.DisplayName);
        Current.Author = TEXT("local");
        Current.Version = 1;
        Current.Seats = Document.Players.Num();
        DefaultMap = Current.PackageId;
        Choices.Insert(Current, 0);
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] loaded map not listable: %s"), *CanonicalError);
    }
    if (Choices.Num() == 0)
    {
        Lobby.Close(TEXT("no map"));
        Error = TEXT("no map is available: the loaded document could not be serialized and none is installed");
        return false;
    }
    if (!Lobby.SetMapChoices(Choices, &Error) || !Lobby.SelectMap(HostName, DefaultMap, &Error))
    {
        Lobby.Close(Error);
        return false;
    }
    NoteStatus(FString::Printf(TEXT("lobby opened for '%s'"), *HostName.ToString()));
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] %s"), *DescribeLobby());
    return true;
}

bool UAkUGCRpgNetSubsystem::HostLobbyIntent(const FString& Op, const FString& Arg, FName Actor, FString& OutMessage)
{
    if (!IsHosting())
    {
        OutMessage = TEXT("this machine is not hosting a lobby");
        return false;
    }
    if (Lobby.IsClosed())
    {
        OutMessage = TEXT("this lobby is closed");
        return false;
    }
    const FString Verb = Op.ToLower();
    const TArray<FString> Words = AkUGCRpgNetLobbyText::Tokens(Arg);
    auto Number = [&Words](int32 Index, int32 Fallback)
    {
        return Words.IsValidIndex(Index) ? FCString::Atoi(*Words[Index]) : Fallback;
    };
    auto Word = [&Words](int32 Index) { return Words.IsValidIndex(Index) ? Words[Index] : FString(); };
    if (Verb.IsEmpty() || Verb == TEXT("show") || Verb == TEXT("list") || Verb == TEXT("maps"))
    {
        OutMessage = DescribeLobby();
        return true;
    }
    if (Verb == TEXT("start"))
    {
        return StartMatchFromLobby(OutMessage);
    }

    FString Error;
    bool bApplied = true;
    if (Verb == TEXT("map"))
    {
        FGuid Id;
        bApplied = ResolveMapChoice(Word(0), Id, Error) && Lobby.SelectMap(Actor, Id, &Error);
    }
    else if (Verb == TEXT("join"))
    {
        bApplied = Lobby.Join(FName(*Word(0)), &Error);
    }
    else if (Verb == TEXT("leave"))
    {
        bApplied = Lobby.Leave(Actor, &Error);
    }
    else if (Verb == TEXT("slot"))
    {
        bApplied = Lobby.SetSeat(Actor, Actor, Number(0, 0) - 1, &Error);
    }
    else if (Verb == TEXT("move"))
    {
        bApplied = Lobby.SetSeat(Actor, FName(*Word(0)), Number(1, 0) - 1, &Error);
    }
    else if (Verb == TEXT("team"))
    {
        bApplied = Lobby.SetTeam(Actor, Actor, Number(0, 1) - 1, &Error);
    }
    else if (Verb == TEXT("moveteam"))
    {
        bApplied = Lobby.SetTeam(Actor, FName(*Word(0)), Number(1, 1) - 1, &Error);
    }
    else if (Verb == TEXT("ready"))
    {
        bApplied = Lobby.SetReady(Actor, Number(0, 1) != 0, &Error);
    }
    else if (Verb == TEXT("close"))
    {
        bApplied = Lobby.SetSeatClosed(Actor, Number(0, 0) - 1, true, &Error);
    }
    else if (Verb == TEXT("reopen"))
    {
        bApplied = Lobby.SetSeatClosed(Actor, Number(0, 0) - 1, false, &Error);
    }
    else if (Verb == TEXT("shuffle"))
    {
        bApplied = Lobby.RandomizeTeams(Actor, &Error);
    }
    else if (Verb == TEXT("say") || Verb == TEXT("chat"))
    {
        bApplied = Lobby.Chat(Actor, Arg, &Error);
    }
    else
    {
        OutMessage = FString::Printf(TEXT("unknown lobby command '%s'"), *Op);
        return false;
    }
    if (!bApplied)
    {
        OutMessage = Error.IsEmpty() ? FString(TEXT("refused")) : Error;
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] %s: %s refused: %s"), *Actor.ToString(), *Verb, *OutMessage);
        return false;
    }
    BroadcastLobbyState();
    if (Lobby.IsClosed())
    {
        // The room died before frame 0 (host left): the world it had frozen goes back to this machine.
        if (auto* RpgSubsystem = Rpg())
        {
            RpgSubsystem->SetExternalClock(false);
        }
    }
    OutMessage = DescribeLobby();
    return true;
}

bool UAkUGCRpgNetSubsystem::StartMatchFromLobby(FString& OutMessage)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        OutMessage = TEXT("no rpg world subsystem");
        return false;
    }
    if (Role != EAkUGCRpgRoomRole::None)
    {
        OutMessage = TEXT("a room is already running on this machine");
        return false;
    }
    FAkUGCRpgLobbyLaunch Launch;
    FString Error;
    if (!Lobby.Start(Lobby.GetHost(), true, Launch, &Error))
    {
        OutMessage = FString::Printf(TEXT("start refused: %s"), *Error);
        return false;
    }
    // Frame 0 has to be the document as authored. The host may have been simulating for a while before anybody
    // opened a room, and every one of those ticks is a state the guest can never reproduce - which is a desync
    // that looks like a network bug. Re-load and re-start, so both machines begin from the same tick 0.
    FString DocumentJson;
    FString DocumentError;
    const bool bHaveDocument = FAkUGCRpgDocumentCodec::ToJson(RpgSubsystem->GetDocument(), DocumentJson,
        &DocumentError);
    if (!bHaveDocument)
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] guests get no map document: %s"), *DocumentError);
    }
    else if (!(RpgSubsystem->LoadProjectJson(DocumentJson, DocumentError)
        && RpgSubsystem->StartProject(DocumentError)))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] could not re-baseline the map before frame 0: %s"),
            *DocumentError);
    }
    if (!Relay.Configure(Launch.Players, AkUGCRpgNetRecipe::FrameMilliseconds, AkUGCRpgNetRecipe::PeerTimeoutSeconds,
        AkUGCRpgNetRecipe::MaxTimeoutsBeforeDrop, &Error))
    {
        OutMessage = FString::Printf(TEXT("relay refused the lobby: %s"), *Error);
        return false;
    }
    FAkUGCRpgRoomSlot HostSlot;
    if (!Relay.Join(0, HostSlot, &Error))
    {
        Relay.CloseRoom();
        OutMessage = Error;
        return false;
    }
    // The lobby's seat order is what the command list is replayed with, so the relay must not renumber it.
    if (!Launch.Players.IsValidIndex(HostSlot.Slot) || Launch.Players[HostSlot.Slot] != HostSlot.Player)
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] seat order mismatch: relay seated '%s' in slot %d"),
            *HostSlot.Player.ToString(), HostSlot.Slot);
    }
    LocalPlayer = HostSlot.Player;
    MapHash = Launch.ContentHash;
    Role = EAkUGCRpgRoomRole::Host;
    FString RecordError;
    if (!Recorder.Begin(Launch.Players, MapHash, AkUGCRpgNetRecipe::FrameMilliseconds, &RecordError))
    {
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] recording disabled: %s"), *RecordError);
        Recorder.Reset();
    }
    RpgSubsystem->SetExternalClock(true);

    // Guests that were already waiting in the lobby take their relay seats in lobby order, then receive the map
    // plus the hash everyone must produce: the same handshake a plain -RpgNet=join performs.
    for (const FName& Player : Launch.Players)
    {
        AAkUGCRpgPlayerController* PC = nullptr;
        for (const TPair<TWeakObjectPtr<AAkUGCRpgPlayerController>, FName>& Pair : LobbyPlayers)
        {
            if (Pair.Value == Player && Pair.Key.IsValid())
            {
                PC = Pair.Key.Get();
                break;
            }
        }
        if (!PC || Player == LocalPlayer)
        {
            continue;
        }
        FAkUGCRpgRoomSlot GuestSlot;
        FString JoinError;
        if (!Relay.Join(ConnectionIdFor(PC), GuestSlot, &JoinError))
        {
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] '%s' could not take its seat: %s"), *Player.ToString(),
                *JoinError);
            PC->ClientRpgClosed(JoinError);
            continue;
        }
        if (bHaveDocument)
        {
            // The seat order is part of the handshake: the guest applies frame commands by slot, so it has to know
            // the same list the host configured the relay with.
            TArray<FString> RoomPlayers;
            RoomPlayers.Reserve(Launch.Players.Num());
            for (const FName& RoomPlayer : Launch.Players)
            {
                RoomPlayers.Add(RoomPlayer.ToString());
            }
            PC->ClientRpgJoined(GuestSlot.Slot, GuestSlot.Player.ToString(), RoomPlayers, DocumentJson, MapHash);
        }
    }
    NoteStatus(FString::Printf(TEXT("hosting '%s' as '%s' for %d slots"), *Lobby.GetMapTitle(),
        *LocalPlayer.ToString(), Launch.Players.Num()));
    BroadcastLobbyState();
    OutMessage = DescribeLobby();
    return true;
}

void UAkUGCRpgNetSubsystem::GuestLobbyState(const FString& Json)
{
    FAkUGCRpgLobby Restored;
    FString Error;
    if (!FAkUGCRpgLobby::Deserialize(Json, Restored, &Error))
    {
        NoteStatus(FString::Printf(TEXT("lobby snapshot rejected: %s"), *Error));
        return;
    }
    GuestLobby = MoveTemp(Restored);
    LobbyJson = Json;
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] %s"), *DescribeLobby());
    if (LobbyProbeRequested())
    {
        // Logged here rather than from the tick: two snapshots can arrive inside one frame, and the acceptance run
        // needs every state the guest actually received, not just the one that happened to survive to the next tick.
        LobbyProbeLogSnapshot(TEXT("guest"));
    }
}

FName UAkUGCRpgNetSubsystem::LobbyNameFor(AAkUGCRpgPlayerController* PC) const
{
    if (const FName* Found = LobbyPlayers.Find(PC))
    {
        return *Found;
    }
    return NAME_None;
}

FName UAkUGCRpgNetSubsystem::GetLobbyPlayerName(AAkUGCRpgPlayerController* PC) const
{
    return LobbyNameFor(PC);
}

bool UAkUGCRpgNetSubsystem::HostLobbyIntentFrom(AAkUGCRpgPlayerController* PC, const FString& Op, const FString& Arg,
    FString& OutMessage)
{
    if (!PC)
    {
        OutMessage = TEXT("no controller");
        return false;
    }
    // A remote verb is answered for the seat the lobby gave that connection: a guest can never act as the host
    // by naming somebody else, because the name is never read out of the command text.
    const FName Actor = LobbyNameFor(PC);
    if (Actor.IsNone())
    {
        OutMessage = TEXT("you are not seated in this lobby");
        return false;
    }
    const bool bApplied = HostLobbyIntent(Op, Arg, Actor, OutMessage);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] %s: %s -> %s"), *Actor.ToString(), *Op,
        bApplied ? TEXT("ok") : *OutMessage);
    return bApplied;
}

void UAkUGCRpgNetSubsystem::EnsureFaultConfigured()
{
    if (bFaultConfigured)
    {
        return;
    }
    bFaultConfigured = true;
    FString DropValue, StallValue, StallAtValue;
    double DropPercent = 0.0;
    if (FParse::Value(FCommandLine::Get(), TEXT("RpgNetDrop="), DropValue))
    {
        DropPercent = FCString::Atod(*DropValue);
    }
    if (FParse::Value(FCommandLine::Get(), TEXT("RpgNetStall="), StallValue))
    {
        FaultStallSeconds = FCString::Atod(*StallValue);
    }
    if (FParse::Value(FCommandLine::Get(), TEXT("RpgNetStallAt="), StallAtValue))
    {
        FaultStallAtFrame = FMath::Max(1, FCString::Atoi(*StallAtValue));
    }
    if (DropPercent <= 0.0 && FaultStallSeconds <= 0.0)
    {
        return;
    }
    // Seed fixed: a failing acceptance run has to be replayable frame for frame. The stall is armed later, by
    // ApplyInterpFaults, because arming needs a wall clock and the stream has to be warm first.
    FaultInjector.Configure(DropPercent, 0.0, 0.0, 1337);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNetFault] armed drop=%.1f%% stall=%.2fs at frame %d"),
        FaultInjector.GetDropPercent(), FaultStallSeconds, FaultStallAtFrame);
}

void UAkUGCRpgNetSubsystem::ApplyInterpFaults(int32 Frame)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    const double Now = World->GetTimeSeconds();
    // One stall per session: HasStalled() stays true after the first window, so the injector cannot re-arm itself and
    // turn the acceptance run into an endless freeze.
    if (!bFaultStallArmed && !FaultInjector.HasStalled() && FaultStallSeconds > 0.0 && Frame >= FaultStallAtFrame)
    {
        bFaultStallArmed = true;
        FaultInjector.ArmStall(Now, FaultStallSeconds);
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNetFault] stall begins at frame %d for %.2fs"), Frame,
            FaultStallSeconds);
    }
    // One-shot: report the end of the stall exactly once, whatever the drop dice say about this frame.
    if (bFaultStallArmed && FaultInjector.HasStalled() && !FaultInjector.IsStalling(Now))
    {
        bFaultStallArmed = false;
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNetFault] stream recovered at frame %d (dropped %d, held %d)"),
            Frame, InterpFaultDropped, InterpFaultHeld);
    }
    const FAkUGCRpgNetFaultResult Result = FaultInjector.Decide(Now);
    auto* RpgSubsystem = Rpg();
    if (Result.Decision == EAkUGCRpgNetFaultDecision::Emit && RpgSubsystem)
    {
        RpgSubsystem->PushInterpolationSample(Frame, Frame * (AkUGCRpgNetRecipe::FrameMilliseconds / 1000.0));
        return;
    }
    // Dropped and held frames are both simply not fed: replaying a held sample would have to carry its own positions
    // to be honest, and it would arrive with a stale frame number attached to fresh state.
    if (Result.Decision == EAkUGCRpgNetFaultDecision::Drop)
    {
        ++InterpFaultDropped;
    }
    else
    {
        ++InterpFaultHeld;
    }
}

void UAkUGCRpgNetSubsystem::PumpRejoinChunks()
{
    UWorld* World = GetWorld();
    if (!World || RejoinChunks.Num() == 0)
    {
        return;
    }
    const double Now = World->GetTimeSeconds();
    AAkUGCRpgPlayerController* PC = RejoinTarget.Get();
    TArray<int32> Due;
    RejoinSender.TakeDueChunks(Now, Due);
    if (RejoinSender.IsFailed())
    {
        const FString Reason = RejoinSender.GetFailReason();
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] rejoin flow failed: %s"), *Reason);
        if (PC)
        {
            PC->ClientRpgRejoinFailed(Reason);
        }
        RejoinSender.Reset();
        RejoinChunks.Reset();
        RejoinTarget.Reset();
        return;
    }
    if (!PC)
    {
        return;
    }
    // -RpgRejoinDropChunk=<n>: the first transmission of chunk n is thrown away on purpose, so an acceptance run
    // can create a real hole and watch the SACK bitmap close it. The sender believes it is in flight, so this is a
    // lost chunk, not a skipped one.
    static const int32 DropChunk = []
    {
        FString Value;
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropChunk="), Value))
        {
            return FMath::Max(0, FCString::Atoi(*Value) - 1);
        }
        return static_cast<int32>(INDEX_NONE);
    }();
    static const int32 DropCount = []
    {
        FString Value;
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropCount="), Value))
        {
            return FMath::Max(1, FCString::Atoi(*Value));
        }
        return 1;
    }();
    // Pattern switches: -RpgRejoinDropEvery=<n> (periodic), -RpgRejoinDropPercent=<p> (random, fixed seed) and
    // -RpgRejoinDropTotal=<k> (budget). The budget is spent once and never refilled, which is what makes
    // "the first attempt fails, pressing R works" deterministic instead of lucky.
    static const bool bPatternConfigured = []
    {
        FString Every, Percent, Total, Seed;
        const bool bAny = FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropEvery="), Every)
            || FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropPercent="), Percent);
        if (!bAny)
        {
            return false;
        }
        FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropTotal="), Total);
        FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropSeed="), Seed);
        return true;
    }();
    if (bPatternConfigured && !RejoinDropPattern.IsEnabled() && RejoinDropPattern.GetDropped() == 0)
    {
        FString Every, Percent, Total, Seed;
        FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropEvery="), Every);
        FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropPercent="), Percent);
        FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropTotal="), Total);
        FParse::Value(FCommandLine::Get(), TEXT("RpgRejoinDropSeed="), Seed);
        RejoinDropPattern.Configure(Every.IsEmpty() ? 0 : FCString::Atoi(*Every),
            Percent.IsEmpty() ? 0.0 : FCString::Atod(*Percent), Total.IsEmpty() ? 0 : FCString::Atoi(*Total),
            Seed.IsEmpty() ? 20260146 : FCString::Atoi(*Seed));
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] rejoin chunk loss pattern: every=%d percent=%.0f%% budget=%d"),
            FMath::Max(0, Every.IsEmpty() ? 0 : FCString::Atoi(*Every)),
            Percent.IsEmpty() ? 0.0 : FCString::Atod(*Percent), Total.IsEmpty() ? 0 : FCString::Atoi(*Total));
    }
    if (RejoinDropChunk != DropChunk)
    {
        RejoinDropChunk = DropChunk;
        RejoinDropRemaining = DropChunk == INDEX_NONE ? 0 : DropCount;
        RejoinDropSpent = 0;
    }
    for (const int32 Index : Due)
    {
        if (!RejoinChunks.IsValidIndex(Index))
        {
            continue;
        }
        if (RejoinDropPattern.IsEnabled() && RejoinDropPattern.ShouldDrop())
        {
            // The pattern lost this transmission: the sender still believes it is in flight, so it will time out.
            UE_LOG(LogTemp, Warning,
                TEXT("[AkUGCRpgNet] REJOIN lost chunk %d/%d to the loss pattern (%d/%d of budget)"), Index + 1,
                RejoinChunks.Num(), RejoinDropPattern.GetDropped(), RejoinDropPattern.GetBudget());
            continue;
        }
        if (Index == RejoinDropChunk && RejoinDropRemaining > 0)
        {
            // Deliberate repeated loss: with enough drops the sender hits its resend limit and the flow fails,
            // which is the behaviour this switch exists to exercise.
            --RejoinDropRemaining;
            ++RejoinDropSpent;
            UE_LOG(LogTemp, Warning,
                TEXT("[AkUGCRpgNet] REJOIN dropped chunk %d/%d on purpose (%d left)"), Index + 1,
                RejoinChunks.Num(), RejoinDropRemaining);
            continue;
        }
        TArray<FString> FrameJsons;
        FrameJsons.Reserve(RejoinChunks[Index].Frames.Num());
        for (const FAkUGCRpgRoomFrame& Frame : RejoinChunks[Index].Frames)
        {
            FString Json;
            if (FAkUGCRpgRoomFrame::Serialize(Frame, Json))
            {
                FrameJsons.Add(Json);
            }
        }
        RejoinChunkIndex = Index;
        PC->ClientRpgRejoinChunk(Index, RejoinChunks.Num(), FrameJsons);
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] REJOIN sent chunk %d/%d (%d frames, in flight %d, window %d, "
            "srtt=%.4f rto=%.4f)"),
            Index + 1, RejoinChunks.Num(), FrameJsons.Num(), RejoinSender.GetInFlight(), RejoinSender.GetWindow(),
            RejoinSender.GetSrtt(), RejoinSender.GetRtoSeconds());
    }
}

void UAkUGCRpgNetSubsystem::HostRejoinAck(AAkUGCRpgPlayerController* PC, int32 Highest, uint32 Bitmap,
    FString& OutMessage)
{
    UWorld* World = GetWorld();
    if (!World || Highest == INDEX_NONE)
    {
        OutMessage = TEXT("no chunk was acknowledged");
        return;
    }
    FString Error;
    // Selective: the bitmap says which chunks behind `Highest` the guest also holds, so the host can skip them
    // instead of resending everything up to the hole.
    if (!RejoinSender.AckSelective(Highest, Bitmap, World->GetTimeSeconds(), &Error))
    {
        OutMessage = Error;
        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] rejoin ACK refused: %s"), *Error);
        return;
    }
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] REJOIN ACK %d/%d (frames %d/%d)"), RejoinSender.GetAcked(),
        RejoinChunks.Num(), RejoinSender.GetAckedFrames(), RejoinSender.GetTotalFrames());
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] REJOIN SACK highest=%d/%d bitmap=0x%08x held_above=%d skipped=%d"),
        Highest + 1, RejoinChunks.Num(), Bitmap, RejoinSender.GetReceivedAbove(), RejoinSender.GetSkippedResends());
    if (RejoinSender.IsComplete())
    {
        OutMessage = FString::Printf(TEXT("all %d chunk(s) acknowledged, %d frames"), RejoinChunks.Num(),
            RejoinSender.GetAckedFrames());
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] REJOIN ACKED all %d chunk(s)"), RejoinChunks.Num());
        RejoinChunks.Reset();
        RejoinTarget.Reset();
        return;
    }
    OutMessage = FString::Printf(TEXT("chunk %d acknowledged (frontier %d)"), Highest + 1,
        RejoinSender.GetAcked());
    // The next chunk is due right now, and this is the only thing that sends it.
    PumpRejoinChunks();
}

void UAkUGCRpgNetSubsystem::LobbyProbeLogSnapshot(const TCHAR* RoleLabel)
{
    FAkUGCRpgLobbyView View;
    FString ViewError;
    const bool bBuilt = FAkUGCRpgLobbyView::Build(GetActiveLobby(), GetLocalLobbyName(), View, &ViewError);
    AAkUGCRpgPlayerController* PC = LocalController();
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=%s snapshot=%s view=%s panel=%d players=%d self=%s"),
        RoleLabel, *GetActiveLobby().Signature(), bBuilt ? *View.RowsSignature() : TEXT("none"),
        (PC && PC->IsLobbyPanelVisible()) ? 1 : 0, GetActiveLobby().GetPlayerCount(),
        *GetLocalLobbyName().ToString());
}

void UAkUGCRpgNetSubsystem::LobbyProbeTick(float DeltaTime)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    LobbyProbeElapsed += DeltaTime;
    AAkUGCRpgPlayerController* PC = LocalController();
    const bool bAuthority = World->GetNetMode() != NM_Client;

    if (bAuthority)
    {
        // -RpgLobbyProbeAttack=1: the host pokes the nearest enemy now and then. Without something actually happening
        // there is no event stream to observe, and an acceptance run about events with zero events proves nothing.
        static const bool bProbeAttack = []
        {
            FString Value;
            return FParse::Value(FCommandLine::Get(), TEXT("RpgLobbyProbeAttack="), Value)
                && !Value.IsEmpty() && Value != TEXT("0");
        }();
        if (bProbeAttack && Role == EAkUGCRpgRoomRole::Host && LobbyProbeElapsed >= LobbyProbeNextAttackSeconds)
        {
            LobbyProbeNextAttackSeconds = LobbyProbeElapsed + 0.5;
            if (auto* RpgSubsystem = Rpg(); RpgSubsystem)
            {
                const FAkUGCRpgSnapshot Snapshot = RpgSubsystem->GetSnapshot();
                const FAkUGCRpgDocument& Document = RpgSubsystem->GetDocument();
                const FName Player = RpgSubsystem->GetPlayerEntityId();
                const FAkUGCRpgUnitState* Self = Snapshot.Units.FindByPredicate(
                    [Player](const FAkUGCRpgUnitState& Unit) { return Unit.Id == Player && Unit.bAlive; });
                // Only hostile units are valid targets, and only ones we can actually reach: the previous version
                // attacked "whatever is nearest", which happily picked the quest NPC and produced 97 swings and zero
                // kills. That is not a bug in the game, it is a bug in the probe.
                const FAkUGCRpgUnitState* Target = nullptr;
                double BestDistance = TNumericLimits<double>::Max();
                if (Self)
                {
                    for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
                    {
                        if (!Unit.bAlive || Unit.Id == Player)
                        {
                            continue;
                        }
                        const FAkUGCRpgUnitDefinition* Definition = Document.Units.FindByPredicate(
                            [&Unit](const FAkUGCRpgUnitDefinition& Candidate) { return Candidate.Id == Unit.UnitId; });
                        if (!Definition || Definition->Faction != EAkUGCRpgFaction::Hostile)
                        {
                            continue;
                        }
                        const double Distance = FVector::Dist2D(Unit.Location, Self->Location);
                        if (Distance < BestDistance)
                        {
                            BestDistance = Distance;
                            Target = &Unit;
                        }
                    }
                }
                if (Self && Target)
                {
                    const FAkUGCRpgUnitDefinition* Definition = Document.Units.FindByPredicate(
                        [Target](const FAkUGCRpgUnitDefinition& Candidate) { return Candidate.Id == Target->UnitId; });
                    const FAkUGCRpgUnitDefinition* SelfDefinition = Document.Units.FindByPredicate(
                        [&Self](const FAkUGCRpgUnitDefinition& Candidate) { return Candidate.Id == Self->UnitId; });
                    const double Range = FMath::Max(60.0, SelfDefinition ? SelfDefinition->AttackRange * 0.8 : 160.0);
                    if (BestDistance > Range && PC)
                    {
                        // Walk into range first: an attack issued from across the map is rejected, which is exactly
                        // what made the previous run swing 97 times without a single death.
                        const FVector Direction = (Self->Location - Target->Location).GetSafeNormal2D();
                        const FVector Stand = Target->Location + Direction * Range * 0.9;
                        ++LobbyProbeAttacks;
                        PC->RpgMove(Stand.X, Stand.Y);
                        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=host step #%d toward '%s' (dist=%.0f "
                            "range=%.0f)"), LobbyProbeAttacks, *Target->Id.ToString(), BestDistance, Range);
                    }
                    else if (PC)
                    {
                        ++LobbyProbeAttacks;
                        PC->RpgAttack(Target->Id.ToString());
                        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=host attack #%d on '%s' (dist=%.0f "
                            "range=%.0f)"), LobbyProbeAttacks, *Target->Id.ToString(), BestDistance, Range);
                    }
                    if (!Definition)
                    {
                        UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobbyProbe] target '%s' has no definition"),
                            *Target->Id.ToString());
                    }
                }
                const int32 Kills = Snapshot.CombatEvents.FilterByPredicate([](const FAkUGCRpgCombatEvent& Event)
                {
                    return Event.Type == EAkUGCRpgCombatEventType::Kill;
                }).Num();
                if (Kills != LobbyProbeKillsSeen)
                {
                    LobbyProbeKillsSeen = Kills;
                    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=host kill observed=%d events=%d"), Kills,
                        Snapshot.CombatEventSequence);
                }
            }
        }
        // The host waits one second before opening: the world has to have started its document first, which is the
        // same ordering a player gets after the level finishes loading.
        if (!bLobbyProbeOpened && !Lobby.IsOpen() && !Lobby.IsClosed() && LobbyProbeElapsed >= 1.0)
        {
            bLobbyProbeOpened = true;
            // A probe room is explicitly two-seated: the demo documents author one player, and a one-seat room can
            // never prove that two machines agree about anything. -RpgLobbyProbeSeats=N overrides it.
            FString SeatsValue;
            int32 ProbeSeats = 2;
            if (FParse::Value(FCommandLine::Get(), TEXT("RpgLobbyProbeSeats="), SeatsValue))
            {
                ProbeSeats = FMath::Clamp(FCString::Atoi(*SeatsValue), AkUGCRpgLobbyLimits::MinSeats,
                    AkUGCRpgLobbyLimits::MaxSeats);
            }
            FString OpenError;
            const bool bOpened = OpenLobby(OpenError, ProbeSeats);
            if (bOpened && PC)
            {
                // Same panel a player sees after `RpgLobby open`; the probe never draws anything different.
                PC->ShowLobbyPanel(true);
            }
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=host open ok=%d seats=%d maps=%d%s%s"),
                bOpened ? 1 : 0, Lobby.GetSeatCount(), Lobby.GetMapChoices().Num(),
                bOpened ? TEXT("") : TEXT(" error="), bOpened ? TEXT("") : *OpenError);
        }
        if (Lobby.IsOpen())
        {
            // Snapshots are logged where they are broadcast; the tick only decides when the match may start.
            // Start only once the lobby itself says it may: that is the guest's ready flag arriving over the wire,
            // not a local assumption. bForce is what the UE entry uses, so the rule under test is CanStart's.
            FString Refusal;
            const bool bReadyToStart = Lobby.GetPlayerCount() >= 2 && Lobby.CanStart(&Refusal);
            if (!bLobbyProbeStarted && !Lobby.IsStarted() && bReadyToStart && LobbyProbeElapsed >= 2.0)
            {
                bLobbyProbeStarted = true;
                if (PC)
                {
                    PC->SubmitLobbyOp(TEXT("start"), FString());
                }
                else
                {
                    FString StartError;
                    StartMatchFromLobby(StartError);
                }
                UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=host start started=%d players=%d"),
                    Lobby.IsStarted() ? 1 : 0, Lobby.GetPlayerCount());
            }
            if (!bLobbyProbeStarted && !bLobbyProbeWarned && LobbyProbeElapsed >= 20.0)
            {
                bLobbyProbeWarned = true;
                UE_LOG(LogTemp, Warning,
                    TEXT("[AkUGCRpgLobbyProbe] role=host start blocked: players=%d canstart=%d reason=%s"),
                    Lobby.GetPlayerCount(), bReadyToStart ? 1 : 0, *Refusal);
            }
        }
        if (Role == EAkUGCRpgRoomRole::Host && !bLobbyProbeFrameLogged && Relay.GetSession().GetFrame() > 0)
        {
            bLobbyProbeFrameLogged = true;
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=host frame=%d players=%d"),
                Relay.GetSession().GetFrame(), Relay.GetConnectionCount());
        }
        return;
    }

    // Guest: everything it knows arrives in snapshots, so its probe is a reader plus one legal intent.
    if (GuestLobby.IsOpen() || GuestLobby.IsClosed())
    {
        // Ready up through the same path a click takes: intent to the host, answer as a new snapshot.
        FAkUGCRpgLobbyView SelfView;
        FString ViewError;
        const bool bHasView = FAkUGCRpgLobbyView::Build(GuestLobby, GetLocalLobbyName(), SelfView, &ViewError);
        const FAkUGCRpgLobbySeatRow* SelfRow = nullptr;
        for (const FAkUGCRpgLobbySeatRow& Row : SelfView.Seats)
        {
            if (Row.bSelf)
            {
                SelfRow = &Row;
                break;
            }
        }
        const bool bNeedsReady = bHasView && SelfRow && !SelfRow->bReady && !SelfView.bStarted && !SelfView.bClosed;
        if (PC && bNeedsReady && !bLobbyProbeReadySent && LobbyProbeElapsed >= LobbyProbeNextReadyAt)
        {
            bLobbyProbeReadySent = true;
            LobbyProbeNextReadyAt = LobbyProbeElapsed + 2.0;
            PC->SubmitLobbyOp(TEXT("ready"), TEXT("1"));
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest ready sent seat=%d"), SelfRow->Slot);
        }
        if (!bNeedsReady && bHasView)
        {
            // A refused intent comes back as the same snapshot, so the retry window reopens on the next change.
            bLobbyProbeReadySent = false;
        }
    }
    if (Role == EAkUGCRpgRoomRole::Guest && !bLobbyProbeFrameLogged && Client.GetFrame() > 0)
    {
        bLobbyProbeFrameLogged = true;
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest frame=%d buffered=%d"),
            Client.GetFrame(), Client.GetBufferedFrames());
    }
    // A probe run that got kicked puts itself back in: rejoin is a player action, and the probe is the player.
    if (PC && Link.NeedsRejoin() && !bLobbyProbeBadTicketSent && LobbyProbeBadTicketRequested())
    {
        // One deliberate refusal first: the acceptance run has to prove the host *checks* the ticket, not just that
        // a rejoin works when everything is right.
        bLobbyProbeBadTicketSent = true;
        PC->ServerRpgRejoin(GetLocalLobbyName().ToString(), TEXT("00000000-0000-bad"));
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest rejoin attempted with a forged ticket"));
        return;
    }
    // Spectator-only probe mode: skip the retries and degrade immediately, so the degrade path has its own
    // deterministic acceptance run instead of depending on how a retry happens to race the loss budget.
    static const bool bSpectateOnly = []
    {
        FString Value;
        return FParse::Value(FCommandLine::Get(), TEXT("RpgLobbyProbeSpectateOnly="), Value)
            && !Value.IsEmpty() && Value != TEXT("0");
    }();
    // The spectate-only probe does not need a kick: it degrades once the room has actually started running, which is
    // the state the degrade path has to survive (frames keep coming, commands stop, the match keeps advancing).
    static const int32 SpectateAtFrame = []
    {
        FString Value;
        if (FParse::Value(FCommandLine::Get(), TEXT("RpgLobbyProbeSpectateAt="), Value))
        {
            return FMath::Max(1, FCString::Atoi(*Value));
        }
        return 5;
    }();
    const bool bRoomRunning = Role == EAkUGCRpgRoomRole::Guest && Client.GetFrame() >= SpectateAtFrame;
    if (PC && bSpectateOnly && bRoomRunning && !Link.IsSpectating())
    {
        Link.NoteDegradedToSpectator(TEXT("观战中：重连未成功，仍接收画面"));
        PC->ServerRpgSpectate();
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest spectating (spectate-only probe)"));
        return;
    }
    // Retry watchdog: while this machine is in a dead end it keeps pressing R, once a second, up to a cap. It is
    // deliberately *not* keyed on the failure counter - a stale or dropped failure must not be able to stall a retry,
    // which is exactly what kept the failure drill from ever recovering.
    if (PC && Link.NeedsRejoin() && ProbeRejoinAttempts < 6)
    {
        const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
        if (Now >= ProbeRejoinNextTrySeconds)
        {
            ProbeRejoinNextTrySeconds = Now + 1.0;
            ++ProbeRejoinAttempts;
            LastProbeRejoinFailures = Link.GetRejoinFailures();
            PC->RequestRejoin();
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest rejoin retried (attempt %d, %d failures so far)"),
                ProbeRejoinAttempts, Link.GetRejoinFailures());
            return;
        }
    }
    if (PC && Link.NeedsRejoin() && !bLobbyProbeRejoinSent)
    {
        bLobbyProbeRejoinSent = true;
        // Deliberately the player's own path (R key / exec), not a direct RPC: the acceptance run has to exercise
        // what a human would press.
        PC->RequestRejoin();
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest rejoin requested as '%s'"),
            *GetLocalLobbyName().ToString());
    }
    // Out of retries: degrade to spectating instead of leaving the player staring at a dead screen. The host is told
    // so its seat stops waiting for commands, and the picture keeps coming down the same frame stream.
    if (PC && Link.NeedsRejoin() && ProbeRejoinAttempts >= 6 && !Link.IsSpectating())
    {
        Link.NoteDegradedToSpectator(TEXT("观战中：重连未成功，仍接收画面"));
        PC->ServerRpgSpectate();
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest spectating after %d failed rejoin attempt(s)"),
            ProbeRejoinAttempts);
    }
    // State-resync probe: a spectator that never saw frame 0 takes the host's world instead of replaying it. It runs
    // once the machine is actually spectating, so the request arrives while frames are flowing (the case the replay
    // path was worst at: the recorder no longer covers the start of the match).
    static const bool bStateResyncProbe = []
    {
        FString Value;
        return FParse::Value(FCommandLine::Get(), TEXT("RpgLobbyProbeStateResync="), Value)
            && !Value.IsEmpty() && Value != TEXT("0");
    }();
    if (PC && bStateResyncProbe && !bLobbyProbeStateResyncSent && Link.IsSpectating()
        && Client.GetFrame() >= SpectateAtFrame)
    {
        bLobbyProbeStateResyncSent = true;
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest state resync requested at frame %d"),
            Client.GetFrame());
        PC->RequestStateResync();
    }
    // Spectator panel read-out: the same numbers the HUD draws, logged so the acceptance run can assert them.
    if (Link.IsSpectating() && !bLobbyProbePanelLogged)
    {
        if (auto* RpgSubsystem = Rpg())
        {
            bLobbyProbePanelLogged = true;
            const FAkUGCRpgSpectatorSummary Summary = FAkUGCRpgSpectatorPanel::Build(RpgSubsystem->GetSnapshot(),
                RpgSubsystem->GetDocument(), GetCommittedFrame(), EAkUGCRpgSpectatorFollow::All);
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest panel frame=%d friendly=%d/%d hostile=%d/%d "
                "neutral=%d/%d text=%s"), Summary.Frame, Summary.FriendlyAlive, Summary.FriendlyTotal,
                Summary.HostileAlive, Summary.HostileTotal, Summary.NeutralAlive, Summary.NeutralTotal,
                *FAkUGCRpgSpectatorPanel::Describe(Summary));
        }
    }
    // The player-facing link verdict, drained from the link's own history: a phase that begins and ends between two
    // ticks is still an event the player lived through, and an acceptance run has to be able to see it.
    {
        TArray<FAkUGCRpgLinkTransition> Transitions;
        Link.CollectTransitions(LastProbeLinkSequence, Transitions);
        for (const FAkUGCRpgLinkTransition& Transition : Transitions)
        {
            LastProbeLinkSequence = Transition.Sequence;
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest linkphase=%d seq=%d at=%.2fs reason=%s"),
                static_cast<int32>(Transition.Phase), Transition.Sequence, Transition.TimeSeconds,
                *Transition.Reason);
        }
    }
    // The player-facing link verdict, logged on every change so an acceptance run can see Waiting and Kicked.
    if (Role == EAkUGCRpgRoomRole::Guest || Link.GetPhase() != EAkUGCRpgLinkPhase::Idle)
    {
        const int32 Phase = static_cast<int32>(Link.GetPhase());
        if (Phase != LastProbeLinkPhase)
        {
            LastProbeLinkPhase = Phase;
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest link=%d reason=%s waiting=%.2fs"),
                Phase, *Link.GetReason(), Link.GetSecondsSinceFrame());
        }
    }
    // Fault runs need the transitions, not just the final state: "it went gapped and came back" is the evidence.
    if (Role == EAkUGCRpgRoomRole::Guest && FaultInjector.IsEnabled())
    {
        if (auto* RpgSubsystem = Rpg())
        {
            const int32 State = RpgSubsystem->GetInterpolationState();
            if (State != LastProbeInterpState)
            {
                LastProbeInterpState = State;
                UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest interpstate=%d gaps=%d stalls=%d "
                    "dropped=%d held=%d faultdrop=%.1f%%"), State, RpgSubsystem->GetInterpolationGaps(),
                    RpgSubsystem->GetInterpolationStalls(), InterpFaultDropped, InterpFaultHeld,
                    FaultInjector.GetDropPercent());
            }
        }
    }
    // Smoothing needs two frames to work with, so it is reported as its own fact instead of being squeezed into the
    // frame-1 line (where the buffer is still too shallow to say anything).
    if (Role == EAkUGCRpgRoomRole::Guest && !bLobbyProbeInterpLogged)
    {
        if (auto* RpgSubsystem = Rpg(); RpgSubsystem && RpgSubsystem->IsInterpolating())
        {
            bLobbyProbeInterpLogged = true;
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest interp=1 frames=%d linear=%d snapped=%d "
                "teleport=%d lag=%.3f delay=%.3f jitter=%.3f target=%.3f adaptive=%d state=%d gaps=%d stalls=%d"),
                RpgSubsystem->GetInterpolatedFrames(), RpgSubsystem->GetInterpolatedSamples(),
                RpgSubsystem->GetSnappedSamples(), RpgSubsystem->GetTeleportSamples(),
                RpgSubsystem->GetInterpolationLag(), RpgSubsystem->GetInterpolationDelay(),
                RpgSubsystem->GetInterpolationJitter(), RpgSubsystem->GetInterpolationTargetDelay(),
                RpgSubsystem->IsInterpolationAdaptive() ? 1 : 0, RpgSubsystem->GetInterpolationState(),
                RpgSubsystem->GetInterpolationGaps(), RpgSubsystem->GetInterpolationStalls());
        }
    }
}
