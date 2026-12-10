#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgStatePack.h"

struct FAkUGCRpgDocument;
class FAkUGCRpgRuntime;

/**
 * Room layer: the transport contract that sits on top of the lockstep session.
 *
 * War3's model in one sentence: peers never exchange state, the host only relays *who said what for which frame*,
 * and everybody replays the same ordered list. This file implements exactly that relay (host side) and the
 * receiving end (peer side) as pure logic, so the whole protocol - joining, frame pacing, lag guard, drop and
 * rejoin, desync verdict - can be asserted without a single packet. The UE RPCs that carry these texts live in
 * the game module and stay thin on purpose: everything that decides who may advance the clock is here.
 */
namespace AkUGCRpgNetRoomLimits
{
    /** Wire marker for a frame broadcast; anything else is not ours and is refused. */
    inline constexpr const TCHAR* FrameFormat = TEXT("akugc.rpg.netframe");
    inline constexpr int32 FrameFormatVersion = 1;
    /** war3 shows "waiting for player" and then plays on; a peer has this long to speak before we NoOp for it. */
    inline constexpr double DefaultPeerTimeoutSeconds = 1.0;
    inline constexpr double MinPeerTimeoutSeconds = 0.1;
    inline constexpr double MaxPeerTimeoutSeconds = 10.0;
    /** Consecutive timeouts before the peer is treated as dropped (still NoOp'd, but visibly gone). */
    inline constexpr int32 DefaultMaxTimeoutsBeforeDrop = 3;
    inline constexpr int32 MaxTimeoutsBeforeDrop = 32;
    /** Catch-up cap per tick, so a long hitch cannot spiral into an unbounded loop of frames. */
    inline constexpr int32 MaxFramesPerTick = 8;
    /** Jitter buffer on the receiving end; a frame further ahead than this is refused, not buffered. */
    /**
     * How far ahead of its own frame a peer may buffer. It has to cover a stall: after one second of silence the host
     * releases a burst, and a small cap turns that burst into permanently rejected frames - which is exactly how a
     * spectator used to get stuck at frame 51 while the match ran on without it.
     */
    inline constexpr int32 MaxBufferedFrames = 256;
    /** Ring size for join/leave/timeout/desync notices. */
    inline constexpr int32 MaxRoomEvents = 64;
    /** A frame broadcast carries one command per slot, so this is generous but still a hard bound. */
    inline constexpr int32 MaxFrameJsonBytes = 8192;
    /** How many released frame checksums the host keeps to compare peer reports against. */
    inline constexpr int32 HostHashHistory = 256;
}

/** Room notices, newest last, bounded by MaxRoomEvents; the adapter turns these into HUD lines and logs. */
enum class EAkUGCRpgRoomEventType : uint8
{
    PeerJoined,
    PeerLeft,
    PeerTimedOut,
    PeerDropped,
    Desync,
    RoomClosed,
    /** A seat that was given up for dead came back; war3 lets the match continue with the same units. */
    PeerReconnected
};

struct AKUGCCORE_API FAkUGCRpgRoomEvent
{
    EAkUGCRpgRoomEventType Type = EAkUGCRpgRoomEventType::PeerJoined;
    int32 ConnectionId = INDEX_NONE;
    /** Slot index in the configured player list; the broadcast order depends on it. */
    int32 Slot = INDEX_NONE;
    FName Player;
    /** Frame the event is about: the frame that stalled or desynced, or -1 for membership changes. */
    int32 Frame = INDEX_NONE;
    FString Detail;
};

/** Slot assignment handed to a connection when it joins. */
struct AKUGCCORE_API FAkUGCRpgRoomSlot
{
    int32 Slot = INDEX_NONE;
    FName Player;
};

/**
 * One released frame, exactly as the host broadcasts it.
 *
 * `Commands` holds one command JSON per slot in slot order - the same order the session applies them in - so a
 * peer never has to re-derive who goes first. It is a text payload end to end, which is what makes the wire
 * assertion in the tests meaningful: the peers only ever see this string.
 */
struct AKUGCCORE_API FAkUGCRpgRoomFrame
{
    int32 Frame = 0;
    TArray<FString> Commands;

    /** Frame must be non-negative and carry 1..MaxPlayers well-formed commands. */
    bool Validate(FString* Error = nullptr) const;
    static bool Serialize(const FAkUGCRpgRoomFrame& In, FString& OutJson, FString* Error = nullptr);
    static bool Deserialize(const FString& Json, FAkUGCRpgRoomFrame& Out, FString* Error = nullptr);
};

/** What a peer tells the host after applying a frame: "my state hashed to this". Never state, just a probe. */
struct AKUGCCORE_API FAkUGCRpgRoomApplyReport
{
    int32 Frame = 0;
    FString Hash;
};

