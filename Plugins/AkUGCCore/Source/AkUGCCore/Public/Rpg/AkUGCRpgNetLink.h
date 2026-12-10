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
    /** A chunk the guest has not acknowledged in this long is sent again. */
    inline constexpr double ChunkAckTimeoutSeconds = 1.0;
    /** After this many unanswered resends the host stops trying and tells the guest it failed. */
    inline constexpr int32 MaxChunkResends = 5;
    /** Chunks allowed in flight at once. A stop-and-wait rejoin costs one round trip per chunk. */
    inline constexpr int32 ChunkWindow = 4;
    /**
     * How many link transitions are kept. A reader (HUD, probe, test) samples on its own schedule, so a phase that
     * begins and ends between two samples must still be visible: the history is the evidence, not the sample.
     */
    inline constexpr int32 MaxTransitions = 32;
    /** Adaptive window bounds: grow one per clean ACK, halve on a timeout, never outside this range. */
    inline constexpr int32 ChunkWindowMin = 1;
    inline constexpr int32 ChunkWindowMax = 16;
    /** Retransmission timeout bounds: RTO = srtt + 4*rttvar, clamped here. */
    inline constexpr double RtoMinSeconds = 0.05;
    inline constexpr double RtoMaxSeconds = 2.0;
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
    Rejoining,
    /** The rejoin could not be completed: this machine watches the match but no longer drives anything. */
    Spectating
};

/** One phase change of the link, kept in order so a slow reader never misses one. */
struct AKUGCCORE_API FAkUGCRpgLinkTransition
{
    EAkUGCRpgLinkPhase Phase = EAkUGCRpgLinkPhase::Idle;
    FString Reason;
    /** Strictly increasing across the whole run; the consumer's cursor into the history. */
    int32 Sequence = 0;
    /** Clock at the time of the change (seconds since the match started, as the caller measured it). */
    double TimeSeconds = 0.0;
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
            || Phase == EAkUGCRpgLinkPhase::Rejoining || Phase == EAkUGCRpgLinkPhase::Spectating;
    }
    bool IsRejoining() const { return Phase == EAkUGCRpgLinkPhase::Rejoining; }
    /**
     * The rejoin could not be completed, so this machine becomes a spectator: it keeps applying the host's frames
     * (the picture stays alive) but it owns no seat and sends nothing. Sticky until a fresh `Begin` - frames
     * arriving must not quietly promote a spectator back into a player.
     */
    void NoteDegradedToSpectator(const FString& Reason);
    bool IsSpectating() const { return Phase == EAkUGCRpgLinkPhase::Spectating; }
    /** Shows how far a rejoin has got; only meaningful while Rejoining. */
    void NoteRejoinProgress(int32 Applied, int32 Total);
    int32 GetRejoinAttempts() const { return RejoinAttempts; }
    int32 GetRejoinFailures() const { return RejoinFailures; }
    /** A kicked guest can only get back in by joining again; a waiting one is still connected. */
    bool NeedsRejoin() const { return Phase == EAkUGCRpgLinkPhase::Kicked; }
    /**
     * Every transition newer than `AfterSequence`, oldest first, and how many were appended.
     *
     * This exists because phases are transitions, not samples: a guest that is kicked and retries within one tick used
     * to look like it went straight from Live to Rejoining, and the kick - the thing the player actually needs to see -
     * was invisible to anything that only read GetPhase() once per tick.
     */
    int32 CollectTransitions(int32 AfterSequence, TArray<FAkUGCRpgLinkTransition>& Out) const;
    /** Sequence of the newest transition, or -1 when nothing has happened yet. */
    int32 GetTransitionSequence() const { return NextTransitionSequence - 1; }
    /** The full retained history, oldest first. */
    const TArray<FAkUGCRpgLinkTransition>& GetTransitions() const { return Transitions; }

    int32 GetAbandonedGaps() const { return AbandonedGaps; }
    int32 GetKicks() const { return Kicks; }
    int32 GetRecoveries() const { return Recoveries; }
    double GetWaitingSince() const { return WaitingSince; }

private:
    /** The only place Phase changes: records the transition before the new value is visible to readers. */
    void SetPhase(EAkUGCRpgLinkPhase InPhase, const FString& InReason);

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
    /** Retained transition history (bounded ring) and the clock the last call reported. */
    TArray<FAkUGCRpgLinkTransition> Transitions;
    int32 NextTransitionSequence = 0;
    double ClockSeconds = 0.0;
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

