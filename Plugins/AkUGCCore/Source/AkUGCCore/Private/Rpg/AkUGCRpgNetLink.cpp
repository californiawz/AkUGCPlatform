#include "Rpg/AkUGCRpgNetLink.h"

void FAkUGCRpgClientLink::Reset()
{
    Phase = EAkUGCRpgLinkPhase::Idle;
    Reason.Reset();
    SecondsSinceFrame = 0.0;
    LastFrameSeconds = 0.0;
    WaitingSince = 0.0;
    bHaveFrame = false;
    AbandonedGaps = 0;
    Kicks = 0;
    Recoveries = 0;
    RejoinAttempts = 0;
    RejoinFailures = 0;
    RejoinRequestedSeconds = 0.0;
    RejoinFramesApplied = 0;
    RejoinFramesTotal = 0;
}

void FAkUGCRpgClientLink::Begin(double NowSeconds)
{
    Reset();
    Phase = EAkUGCRpgLinkPhase::Live;
    LastFrameSeconds = NowSeconds;
    SecondsSinceFrame = 0.0;
    bHaveFrame = true;
}

void FAkUGCRpgClientLink::NoteFrameApplied(double NowSeconds)
{
    LastFrameSeconds = NowSeconds;
    SecondsSinceFrame = 0.0;
    if (!bHaveFrame)
    {
        bHaveFrame = true;
        if (Phase == EAkUGCRpgLinkPhase::Idle)
        {
            Phase = EAkUGCRpgLinkPhase::Live;
        }
        return;
    }
    if (Phase == EAkUGCRpgLinkPhase::Waiting)
    {
        ++Recoveries;
    }
    // Only a frame can end a wait: "the request was sent" and "the timeout has not expired" are not evidence.
    if (Phase != EAkUGCRpgLinkPhase::Kicked)
    {
        Phase = EAkUGCRpgLinkPhase::Live;
        Reason.Reset();
    }
}

void FAkUGCRpgClientLink::NoteGapAbandoned(const FString& InReason, double NowSeconds)
{
    if (Phase == EAkUGCRpgLinkPhase::Kicked)
    {
        return;
    }
    ++AbandonedGaps;
    Phase = EAkUGCRpgLinkPhase::Waiting;
    Reason = InReason.IsEmpty() ? FString(TEXT("waiting for the host")) : InReason;
    WaitingSince = NowSeconds;
}

void FAkUGCRpgClientLink::NoteKicked(const FString& InReason)
{
    ++Kicks;
    Phase = EAkUGCRpgLinkPhase::Kicked;
    Reason = InReason.IsEmpty() ? FString(TEXT("the host closed this connection")) : InReason;
}

void FAkUGCRpgClientLink::NoteRejoinRequested(double NowSeconds)
{
    if (Phase != EAkUGCRpgLinkPhase::Kicked && Phase != EAkUGCRpgLinkPhase::Rejoining)
    {
        // Asking to rejoin only means something from a dead end; anywhere else it is a no-op, not a state change.
        return;
    }
    ++RejoinAttempts;
    Phase = EAkUGCRpgLinkPhase::Rejoining;
    Reason = FString::Printf(TEXT("正在重新加入…（第 %d 次）"), RejoinAttempts);
    RejoinRequestedSeconds = NowSeconds;
}

void FAkUGCRpgClientLink::NoteRejoinProgress(int32 Applied, int32 Total)
{
    RejoinFramesApplied = Applied;
    RejoinFramesTotal = Total;
    if (Phase == EAkUGCRpgLinkPhase::Rejoining && Total > 0)
    {
        Reason = FString::Printf(TEXT("正在重新加入… 已重放 %d/%d 帧"), Applied, Total);
    }
}

void FAkUGCRpgClientLink::NoteRejoinFailed(const FString& InReason)
{
    if (Phase != EAkUGCRpgLinkPhase::Rejoining)
    {
        return;
    }
    ++RejoinFailures;
    Phase = EAkUGCRpgLinkPhase::Kicked;
    Reason = InReason.IsEmpty() ? FString(TEXT("重连被拒绝")) : InReason;
}

void FAkUGCRpgClientLink::Tick(double NowSeconds)
{
    if (Phase == EAkUGCRpgLinkPhase::Rejoining)
    {
        // A request nobody answers is not progress: after the timeout the player is told it failed and can try again.
        if (NowSeconds - RejoinRequestedSeconds >= AkUGCRpgLinkLimits::RejoinTimeoutSeconds)
        {
            NoteRejoinFailed(FString::Printf(TEXT("重连超时（%.0f 秒无回应）"),
                AkUGCRpgLinkLimits::RejoinTimeoutSeconds));
        }
        return;
    }
    if (Phase == EAkUGCRpgLinkPhase::Idle || Phase == EAkUGCRpgLinkPhase::Kicked || !bHaveFrame)
    {
        return;
    }
    SecondsSinceFrame = FMath::Max(0.0, NowSeconds - LastFrameSeconds);
    if (Phase == EAkUGCRpgLinkPhase::Live && SecondsSinceFrame >= AkUGCRpgLinkLimits::WaitingSeconds)
    {
        // Silence alone is enough to stop claiming the link is healthy: the picture is frozen either way.
        Phase = EAkUGCRpgLinkPhase::Waiting;
        Reason = FString::Printf(TEXT("no frame for %.1fs"), SecondsSinceFrame);
        WaitingSince = NowSeconds;
    }
}