/**
 * Host-side room: membership, frame pacing, lag guard and the desync verdict.
 *
 * The relay owns the authoritative clock. Nothing else may call Advance: the relay releases a frame only when
 * every slot has spoken and the frame is due by wall clock, which is what stops a fast peer from running ahead.
 */
class AKUGCCORE_API FAkUGCRpgRoomRelay
{
public:
    /** PlayerIds must match the document's active players; the order is the application order on every peer. */
    bool Configure(const TArray<FName>& PlayerIds,
        int32 InFrameMilliseconds = AkUGCRpgNetLimits::DefaultFrameMilliseconds,
        double InPeerTimeoutSeconds = AkUGCRpgNetRoomLimits::DefaultPeerTimeoutSeconds,
        int32 InMaxTimeoutsBeforeDrop = AkUGCRpgNetRoomLimits::DefaultMaxTimeoutsBeforeDrop,
        FString* Error = nullptr);
    bool IsConfigured() const { return bConfigured; }
    /** A closed room refuses joins, submits and ticks; it is how a desync stops the match for good. */
    bool IsClosed() const { return bClosed; }
    void CloseRoom();

    /** Gives the connection the lowest free slot; reclaims the same slot when the player rejoins after a drop. */
    bool Join(int32 ConnectionId, FAkUGCRpgRoomSlot& OutSlot, FString* Error = nullptr);
    bool Leave(int32 ConnectionId, FString* Error = nullptr);
    /**
     * Gives a seat back to the player who owns it after their connection died.
     *
     * Only a seat the relay has already declared dropped can be taken over: a live peer holds its seat until the
     * lag guard gives up on it, so a stranger can never hijack someone else's units by claiming their name. The
     * seat keeps its slot index (the application order must not change), the timeout count is cleared and the
     * old connection id is forgotten.
     */
    bool Reconnect(int32 ConnectionId, FName Player, FAkUGCRpgRoomSlot& OutSlot, FString* Error = nullptr);
    int32 GetConnectionCount() const { return Peers.Num(); }
    /** Connection ids in join order, so the adapter can broadcast to exactly the joined peers. */
    TArray<int32> GetConnectionIds() const;
    bool FindSlot(int32 ConnectionId, FAkUGCRpgRoomSlot& OutSlot) const;
    int32 FindConnection(FName Player) const;
    /** Dropped peers stay in the match (NoOp'd every frame) but are no longer trusted to drive anything. */
    bool IsDropped(FName Player) const;
    int32 GetTimeoutCount(FName Player) const;
    FName GetPlayerForConnection(int32 ConnectionId) const;

    /** One peer's command. The command must name that peer's own slot; a mismatch is refused, never rewritten. */
    bool Submit(int32 ConnectionId, const FString& CommandJson, FString* Error = nullptr);
    /** The host's own intent, submitted exactly like a remote peer's but without a connection id. */
    bool SubmitHost(FName Player, EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
        FVector Location, int32 Slot, FString* Error = nullptr);

    /**
     * Runs the room for one tick: NoOps peers that ran out of time, then advances every due frame whose commands
     * are complete, appending one broadcast per frame. Returns false only on a real fault (the caller keeps the
     * room alive; a timed-out peer is a normal event, not an error).
     */
    bool Tick(double DeltaSeconds, FAkUGCRpgRuntime& Runtime, TArray<FAkUGCRpgRoomFrame>& OutFrames,
        FString* Error = nullptr);

    /**
     * A seat that watches instead of playing: it still receives every frame, but it never owes a command and any it
     * sends are refused. This is what a guest becomes when a rejoin cannot be completed - the match must not be held
     * hostage by somebody who can no longer play it.
     */
    bool SetSpectator(FName Player, bool bSpectator, FString* Error = nullptr);
    bool IsSpectator(FName Player) const { return Spectators.Contains(Player); }
    int32 GetSpectatorCount() const { return Spectators.Num(); }

    /**
     * The state of the last completed frame, packed for a peer that cannot replay the match.
     *
     * The relay owns the frame clock but not the world, so the runtime is passed in: the pack must describe exactly
     * the frame the session just finished, otherwise the adopter would start from a state nobody ever had.
     */
    bool ExportState(const FAkUGCRpgRuntime& Runtime, struct FAkUGCRpgStatePack& Out, FString* Error = nullptr) const;

    /** Compares a peer's checksum with the host's. First mismatch latches the desync and closes the room. */
    bool ReportHash(FName Player, int32 Frame, const FString& Hash, FString* Error = nullptr);
    bool FindHostHash(int32 Frame, FString& OutHash) const;