/**
 * Host-side flow control for a chunked rejoin: one chunk in flight, next one only after the guest says it landed.
 *
 * Sending every chunk at once is what makes "progress" a lie - the host would have handed the whole replay to the RPC
 * queue and learned nothing about whether any of it arrived. This sender keeps exactly one chunk in flight, resends
 * it on a timeout, and gives up (loudly) after a bounded number of tries.
 */
class AKUGCCORE_API FAkUGCRpgRejoinSender
{
public:
    void Begin(const TArray<FAkUGCRpgRejoinChunk>& InChunks, double NowSeconds);
    void Reset();
    int32 GetChunks() const { return Chunks.Num(); }
    int32 GetAcked() const { return Acked; }
    int32 GetInFlight() const { return InFlight; }
    int32 GetTotalFrames() const { return TotalFrames; }
    int32 GetAckedFrames() const { return AckedFrames; }
    int32 GetResends() const { return Resends; }
    bool IsComplete() const { return Chunks.Num() > 0 && Acked >= Chunks.Num(); }
    bool IsFailed() const { return bFailed; }
    const FString& GetFailReason() const { return FailReason; }
    /** The chunk to send right now: the first one on begin, the next one after an ACK, or the same one on a resend. */
    int32 TakeDueChunk(double NowSeconds);
    /** The guest applied chunk `Index`. Stale or unknown acknowledgements are refused, not folded in. */
    bool Ack(int32 Index, double NowSeconds, FString* Error = nullptr);

private:
    void ArmTimeout(double NowSeconds);
    TArray<FAkUGCRpgRejoinChunk> Chunks;
    int32 Acked = 0;
    int32 InFlight = INDEX_NONE;
    int32 TotalFrames = 0;
    int32 AckedFrames = 0;
    int32 Resends = 0;
    int32 Attempts = 0;
    double SentAtSeconds = 0.0;
    /** False means "the chunk in flight has not been handed to the wire yet", which is the state after an ACK. */
    bool bHasSent = false;
    bool bFailed = false;
    FString FailReason;
};

/**
 * Sliding-window rejoin sender: several chunks in flight, cumulative ACKs, and only the hole is resent.
 *
 * Stop-and-wait costs one round trip per chunk, which on a 30-chunk replay is half a minute of waiting for nothing.
 * A window fixes that, and cumulative acknowledgement keeps the bookkeeping honest: "chunk k is applied" also means
 * "everything before k is applied", so the sender only has to track the frontier and the send time of each chunk
 * still in flight. When one chunk goes missing, exactly that chunk is resent - the ones behind it were not lost.
 */
class AKUGCCORE_API FAkUGCRpgRejoinWindow
{
public:
    void Begin(const TArray<FAkUGCRpgRejoinChunk>& InChunks, double NowSeconds,
        int32 InWindow = AkUGCRpgLinkLimits::ChunkWindow, bool bInAdaptive = false);
    /**
     * Adaptive mode: the retransmission timeout follows the measured round trip (srtt + 4*rttvar) instead of the
     * fixed constant, the window grows by one per clean acknowledgement (additive increase) and halves when a chunk
     * times out (multiplicative decrease). It is off by default so a caller that wants predictable pacing - and the
     * tests that pin it - keeps exact control.
     */
    void SetAdaptive(bool bEnabled) { bAdaptive = bEnabled; }
    bool IsAdaptive() const { return bAdaptive; }
    double GetSrtt() const { return Srtt; }
    double GetRttVar() const { return RttVar; }
    /** srtt + 4*rttvar, clamped to [RtoMinSeconds, RtoMaxSeconds]; the fixed constant until a sample exists. */
    double GetRtoSeconds() const;
    int32 GetRttSamples() const { return RttSamples; }
    int32 GetWindowGrowths() const { return WindowGrowths; }
    int32 GetWindowShrinks() const { return WindowShrinks; }
    /** True when the last window change was a shrink (used by the acceptance run to see the backoff). */
    bool WasBackedOff() const { return bBackedOff; }
    void Reset();

