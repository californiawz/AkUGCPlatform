#include "Rpg/AkUGCRpgNetSubsystem.h"
#include "Rpg/AkUGCRpgPlayerController.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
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
    Relay.CloseRoom();
    Super::Deinitialize();
}

bool UAkUGCRpgNetSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UAkUGCRpgNetSubsystem::IsTickable() const
{
    return Role != EAkUGCRpgRoomRole::None && !IsTemplate() && GetWorld() != nullptr;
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

bool UAkUGCRpgNetSubsystem::StartGuest(FName PlayerId, const FString& LocalMapHash, const FString& HostMapHash,
    FString& Error)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        Error = TEXT("no rpg world subsystem");
        return false;
    }
    TArray<FName> Players;
    for (const FAkUGCRpgPlayerDefinition& Player : RpgSubsystem->GetDocument().Players)
    {
        Players.Add(Player.Id);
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
}

bool UAkUGCRpgNetSubsystem::SubmitLocalInput(EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
    const FVector& Location, int32 SlotInInventory)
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
        NoteStatus(FString::Printf(TEXT("local command rejected: %s"), *Error));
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
    if (Role == EAkUGCRpgRoomRole::Host)
    {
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
    NoteStatus(FString::Printf(TEXT("frame %d, %d/%d peers, %d released"),
        Relay.GetSession().GetFrame(), Relay.GetConnectionCount(),
        Relay.GetSession().GetPlayerCount(), Relay.GetReleasedFrames()));
}

void UAkUGCRpgNetSubsystem::GuestTick(float DeltaTime)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem || !Client.IsConfigured())
    {
        return;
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
    RpgSubsystem->RefreshPresentation();
    if (AAkUGCRpgPlayerController* PC = LocalController())
    {
        for (const FAkUGCRpgRoomApplyReport& Report : Reports)
        {
            PC->ServerRpgHash(Report.Frame, Report.Hash);
        }
    }
    GuestPumpFrames();
    NoteStatus(FString::Printf(TEXT("frame %d (%d buffered)"), Client.GetFrame(), Client.GetBufferedFrames()));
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
    if (Role != EAkUGCRpgRoomRole::Host || !PC)
    {
        return false;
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
    if (auto* RpgSubsystem = Rpg())
    {
        FAkUGCRpgDocumentCodec::ToJson(RpgSubsystem->GetDocument(), DocumentJson, &Error);
    }
    PC->ClientRpgJoined(Slot.Slot, Slot.Player.ToString(), DocumentJson, MapHash);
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

void UAkUGCRpgNetSubsystem::GuestJoined(int32 Slot, FName PlayerId, const FString& DocumentJson,
    const FString& HostMapHash)
{
    auto* RpgSubsystem = Rpg();
    if (!RpgSubsystem)
    {
        return;
    }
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
    if (!StartGuest(PlayerId, LocalMapHash, HostMapHash, Error))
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
    FString Error;
    if (!Client.ReceiveFrameJson(FrameJson, &Error))
    {
        NoteStatus(FString::Printf(TEXT("frame rejected: %s"), *Error));
    }
}

void UAkUGCRpgNetSubsystem::GuestDesync(const FString& Detail)
{
    bDesync = true;
    NoteStatus(FString::Printf(TEXT("desync: %s"), *Detail));
}

void UAkUGCRpgNetSubsystem::GuestClosed(const FString& Reason)
{
    StopRoom(Reason.IsEmpty() ? TEXT("closed by the host") : Reason);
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
            // A dropped peer keeps its seat and idles: the match must not freeze because somebody unplugged.
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgNet] %s"), *Event.Detail);
            break;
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
