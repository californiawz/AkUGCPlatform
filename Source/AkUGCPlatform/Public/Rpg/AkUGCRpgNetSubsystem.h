#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Rpg/AkUGCRpgLobby.h"
#include "Rpg/AkUGCRpgNetFault.h"
#include "Rpg/AkUGCRpgNetResend.h"
#include "Rpg/AkUGCRpgNetLink.h"
#include "Rpg/AkUGCRpgNetTicket.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgNetRoom.h"
#include "Rpg/AkUGCRpgReplay.h"
#include "AkUGCRpgNetSubsystem.generated.h"

class AAkUGCRpgPlayerController;
class UAkUGCRpgWorldSubsystem;

/** Which side of a lockstep room this machine plays, or None for plain standalone. */
UENUM()
enum class EAkUGCRpgRoomRole : uint8
{
    None,
    Host,
    Guest
};

/**
 * Room transport adapter.
 *
 * The protocol lives in AkUGCCore (FAkUGCRpgRoomRelay / FAkUGCRpgRoomClient) and is asserted by automation
 * tests without an engine; this class is the thin UE seam: it owns the relay or the client, pumps the local
 * player's one-command-per-frame input into it, broadcasts committed frames to the guests over PlayerController
 * RPCs, and hands the clock to the room so the world subsystem stops advancing the simulation on its own.
 *
 * Standalone play never touches this: the role only becomes Host or Guest when the command line names it, so the
 * single-player path (and every existing regression) keeps driving the runtime directly.
 */