    int32 GetChunks() const { return Chunks.Num(); }
    int32 GetWindow() const { return Window; }
    /** How many chunks the guest has confirmed, oldest first: ACK(k) moves this to k+1. */
    int32 GetAcked() const { return Acked; }
    int32 GetAckedFrames() const { return AckedFrames; }
    int32 GetTotalFrames() const { return TotalFrames; }
    int32 GetInFlight() const;
    int32 GetResends() const { return Resends; }
    bool IsComplete() const { return Chunks.Num() > 0 && Acked >= Chunks.Num(); }
    bool IsFailed() const { return bFailed; }
    const FString& GetFailReason() const { return FailReason; }

    /**
     * Chunks to send right now: empty window slots first (in order), then any single chunk that timed out.
     * Returns them in send order so the caller just walks the list.
     */
    void TakeDueChunks(double NowSeconds, TArray<int32>& OutIndices);
    /** The guest applied `Index` (cumulative: everything up to it is applied too). */
    bool Ack(int32 Index, double NowSeconds, FString* Error = nullptr);
    /**
     * Selective acknowledgement: `Highest` is the highest chunk the guest holds, and bit i of `Bitmap` means
     * (Highest - i) is held too. This is what lets the host skip the blocks it does not need to resend: with a plain
     * cumulative ACK, one lost chunk hides every chunk behind it, so the host either waits or resends them all.
     */
    bool AckSelective(int32 Highest, uint32 Bitmap, double NowSeconds, FString* Error = nullptr);
    /** Has the guest confirmed holding this chunk (by any means)? */
    bool IsReceived(int32 Index) const;
    int32 GetReceivedAbove() const;
    int32 GetSackReports() const { return SackReports; }
    /** Chunks the host deliberately did not resend because the guest already had them. */
    int32 GetSkippedResends() const { return SkippedResends; }

private:
    struct FSlot
    {
        bool bSent = false;
        double SentAtSeconds = 0.0;
        int32 Attempts = 0;
    };
    void Fail(const FString& Reason);
    /** Moves `Acked` over every chunk the guest already holds, oldest first. */
    void AdvanceFrontier();
    TArray<FAkUGCRpgRejoinChunk> Chunks;
    TArray<FSlot> Slots;
    /** Received-but-not-yet-contiguous chunks: the hole is at `Acked`, everything before it is confirmed. */
    TArray<bool> Received;
    int32 SackReports = 0;
    int32 SkippedResends = 0;
    int32 Window = AkUGCRpgLinkLimits::ChunkWindow;
    int32 Acked = 0;
    int32 TotalFrames = 0;
    int32 AckedFrames = 0;
    int32 Resends = 0;
    bool bFailed = false;
    bool bAdaptive = false;
    bool bBackedOff = false;
    double Srtt = 0.0;
    double RttVar = 0.0;
    int32 RttSamples = 0;
    int32 WindowGrowths = 0;
    int32 WindowShrinks = 0;
    FString FailReason;
};

/** Bitmap helpers for a selective acknowledgement of at most 32 chunks behind `Highest`. */
AKUGCCORE_API uint32 AkUGCRpgEncodeSack(const TArray<bool>& Received, int32 Highest);
AKUGCCORE_API bool AkUGCRpgDecodeSack(uint32 Bitmap, int32 Highest, int32 Index);

/**
 * When to lose a rejoin chunk on purpose.
 *
 * A single deliberate loss proves the hole can be closed; a *pattern* of losses is what exercises the resend limit,
 * the failure report and the retry. The budget is part of the pattern on purpose: it is spent by the first attempt
 * and not refilled by the retry, which is the only way "it failed, then pressing R worked" can be deterministic.
 */
class AKUGCCORE_API FAkUGCRpgRejoinDropPattern
{
public:
    /** `Every` = drop every Nth transmission (0 disables), `Percent` = random share, `Budget` = total drops (0 = no limit). */
    void Configure(int32 InEvery, double InPercent, int32 InBudget, int32 InSeed = 20260146);
    void Reset();
    /** True when counters exist at all (a pattern was configured). */
    bool IsEnabled() const { return Every > 0 || Percent > 0.0; }
    /** One transmission is about to happen; the answer says whether it is thrown away. Counters advance either way. */
    bool ShouldDrop();
    int32 GetSent() const { return Sent; }
    int32 GetDropped() const { return Dropped; }
    int32 GetBudget() const { return Budget; }
    bool IsExhausted() const { return Budget > 0 && Dropped >= Budget; }

private:
    int32 Every = 0;
    double Percent = 0.0;
    int32 Budget = 0;
    FRandomStream Random;
    int32 Sent = 0;
    int32 Dropped = 0;
};