    FAkUGCRpgLockstepSession& GetSession() { return Session; }
    const FAkUGCRpgLockstepSession& GetSession() const { return Session; }
    const TArray<FAkUGCRpgRoomEvent>& GetEvents() const { return Events; }
    void ClearEvents() { Events.Reset(); }
    int32 GetReleasedFrames() const { return ReleasedFrames; }
    bool HasDesync() const { return bDesync; }
    const FString& GetDesyncDetail() const { return DesyncDetail; }

private:
    struct FPeer
    {
        int32 ConnectionId = INDEX_NONE;
        FName Player;
        bool bDropped = false;
        int32 Timeouts = 0;
        /** Seconds this peer has owed us a command for the current frame. */
        double LagSeconds = 0.0;
    };
    FPeer* FindPeer(int32 ConnectionId);
    const FPeer* FindPeer(int32 ConnectionId) const;
    const FPeer* FindPeer(FName Player) const;
    FPeer* FindPeer(FName Player);
    void AddEvent(EAkUGCRpgRoomEventType Type, int32 ConnectionId, FName Player, int32 Frame, const FString& Detail);
    void Fail(FString* Error, const FString& Message) const;

    TArray<FName> Players;
    TSet<FName> Spectators;
    TArray<FPeer> Peers;
    FAkUGCRpgLockstepSession Session;
    /** Host checksums, pruned to the newest HostHashHistory entries. */
    TMap<int32, FString> HostHashes;
    TArray<FAkUGCRpgRoomEvent> Events;
    double PeerTimeoutSeconds = AkUGCRpgNetRoomLimits::DefaultPeerTimeoutSeconds;
    int32 MaxTimeoutsBeforeDrop = AkUGCRpgNetRoomLimits::DefaultMaxTimeoutsBeforeDrop;
    double AccumulatedSeconds = 0.0;
    int32 ReleasedFrames = 0;
    bool bConfigured = false;
    bool bClosed = false;
    bool bDesync = false;
    FString DesyncDetail;
};

/**
 * Peer-side room: buffers broadcasts, replays them in frame order and reports its checksum.
 *
 * Applying is strictly sequential: a missing frame means waiting, never skipping, because skipping would put the
 * peer on a different command list and the two states could never meet again.
 */
class AKUGCCORE_API FAkUGCRpgRoomClient
{
public:
    bool Configure(const TArray<FName>& PlayerIds, FName InLocalPlayer,
        int32 InFrameMilliseconds = AkUGCRpgNetLimits::DefaultFrameMilliseconds, FString* Error = nullptr);
    bool IsConfigured() const { return bConfigured; }
    FName GetLocalPlayer() const { return LocalPlayer; }

    /** The hash of the map this peer actually loaded; set it before the welcome arrives. */
    void SetMapHash(const FString& InMapHash) { LocalMapHash = InMapHash; }
    const FString& GetMapHash() const { return LocalMapHash; }
    /**
     * war3 refuses to start when two players run different versions of a map, because the command list would be
     * applied to different worlds and every frame would desync. This is that check, done before frame 0.
     */
    bool VerifyMapHash(const FString& HostMapHash, FString* Error = nullptr) const;
    /** Next frame to apply; frames below it are already part of this peer's history. */
    int32 GetFrame() const { return Session.GetFrame(); }
    const FString& GetLastHash() const { return Session.GetFrameHash(); }
    int32 GetAppliedFrames() const { return Session.GetAdvancedFrames(); }
    int32 GetBufferedFrames() const { return Buffered.Num(); }
    bool HasPendingGap() const;

    /** Buffers one broadcast. Duplicates, frames already applied and frames too far ahead are refused. */
    bool ReceiveFrame(const FAkUGCRpgRoomFrame& InFrame, FString* Error = nullptr);
    bool ReceiveFrameJson(const FString& Json, FString* Error = nullptr);
    /**
     * Applies every contiguous frame it holds, in order, and reports the checksum of each so the host can compare.
     * Stops at the first gap; whatever is left stays buffered.
     */
    bool ApplyReady(FAkUGCRpgRuntime& Runtime, TArray<FAkUGCRpgRoomApplyReport>& OutReports, FString* Error = nullptr);

    /**
     * Adopts a host state pack instead of replaying frames 0..N.
     *
     * The world is imported first and hashed *before* the clock moves: a pack that does not reproduce the host's hash on
     * this machine is a broken pack (or a different build), and taking it would only move the desync a few frames on.
     * Only frames after the adopted one stay buffered - everything below describes a history this peer never ran.
     */
    bool AdoptState(const FAkUGCRpgStatePack& Pack, FAkUGCRpgRuntime& Runtime, FString* Error = nullptr);

    FAkUGCRpgLockstepSession& GetSession() { return Session; }
    const FAkUGCRpgLockstepSession& GetSession() const { return Session; }

private:
    void Fail(FString* Error, const FString& Message) const;

    FAkUGCRpgLockstepSession Session;
    TMap<int32, FAkUGCRpgRoomFrame> Buffered;
    FName LocalPlayer;
    FString LocalMapHash;
    bool bConfigured = false;
};