void FAkUGCRpgRejoinBuffer::Reset()
{
    Frames.Reset();
    Error.Reset();
    ExpectedStart = 0;
    bRefused = false;
}

void FAkUGCRpgRejoinBuffer::Begin(int32 StartFrame)
{
    Reset();
    ExpectedStart = StartFrame;
    if (StartFrame != 0)
    {
        // Replaying from a later frame would need the state at that frame, which this buffer does not carry.
        bRefused = true;
        Error = FString::Printf(TEXT("rejoin replay must start at frame 0 (asked for %d)"), StartFrame);
    }
}

bool FAkUGCRpgRejoinBuffer::AddFrame(const FAkUGCRpgRoomFrame& Frame, FString* OutError)
{
    if (bRefused)
    {
        if (OutError)
        {
            *OutError = Error;
        }
        return false;
    }
    const int32 Expected = Frames.Num() == 0 ? ExpectedStart : Frames.Last().Frame + 1;
    if (Frame.Frame != Expected)
    {
        Error = FString::Printf(TEXT("rejoin replay expected frame %d but got %d"), Expected, Frame.Frame);
        if (OutError)
        {
            *OutError = Error;
        }
        return false;
    }
    if (Frames.Num() >= AkUGCRpgLinkLimits::MaxRejoinFrames)
    {
        Error = FString::Printf(TEXT("rejoin replay is longer than %d frames"), AkUGCRpgLinkLimits::MaxRejoinFrames);
        if (OutError)
        {
            *OutError = Error;
        }
        return false;
    }
    Frames.Add(Frame);
    return true;
}

bool AkUGCRpgBuildRejoinPlan(const FAkUGCRpgReplay& Recorded, int32 UpToFrame, FAkUGCRpgRejoinBuffer& OutPlan,
    FString* Error)
{
    OutPlan.Begin(0);
    if (Recorded.Frames.Num() == 0)
    {
        if (Error)
        {
            *Error = TEXT("nothing has been recorded yet");
        }
        return false;
    }
    const int32 LastAvailable = Recorded.Frames.Last().Frame;
    const int32 Target = UpToFrame < 0 ? LastAvailable : FMath::Min(UpToFrame, LastAvailable);
    if (Target + 1 > AkUGCRpgLinkLimits::MaxRejoinFrames)
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("rejoin needs %d frames, the limit is %d (use a state snapshot)"),
                Target + 1, AkUGCRpgLinkLimits::MaxRejoinFrames);
        }
        return false;
    }
    for (const FAkUGCRpgRoomFrame& Frame : Recorded.Frames)
    {
        if (Frame.Frame > Target)
        {
            break;
        }
        if (!OutPlan.AddFrame(Frame, Error))
        {
            return false;
        }
    }
    return true;
}

TArray<FAkUGCRpgRejoinChunk> AkUGCRpgSplitRejoinChunks(const FAkUGCRpgRejoinBuffer& Plan, int32 FramesPerChunk)
{
    TArray<FAkUGCRpgRejoinChunk> Chunks;
    const int32 Size = FMath::Max(1, FramesPerChunk);
    const TArray<FAkUGCRpgRoomFrame>& Frames = Plan.GetFrames();
    for (int32 Index = 0; Index < Frames.Num(); Index += Size)
    {
        FAkUGCRpgRejoinChunk Chunk;
        Chunk.FromFrame = Frames[Index].Frame;
        const int32 Last = FMath::Min(Index + Size, Frames.Num());
        for (int32 Take = Index; Take < Last; ++Take)
        {
            Chunk.Frames.Add(Frames[Take]);
        }
        Chunks.Add(MoveTemp(Chunk));
    }
    return Chunks;
}

void FAkUGCRpgRejoinProgress::Reset()
{
    Applied = 0;
    Total = 0;
    Chunks = 0;
}

void FAkUGCRpgRejoinProgress::Begin(int32 InTotalFrames)
{
    Reset();
    Total = FMath::Max(0, InTotalFrames);
}

bool FAkUGCRpgRejoinProgress::NoteChunkApplied(int32 Count, FString* Error)
{
    if (Count <= 0)
    {
        if (Error)
        {
            *Error = TEXT("a rejoin chunk has to carry at least one frame");
        }
        return false;
    }
    if (Total > 0 && Applied + Count > Total)
    {
        if (Error)
        {
            // More frames than the host announced means the two sides disagree about the replay: refuse loudly.
            *Error = FString::Printf(TEXT("rejoin chunk would reach %d of %d frames"), Applied + Count, Total);
        }
        return false;
    }
    Applied += Count;
    ++Chunks;
    return true;
}

FString FAkUGCRpgRejoinProgress::Describe() const
{
    if (Total <= 0)
    {
        return FString(TEXT("正在重新加入…"));
    }
    const int32 Percent = FMath::Clamp(FMath::RoundToInt(100.0 * Applied / Total), 0, 100);
    return FString::Printf(TEXT("已重放 %d/%d 帧（%d%%）"), Applied, Total, Percent);
}
