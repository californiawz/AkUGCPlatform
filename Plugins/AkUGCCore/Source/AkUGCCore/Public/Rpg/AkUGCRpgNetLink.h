#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgNetRoom.h"
#include "Rpg/AkUGCRpgReplay.h"

namespace AkUGCRpgLinkLimits
{
    /** A guest that has not applied a frame for this long is not "a bit behind", it is waiting for the host. */
    inline constexpr double WaitingSeconds = 1.0;
    /** How many recorded frames a rejoining guest may be fed. Longer matches need a state snapshot, not a replay. */
    inline constexpr int32 MaxRejoinFrames = 1800;
    /** A rejoin request the host never answers stops being "in progress" after this long. */
    inline constexpr double RejoinTimeoutSeconds = 5.0;
    /** Frames per rejoin chunk: 60 frames is three seconds of match, small enough to show progress on. */
    inline constexpr int32 ChunkFrames = 60;
}

/** What the guest's connection looks like to the player. */
enum class EAkUGCRpgLinkPhase : uint8
{
    /** No room. */
    Idle,
    /** Frames are arriving and being applied. */
    Live,
    /** Frames stopped and the hole was not recovered: the picture is frozen and the player is told so. */
    Waiting,
    /** The host ended this connection; only a fresh join can help. */
    Kicked,
    /** The player asked to come back and the host has not answered yet. */
    Rejoining
};

/**
 * The guest's own verdict on its connection.
 *
 * Everything here is a statement about what the *player* should be told, and it is deliberately pessimistic: a guest
 * returns to Live only when a frame actually applied, never because a timer expired or a request was sent. That is
 * the difference between "we are trying" and "it works", and it is the difference between an honest HUD hint and a
 * reassuring lie.
 */
class AKUGCCORE_API FAkUGCRpgClientLink
{
public:
    void Reset();
    /**
     * The room started from this machine's point of view. Silence counts from here on, so a guest that never
     * receives a single frame still ends up Waiting instead of looking healthy because it has nothing to compare.
     */
    void Begin(double NowSeconds);

    /** A frame was applied: whatever was wrong is over. */
    void NoteFrameApplied(double NowSeconds);
    /** The guest gave up waiting for a missing frame; `Reason` is what the player will read. */
    void NoteGapAbandoned(const FString& Reason, double NowSeconds);
    /** The host closed this connection (timeout, kick, desync). Terminal until Reset. */
    void NoteKicked(const FString& Reason);
    /** The player asked to rejoin: the HUD can now show progress instead of a dead end. */
    void NoteRejoinRequested(double NowSeconds);
    /** The host refused the rejoin (bad ticket, no seat, replay too long): the player is back to Kicked, told why. */
    void NoteRejoinFailed(const FString& Reason);
    /** Advances the wait clock; turns a stalled Live link into Waiting. */
    void Tick(double NowSeconds);

    EAkUGCRpgLinkPhase GetPhase() const { return Phase; }
    const FString& GetReason() const { return Reason; }
    /** Seconds since the last applied frame (or since the wait started, whichever says more). */
    double GetSecondsSinceFrame() const { return SecondsSinceFrame; }
    /** True when the HUD should show a connection hint of some kind. */
    bool ShouldShowHint() const
    {
        return Phase == EAkUGCRpgLinkPhase::Waiting || Phase == EAkUGCRpgLinkPhase::Kicked
            || Phase == EAkUGCRpgLinkPhase::Rejoining;
    }
    bool IsRejoining() const { return Phase == EAkUGCRpgLinkPhase::Rejoining; }
    /** Shows how far a rejoin has got; only meaningful while Rejoining. */
    void NoteRejoinProgress(int32 Applied, int32 Total);
    int32 GetRejoinAttempts() const { return RejoinAttempts; }
    int32 GetRejoinFailures() const { return RejoinFailures; }
    /** A kicked guest can only get back in by joining again; a waiting one is still connected. */
    bool NeedsRejoin() const { return Phase == EAkUGCRpgLinkPhase::Kicked; }
    int32 GetAbandonedGaps() const { return AbandonedGaps; }
    int32 GetKicks() const { return Kicks; }
    int32 GetRecoveries() const { return Recoveries; }
    double GetWaitingSince() const { return WaitingSince; }

private:
    EAkUGCRpgLinkPhase Phase = EAkUGCRpgLinkPhase::Idle;
    FString Reason;
    double SecondsSinceFrame = 0.0;
    double LastFrameSeconds = 0.0;
    double WaitingSince = 0.0;
    bool bHaveFrame = false;
    int32 AbandonedGaps = 0;
    int32 Kicks = 0;
    int32 Recoveries = 0;
    int32 RejoinAttempts = 0;
    int32 RejoinFailures = 0;
    double RejoinRequestedSeconds = 0.0;
    int32 RejoinFramesApplied = 0;
    int32 RejoinFramesTotal = 0;
};

