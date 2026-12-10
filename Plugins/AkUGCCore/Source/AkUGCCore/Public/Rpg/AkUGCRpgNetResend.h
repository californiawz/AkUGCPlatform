#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgNetRoom.h"

namespace AkUGCRpgResendLimits
{
    /** How many broadcast frames the host keeps so it can answer a request without re-simulating anything. */
    /**
     * How many broadcast frames the host keeps for resends. It has to be at least the peer buffer cap plus one stall,
     * otherwise a peer that fell behind cannot be served the frames it is missing - it can only be told to go away.
     */
    inline constexpr int32 HistoryFrames = 256;
    /** One request may cover at most this many frames: a peer that asks for "everything" gets a bounded burst. */
    inline constexpr int32 MaxPerResend = 64;
    /** Minimum gap between two requests for the same hole, so a broken peer cannot spam the host. */
    inline constexpr double RequestIntervalSeconds = 0.1;
    /** After this many unanswered requests the hole is given up on instead of being retried forever. */
    inline constexpr int32 MaxAttempts = 8;
    /** ...or after this long, whichever comes first. */
    inline constexpr double MaxWaitSeconds = 2.0;
}

/**
 * The host's last N broadcast frames.
 *
 * Frame delivery has no acknowledgement, so the only way to answer "I never got frame 41" is to still have frame 41.
 * This is a small ring, not a log: War3's netcode never replays more than the last moment either, and a peer that is
 * further behind than the ring is better off being timed out than being fed a history it cannot catch up with.
 */
class AKUGCCORE_API FAkUGCRpgFrameHistory
{
public:
    void Reset() { Frames.Reset(); }
    /** Adds a broadcast frame; frames must be increasing, duplicates are ignored. */
    bool Add(const FAkUGCRpgRoomFrame& Frame, FString* Error = nullptr);
    bool Find(int32 Frame, FAkUGCRpgRoomFrame& Out) const;
    /**
     * Copies [From..To] that this ring still holds, oldest first, at most `Max` frames. Frames the ring no longer has
     * are skipped rather than refused, so a request that starts before the window still gets the useful tail.
     */
    int32 Collect(int32 From, int32 To, TArray<FAkUGCRpgRoomFrame>& Out, int32 Max = AkUGCRpgResendLimits::MaxPerResend) const;
    int32 Num() const { return Frames.Num(); }
    /** Lowest / highest frame still held; INDEX_NONE when empty. */
    int32 GetOldestFrame() const { return Frames.Num() > 0 ? Frames[0].Frame : INDEX_NONE; }
    int32 GetNewestFrame() const { return Frames.Num() > 0 ? Frames.Last().Frame : INDEX_NONE; }

private:
    TArray<FAkUGCRpgRoomFrame> Frames;
};

/**
 * Guest-side retransmission policy: how often to ask, and when to stop.
 *
 * Asking on every tick would turn a single lost frame into a flood; never asking turns it into a permanently stuck
 * room. The policy throttles requests for the same hole and gives up after a bounded wait, at which point the room
 * is in real trouble and says so instead of pretending the hole will close.
 */
class AKUGCCORE_API FAkUGCRpgFrameResendPolicy
{
public:
    void Reset();

    /**
     * True when the caller should send a request for `ExpectedFrame` now. Records the attempt as a side effect, so a
     * caller that ignores the answer does not get asked again anyway.
     */
    bool ShouldRequest(int32 ExpectedFrame, double NowSeconds, FString* Error = nullptr);
    /** The attempt was answered (the hole closed): counters clear and the next hole starts fresh. */
    void NoteRecovered();

    bool HasPendingRequest() const { return bRequested; }
    bool IsAbandoned() const { return bAbandoned; }
    int32 GetAttempts() const { return Attempts; }
    double GetSecondsWaiting() const { return SecondsWaiting; }
    int32 GetTotalRequests() const { return TotalRequests; }
    int32 GetRecoveries() const { return Recoveries; }
    /** Lowest frame the policy is currently asking for, INDEX_NONE when it is idle. */
    int32 GetRequestedFrame() const { return RequestedFrame; }

private:
    bool bRequested = false;
    bool bAbandoned = false;
    int32 RequestedFrame = INDEX_NONE;
    int32 Attempts = 0;
    int32 TotalRequests = 0;
    int32 Recoveries = 0;
    double FirstRequestSeconds = 0.0;
    double LastRequestSeconds = 0.0;
    double SecondsWaiting = 0.0;
};