UCLASS()
class AKUGCPLATFORM_API UAkUGCRpgNetSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    /** -RpgNet=host starts a room, -RpgNet=join joins one; anything else (or nothing) is standalone. */
    static EAkUGCRpgRoomRole RequestedRole();
    static const TCHAR* RoleName(EAkUGCRpgRoomRole InRole);
    /**
     * -RpgLobbyProbe=<dir|1> turns this process into one half of the two-process lobby acceptance run: the host
     * opens the room and starts it once everybody is ready, the guest readies itself, and both log their snapshot
     * and panel digests so Tools/Tests/verify_rpg_lobby.py can compare two machines without XR.
     */
    static bool LobbyProbeRequested();
    /** -RpgLobbyProbeForgedTicket=1: try one rejoin with a forged ticket before the real one. */
    static bool LobbyProbeBadTicketRequested();

    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    virtual bool IsTickable() const override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

    UFUNCTION(BlueprintCallable, Category = "UGC|RPG|Net")
    bool StartHost(FString& Error);
    /**
     * Joins as one authored slot. `RoomPlayers` is the room's seat order (the list every peer's command slots line up
     * with); an empty list falls back to the document's own players. The two hashes are the map consistency gate: an
     * empty host hash means "the host did not tell us what it runs", which is not verified here (local start).
     */
    UFUNCTION(BlueprintCallable, Category = "UGC|RPG|Net")
    bool StartGuest(FName PlayerId, const TArray<FName>& RoomPlayers, const FString& LocalMapHash,
        const FString& HostMapHash, FString& Error);
    void StopRoom(const FString& Reason);

    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    bool IsActive() const { return Role != EAkUGCRpgRoomRole::None; }
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    EAkUGCRpgRoomRole GetRole() const { return Role; }
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FString GetStatus() const { return Status; }
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    bool HasDesync() const { return bDesync; }
    /** Authored slot this machine drives; None until the room assigned a seat. */
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FName GetLocalPlayerSlot() const { return LocalPlayer; }
    /** Canonical document hash of the map this machine plays; the value peers compare before frame 0. */
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FString GetMapHash() const { return MapHash; }
    /** Where the last finished match was archived, empty when nothing has been written yet. */
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FString GetLastReplayPath() const { return LastReplayPath; }
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    int32 GetRecordedFrames() const { return Recorder.GetFrameCount(); }

    /** Local player intent for the next frame the room will run; false leaves standalone handling in charge. */
    bool SubmitLocalInput(EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
        const FVector& Location, int32 SlotInInventory, bool bAttackMove = false,
        const TArray<FName>& ExtraUnits = TArray<FName>());

    // --- server side, driven by AAkUGCRpgPlayerController's Server RPCs.
    /** RequestedSlot names the seat the guest asks for; a seat the relay already gave up is reclaimed. */
    bool HostAccept(AAkUGCRpgPlayerController* PC, const FString& RequestedSlot = FString());
    void HostDrop(AAkUGCRpgPlayerController* PC);
    bool HostSubmit(AAkUGCRpgPlayerController* PC, const FString& CommandJson);
    bool HostReportHash(AAkUGCRpgPlayerController* PC, int32 Frame, const FString& Hash);

    // --- client side, driven by the Client RPCs.
    void GuestJoined(int32 Slot, FName PlayerId, const TArray<FName>& RoomPlayers, const FString& DocumentJson,
        const FString& HostMapHash);
    void GuestReceiveFrame(const FString& FrameJson);
    void GuestDesync(const FString& Detail);
    void GuestClosed(const FString& Reason);

    const FAkUGCRpgRoomRelay& GetRelay() const { return Relay; }
    const FAkUGCRpgRoomClient& GetClient() const { return Client; }

    // --- 房间大厅 (war3 lobby). Every rule lives in FAkUGCRpgLobby; this is the seam that turns exec text and
    // RPCs into calls on it and turns its snapshot into something a player can read.
    /**
     * Host: opens a lobby with this machine seated in slot 1 and the installed maps as its map list.
     * `RequestedSeats` overrides the document's own player count; 0 means "as many seats as the map authors".
     */
    UFUNCTION(BlueprintCallable, Category = "UGC|RPG|Net")
    bool OpenLobby(FString& Error, int32 RequestedSeats = 0);
    /** True while this machine owns a room: either a running relay or a lobby that has not started yet. */
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    bool IsHosting() const;
    bool IsLobbyPhase() const;
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FString GetLobbySnapshot() const { return LobbyJson; }
    /**
     * Host: one lobby intent. Ops are the verbs a war3 lobby offered - map, slot, team, ready, close, shuffle,
     * say, join, leave, start, show - and each one is a single call into the core lobby, never a rule of its own.
     */
    bool HostLobbyIntent(const FString& Op, const FString& Arg, FName Actor, FString& OutMessage);
    /** Host: the only path from a started lobby to frame 0; configures the relay with the lobby's seat order. */
    bool StartMatchFromLobby(FString& OutMessage);
    /**
     * Host: re-sends frames [From..To] out of the ring it keeps, so a guest that lost one can close the hole itself.
     * Answering is bounded (MaxPerResend) because a peer that is far behind needs a timeout, not a history lesson.
     */
    bool HostResendFrames(AAkUGCRpgPlayerController* PC, int32 From, int32 To, FString& OutMessage);
    /**
     * Host: puts a connection back in the seat it lost and sends it the recorded replay, so the guest replays the
     * match from frame 0 and ends up exactly where the room is. Deterministic lockstep makes that a command log
     * instead of a state snapshot.
     */
    bool HostRejoin(AAkUGCRpgPlayerController* PC, FName Player, const FString& Ticket, FString& OutMessage);
    /** Guest: replay the host's recording, then continue live from the frontier. */
    void GuestRejoin(int32 Slot, FName PlayerId, const TArray<FName>& RoomPlayers, const FString& DocumentJson,
        const FString& MapHash, int32 TotalFrames);
    /** Guest: one chunk of the replay; when the last one lands the guest is back in the match. */
    void GuestRejoinChunk(int32 Index, int32 ChunkCount, const TArray<FString>& Frames);
    /** Host: the guest applied chunk `Index`; the next one goes out only because of this. */
    void HostRejoinAck(AAkUGCRpgPlayerController* PC, int32 Highest, uint32 Bitmap, FString& OutMessage);
    /** Host: this connection will never play again in this match; its seat becomes a spectator seat. */
    bool HostSpectate(AAkUGCRpgPlayerController* PC, FString& OutMessage);
    /**
     * Host: pack the state of the frame that just finished, for a peer that cannot replay the match.
     *
     * The replay path hands over a command log; this hands over the world it produced. It is the only way to admit a
     * spectator after the recorder no longer covers the start of the match, and it is bound in time: the pack is only
     * useful if it describes a frame the adopter can continue from.
     */
    bool HostExportState(AAkUGCRpgPlayerController* PC, FName Player, const FString& Ticket, FString& OutPackJson,
        FString& OutMessage);
    /** Guest: adopt a host state pack instead of replaying, then keep receiving frames from there. */
    bool GuestAdoptState(const FString& PackJson, FString& OutMessage);
    int32 GetSpectatorCount() const { return Relay.GetSpectatorCount(); }
    int32 GetRejoinChunkIndex() const { return RejoinChunkIndex; }
    /** Guest: frames buffered but not applied yet, and whether the client is waiting on a hole. */
    int32 GetBufferedFrameCount() const { return Client.GetBufferedFrames(); }
    bool HasFrameGap() const { return Client.HasPendingGap(); }
    /** The frame the host last committed on this machine (guest: applied, host: released); INDEX_NONE before frame 0. */
    int32 GetCommittedFrame() const { return Role == EAkUGCRpgRoomRole::Host ? Relay.GetSession().GetFrame() : Client.GetFrame(); }
    int32 GetRejoinChunkCount() const { return RejoinSender.GetChunks(); }
    /** How many chunks are allowed in flight at once (sliding window). */
    int32 GetRejoinWindowSize() const { return RejoinSender.GetWindow(); }
    /** Guest: how far the rejoin has got, for the HUD and the probe. */
    int32 GetRejoinAppliedFrames() const { return RejoinProgress.GetApplied(); }
    int32 GetRejoinTotalFrames() const { return RejoinProgress.GetTotal(); }
    /** Guest: the ticket the host issued for this seat; empty before it was seated. */
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    FString GetRejoinTicket() const { return LocalTicket; }
    /** Guest: recorded the ticket the host sent with the seat. */
    void GuestTicket(int32 Seat, const FString& Token);
    /** Frames the host still holds for resending; 0 on a guest. */
    UFUNCTION(BlueprintPure, Category = "UGC|RPG|Net")
    int32 GetHistoricFrames() const { return History.Num(); }
    int32 GetResentFrames() const { return ResentFrames; }
    /** What this machine's connection looks like to the player: live, waiting for the host, or kicked. */
    const FAkUGCRpgClientLink& GetLink() const { return Link; }
    /** The same link state, writable: the controller records that the player asked to rejoin. */
    FAkUGCRpgClientLink& GetLinkMutable() { return Link; }
    /** Guest: the host refused the rejoin; the player goes back to "kicked" with the host's reason. */
    void GuestRejoinFailed(const FString& Reason);
    int32 GetResendRequests() const { return ResendRequests; }
    /** Guest: the host's snapshot; the guest never mutates it, it only reads its own row out of it. */
    void GuestLobbyState(const FString& Json);
    /** Host: an intent that arrived over the wire, always answered for the sender's own seat. */
    bool HostLobbyIntentFrom(AAkUGCRpgPlayerController* PC, const FString& Op, const FString& Arg,
        FString& OutMessage);
    /** The name this connection holds in the lobby, None before it joined or once the relay took over. */
    FName GetLobbyPlayerName(AAkUGCRpgPlayerController* PC) const;
    /** Seat table plus map list, in the same words on host and guest, so a bug report reads the same both ways. */
    FString DescribeLobby() const;
    const FAkUGCRpgLobby& GetLobby() const { return Lobby; }
    /**
     * The lobby this machine is actually looking at: its own while it hosts, otherwise the last snapshot the host
     * sent. The panel builds its view model from this one, so host and guest render the same rules.
     */
    const FAkUGCRpgLobby& GetActiveLobby() const;
    /**
     * The seat name this machine holds in that lobby, None while it holds none. A host knows its own name; a guest
     * is told its name by the host, because the host is the one that invents it when the guest asks for none.
     */
    FName GetLocalLobbyName() const;
    /** Guest: the seat name the host assigned to this connection. */
    void GuestLobbySeat(FName Name) { GuestSeatName = Name; }