/**
 * Feeding a rejoining guest the frames it missed.
 *
 * Deterministic lockstep makes late join possible without shipping state: replaying the recorded commands from
 * frame 0 reproduces the host's state exactly. The cost grows with match length, so this is bounded - a guest that
 * has been away longer than `MaxRejoinFrames` needs a state snapshot, and saying so is better than pretending.
 */
class AKUGCCORE_API FAkUGCRpgRejoinBuffer
{
public:
    void Reset();
    /** Adds one recorded frame; frames must be contiguous from the replay's start. */
    bool AddFrame(const FAkUGCRpgRoomFrame& Frame, FString* OutError = nullptr);
    /** Where the replay starts. A match always starts at frame 0 today; anything else is refused loudly. */
    void Begin(int32 StartFrame = 0);
    bool IsUsable() const { return !bRefused; }
    int32 Num() const { return Frames.Num(); }
    bool IsEmpty() const { return Frames.Num() == 0; }
    const TArray<FAkUGCRpgRoomFrame>& GetFrames() const { return Frames; }
    const FString& GetError() const { return Error; }
    /** Last frame in the buffer, INDEX_NONE when empty. */
    int32 GetLastFrame() const { return Frames.Num() > 0 ? Frames.Last().Frame : INDEX_NONE; }

private:
    TArray<FAkUGCRpgRoomFrame> Frames;
    FString Error;
    int32 ExpectedStart = 0;
    bool bRefused = false;
};

/**
 * Turns a recorded match into the replay a rejoining guest needs.
 *
 * The frames come from the recorder, not from the room: the room only keeps the last 64 frames for retransmission,
 * while the recorder has the whole match - which is exactly what a rejoin from frame 0 needs. `UpToFrame` is the
 * host's current frontier, so the guest stops where the host is and then continues live.
 */
AKUGCCORE_API bool AkUGCRpgBuildRejoinPlan(const FAkUGCRpgReplay& Recorded, int32 UpToFrame,
    FAkUGCRpgRejoinBuffer& OutPlan, FString* Error = nullptr);

/** One slice of a rejoin replay: a contiguous run of recorded frames. */
struct AKUGCCORE_API FAkUGCRpgRejoinChunk
{
    int32 FromFrame = 0;
    TArray<FAkUGCRpgRoomFrame> Frames;
};

/**
 * Splits a replay into chunks the host can send one at a time.
 *
 * A rejoin of a long match is a big payload; sending it in one RPC either fails or succeeds with no visible progress,
 * and neither is acceptable when the player is staring at a frozen screen. Chunking costs the host nothing (it is the
 * same frames), and it gives the guest something honest to show: "replayed 120/300 frames".
 */
AKUGCCORE_API TArray<FAkUGCRpgRejoinChunk> AkUGCRpgSplitRejoinChunks(const FAkUGCRpgRejoinBuffer& Plan,
    int32 FramesPerChunk = AkUGCRpgLinkLimits::ChunkFrames);

/**
 * Guest-side rejoin progress.
 *
 * It counts frames it actually applied, not chunks it was promised: the difference is exactly what a player needs to
 * know when something stalls halfway through.
 */
class AKUGCCORE_API FAkUGCRpgRejoinProgress
{
public:
    void Reset();
    void Begin(int32 InTotalFrames);
    /** One chunk of `Count` frames was applied; more than the total is a bug, not a rounding error. */
    bool NoteChunkApplied(int32 Count, FString* Error = nullptr);
    int32 GetApplied() const { return Applied; }
    int32 GetTotal() const { return Total; }
    int32 GetChunks() const { return Chunks; }
    bool IsComplete() const { return Total > 0 && Applied >= Total; }
    /** "已重放 4/6 帧（67%）" - what the HUD shows. */
    FString Describe() const;

private:
    int32 Applied = 0;
    int32 Total = 0;
    int32 Chunks = 0;
};
