#include "Rpg/AkUGCRpgNetResend.h"

bool FAkUGCRpgFrameHistory::Add(const FAkUGCRpgRoomFrame& Frame, FString* Error)
{
    if (Frames.Num() > 0 && Frame.Frame <= Frames.Last().Frame)
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("frame %d is not newer than %d"), Frame.Frame, Frames.Last().Frame);
        }
        return false;
    }
    Frames.Add(Frame);
    while (Frames.Num() > AkUGCRpgResendLimits::HistoryFrames)
    {
        Frames.RemoveAt(0);
    }
    return true;
}

bool FAkUGCRpgFrameHistory::Find(int32 Frame, FAkUGCRpgRoomFrame& Out) const
{
    const FAkUGCRpgRoomFrame* Found = Frames.FindByPredicate([Frame](const FAkUGCRpgRoomFrame& Entry)
    {
        return Entry.Frame == Frame;
    });
    if (!Found)
    {
        return false;
    }
    Out = *Found;
    return true;
}

int32 FAkUGCRpgFrameHistory::Collect(int32 From, int32 To, TArray<FAkUGCRpgRoomFrame>& Out, int32 Max) const
{
    Out.Reset();
    if (To < From || Max <= 0)
    {
        return 0;
    }
    for (const FAkUGCRpgRoomFrame& Entry : Frames)
    {
        if (Entry.Frame < From || Entry.Frame > To)
        {
            continue;
        }
        Out.Add(Entry);
        if (Out.Num() >= Max)
        {
            break;
        }
    }
    return Out.Num();
}

void FAkUGCRpgFrameResendPolicy::Reset()
{
    bRequested = false;
    bAbandoned = false;
    RequestedFrame = INDEX_NONE;
    Attempts = 0;
    TotalRequests = 0;
    Recoveries = 0;
    FirstRequestSeconds = 0.0;
    LastRequestSeconds = 0.0;
    SecondsWaiting = 0.0;
}

bool FAkUGCRpgFrameResendPolicy::ShouldRequest(int32 ExpectedFrame, double NowSeconds, FString* Error)
{
    // A different hole is a different problem: the old counters belong to a frame we are no longer waiting for.
    if (bRequested && RequestedFrame != ExpectedFrame)
    {
        bRequested = false;
        bAbandoned = false;
        Attempts = 0;
        SecondsWaiting = 0.0;
    }
    if (!bRequested)
    {
        bRequested = true;
        RequestedFrame = ExpectedFrame;
        Attempts = 1;
        TotalRequests += 1;
        FirstRequestSeconds = NowSeconds;
        LastRequestSeconds = NowSeconds;
        SecondsWaiting = 0.0;
        return true;
    }
    SecondsWaiting = NowSeconds - FirstRequestSeconds;
    if (bAbandoned || Attempts >= AkUGCRpgResendLimits::MaxAttempts
        || SecondsWaiting >= AkUGCRpgResendLimits::MaxWaitSeconds)
    {
        if (!bAbandoned)
        {
            bAbandoned = true;
            if (Error)
            {
                *Error = FString::Printf(TEXT("gave up on frame %d after %d requests and %.2fs"),
                    ExpectedFrame, Attempts, SecondsWaiting);
            }
        }
        return false;
    }
    if (NowSeconds - LastRequestSeconds < AkUGCRpgResendLimits::RequestIntervalSeconds)
    {
        return false;
    }
    LastRequestSeconds = NowSeconds;
    Attempts += 1;
    TotalRequests += 1;
    return true;
}

void FAkUGCRpgFrameResendPolicy::NoteRecovered()
{
    if (bRequested)
    {
        ++Recoveries;
    }
    bRequested = false;
    bAbandoned = false;
    RequestedFrame = INDEX_NONE;
    Attempts = 0;
    SecondsWaiting = 0.0;
    FirstRequestSeconds = 0.0;
    LastRequestSeconds = 0.0;
}