private:
    UAkUGCRpgWorldSubsystem* Rpg() const;
    AAkUGCRpgPlayerController* LocalController() const;
    void BroadcastFrame(const FAkUGCRpgRoomFrame& Frame);
    void BroadcastDesync(const FString& Detail);
    void BroadcastClosed(const FString& Reason);
    int32 ConnectionIdFor(AAkUGCRpgPlayerController* PC);
    FName PlayerFor(AAkUGCRpgPlayerController* PC) const;
    void HostTick(float DeltaTime);
    void GuestTick(float DeltaTime);
    void HostFlushInput();
    void GuestPumpFrames();
    bool SendGuestCommand(const FAkUGCRpgNetCommand& Command);
    void DrainEvents();
    void NoteStatus(const FString& InStatus);
    /** Archives the recorded command log; a match that never released a frame writes nothing. */
    void FinishRecording(const FString& Reason);
    bool ComputeMapHash(const FString& DocumentJson, FString& OutHash) const;
    /** Host: pushes the current lobby snapshot to every seated connection. */
    void BroadcastLobbyState();
    /** Host: the name this seat answers to; the lobby seats people, not connections. */
    FName LobbyNameFor(AAkUGCRpgPlayerController* PC) const;
    FName ResolveHostName() const;
    /** Rebuilds LobbyJson from whichever lobby this machine is allowed to read. */
    void RefreshLobbyJson();
    /** Host: turns a map argument (1-based index, title or id) into a package id from the lobby's own list. */
    bool ResolveMapChoice(const FString& Arg, FGuid& OutId, FString& OutError) const;
    /** Reads the -RpgNetDrop / -RpgNetStall / -RpgNetStallAt switches once. */
    void EnsureFaultConfigured();
    /** Applies the picture-path fault injection to one committed frame before it reaches the interpolator. */
    void ApplyInterpFaults(int32 Frame);
    /** Host: sends the chunk the ACK flow says is due, or resends the one that timed out. */
    void PumpRejoinChunks();
    /** One probe step; only ever called when LobbyProbeRequested() said so. */
    void LobbyProbeTick(float DeltaTime);
    /** Probe evidence: the lobby digest plus the panel digest, in one line a script can parse. */
    void LobbyProbeLogSnapshot(const TCHAR* RoleLabel);
    bool bLobbyProbeOpened = false;
    bool bLobbyProbeStarted = false;
    bool bLobbyProbeFrameLogged = false;
    bool bLobbyProbeInterpLogged = false;
    bool bLobbyProbeRejoinSent = false;
    bool bLobbyProbeBadTicketSent = false;
    bool bLobbyProbePanelLogged = false;
    /** Probe: cursor into the link's transition history, so every phase the player went through is logged once. */
    int32 LastProbeLinkSequence = -1;
    /** Probe: whether the state-resync request has already gone out, so it is not repeated every tick. */
    bool bLobbyProbeStateResyncSent = false;
    /** Probe: the host attacks the nearest enemy periodically, so a spectator sees real kills and casts. */
    double LobbyProbeNextAttackSeconds = 0.0;
    int32 LobbyProbeAttacks = 0;
    int32 LobbyProbeKillsSeen = 0;
    /** Last interpolation state the probe reported, so only real transitions are logged. */
    int32 LastProbeInterpState = -1;
    FAkUGCRpgNetFaultInjector FaultInjector;
    /** Host: the last broadcasts, so a lost frame can be answered instead of desyncing the room. */
    FAkUGCRpgFrameHistory History;
    /** Guest: when to ask again for a hole, and when to give up on it. */
    FAkUGCRpgFrameResendPolicy ResendPolicy;
    /** Guest: the player-facing verdict; the HUD reads this and nothing else. */
    FAkUGCRpgClientLink Link;
    /** Host: proof that a rejoin comes from the player it seated, not from somebody using their name. */
    FAkUGCRpgSeatTicketBook Tickets;
    /** Guest: the ticket this seat was given, sent back with a rejoin request. */
    FString LocalTicket;
    int32 LocalTicketSeat = INDEX_NONE;
    /**
     * Guest: true while a replay is being applied. Live frames must be dropped during that window - they are ahead of
     * the replay, and applying them first would run the match out of order and make the world diverge for good.
     */
    bool bApplyingReplay = false;
    /** Guest: hashes not reported because this machine is watching rather than playing. */
    /** Spectator frames that did report a hash. Kept apart only so the status line can call them out. */
    int32 SpectatorHashesReported = 0;
    /** Guest: live frames dropped because a replay was in progress. */
    int32 FramesDroppedDuringReplay = 0;
    /** Guest: true while a rejoin is being used to repair a spectator's view rather than to re-enter the match. */
    bool bResyncAsSpectator = false;
    double ResyncCooldownSeconds = 0.0;
    /** Guest: the last frame applied and when, so a stall can be noticed even when the buffer looks empty. */
    int32 LastAppliedFrame = INDEX_NONE;
    double LastAppliedSeconds = 0.0;
    double StallRequestSeconds = 0.0;
    /** Guest: how far the chunked rejoin has got. */
    FAkUGCRpgRejoinProgress RejoinProgress;
    int32 PendingRejoinChunks = 0;
    /** Host: ACK-driven sender, one chunk in flight at a time. */
    FAkUGCRpgRejoinWindow RejoinSender;
    TArray<FAkUGCRpgRejoinChunk> RejoinChunks;
    TWeakObjectPtr<AAkUGCRpgPlayerController> RejoinTarget;
    int32 RejoinChunkIndex = INDEX_NONE;
    /** Guest: which rejoin chunks this machine actually holds, so it can report a SACK instead of a bare index. */
    TArray<bool> RejoinReceived;
    /** Host: how many more times the configured chunk is thrown away (-RpgRejoinDropCount). */
    int32 RejoinDropRemaining = 0;
    int32 RejoinDropChunk = INDEX_NONE;
    int32 RejoinDropSpent = 0;
    /** Host: periodic/random chunk loss with a budget that survives across rejoin attempts. */
    FAkUGCRpgRejoinDropPattern RejoinDropPattern;
    /** Probe: how many times it has retried a failed rejoin, and the failure count it last reacted to. */
    int32 ProbeRejoinAttempts = 0;
    int32 LastProbeRejoinFailures = 0;
    /** Probe: earliest time it may press R again; a watchdog, so a stale failure counter cannot stall it. */
    double ProbeRejoinNextTrySeconds = 0.0;
    /** Guest: chunks that arrived out of order and are waiting for the hole in front of them. */
    TMap<int32, TArray<FString>> PendingRejoinFrameChunks;
    /** Guest: the first chunk that has not been applied yet; the rejoin is only done when it passes the last. */
    int32 NextRejoinChunk = 0;
    /** Last link phase the probe reported, so only real transitions are logged. */
    int32 LastProbeLinkPhase = -1;
    double TransportDropPercent = 0.0;
    bool bTransportDropConfigured = false;
    FRandomStream TransportRandom;
    /** Deterministic every-Nth-frame loss for acceptance runs; 0 disables it. */
    int32 TransportDropEvery = 0;
    /** Stop dropping after this many frames; 0 means "never stop". */
    int32 TransportDropLimit = 0;
    int32 TransportSeen = 0;
    int32 TransportDropped = 0;
    int32 ResentFrames = 0;
    int32 ResendRequests = 0;
    /** Set while the guest is inside a hole it has asked about, so recovery can be reported exactly once. */
    int32 RecoveringFrame = INDEX_NONE;
    bool bFaultConfigured = false;
    bool bFaultStallArmed = false;
    double FaultStallSeconds = 0.0;
    int32 FaultStallAtFrame = 20;
    int32 InterpFaultDropped = 0;
    int32 InterpFaultHeld = 0;
    bool bLobbyProbeReadySent = false;
    bool bLobbyProbeWarned = false;
    double LobbyProbeElapsed = 0.0;
    double LobbyProbeNextReadyAt = 0.0;

    FAkUGCRpgRoomRelay Relay;
    FAkUGCRpgRoomClient Client;
    /** Host-side lobby; a guest only ever holds a read-only copy in GuestLobby. */
    FAkUGCRpgLobby Lobby;
    FAkUGCRpgLobby GuestLobby;
    FString LobbyJson;
    /** Which player name each connected guest occupies in the lobby (before the relay exists). */
    TMap<TWeakObjectPtr<AAkUGCRpgPlayerController>, FName> LobbyPlayers;
    int32 NextLobbyGuestId = 1;
    /** Guest side: the name the host gave this connection, so a guest can find its own row in the snapshot. */
    FName GuestSeatName;
    /** Host-side command log of the running match; archived when the room stops. */
    FAkUGCRpgReplayRecorder Recorder;
    FString MapHash;
    FString LastReplayPath;
    TMap<TWeakObjectPtr<AAkUGCRpgPlayerController>, int32> ConnectionIds;
    /** Latest intent that has not been stamped into a frame yet; consumed exactly once. */
    FAkUGCRpgNetCommand PendingInput;
    FName LocalPlayer;
    FString Status;
    int32 NextConnectionId = 1;
    /** Highest frame this guest already sent a command for. */
    int32 LastSentFrame = -1;
    EAkUGCRpgRoomRole Role = EAkUGCRpgRoomRole::None;
    bool bHasPendingInput = false;
    bool bDesync = false;
};
