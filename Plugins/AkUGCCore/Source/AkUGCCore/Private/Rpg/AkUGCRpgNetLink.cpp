#include "Rpg/AkUGCRpgNetLink.h"

void FAkUGCRpgClientLink::SetPhase(EAkUGCRpgLinkPhase InPhase, const FString& InReason)
{
    const bool bChanged = Phase != InPhase || Reason != InReason;
    Phase = InPhase;
    Reason = InReason;
    if (!bChanged)
    {
        // Re-stating the same phase with the same reason is not a transition; recording it would let a slow reader
        // drown in duplicates instead of seeing the one kick that mattered.
        return;
    }
    FAkUGCRpgLinkTransition Transition;
    Transition.Phase = InPhase;
    Transition.Reason = InReason;
    Transition.Sequence = NextTransitionSequence++;
    Transition.TimeSeconds = ClockSeconds;
    Transitions.Add(MoveTemp(Transition));
    if (Transitions.Num() > AkUGCRpgLinkLimits::MaxTransitions)
    {
        Transitions.RemoveAt(0, Transitions.Num() - AkUGCRpgLinkLimits::MaxTransitions, EAllowShrinking::No);
    }
}

int32 FAkUGCRpgClientLink::CollectTransitions(int32 AfterSequence,
    TArray<FAkUGCRpgLinkTransition>& Out) const
{
    Out.Reset();
    for (const FAkUGCRpgLinkTransition& Transition : Transitions)
    {
        if (Transition.Sequence > AfterSequence)
        {
            Out.Add(Transition);
        }
    }
    return Out.Num();
}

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
    Transitions.Reset();
    NextTransitionSequence = 0;
    ClockSeconds = 0.0;
}

void FAkUGCRpgClientLink::Begin(double NowSeconds)
{
    Reset();
    ClockSeconds = NowSeconds;
    SetPhase(EAkUGCRpgLinkPhase::Live, FString());
    LastFrameSeconds = NowSeconds;
    SecondsSinceFrame = 0.0;
    bHaveFrame = true;
}

void FAkUGCRpgClientLink::NoteFrameApplied(double NowSeconds)
{
    LastFrameSeconds = NowSeconds;
    ClockSeconds = NowSeconds;
    SecondsSinceFrame = 0.0;
    if (!bHaveFrame)
    {
        bHaveFrame = true;
        if (Phase == EAkUGCRpgLinkPhase::Idle)
        {
            SetPhase(EAkUGCRpgLinkPhase::Live, FString());
        }
        return;
    }
    if (Phase == EAkUGCRpgLinkPhase::Waiting)
    {
        ++Recoveries;
    }
    // A spectator keeps applying frames, but that must not turn it back into a player: only Begin() does that.
    if (Phase == EAkUGCRpgLinkPhase::Spectating)
    {
        return;
    }
    // Only a frame can end a wait: "the request was sent" and "the timeout has not expired" are not evidence.
    if (Phase != EAkUGCRpgLinkPhase::Kicked)
    {
        SetPhase(EAkUGCRpgLinkPhase::Live, FString());
    }
}

void FAkUGCRpgClientLink::NoteGapAbandoned(const FString& InReason, double NowSeconds)
{
    if (Phase == EAkUGCRpgLinkPhase::Kicked)
    {
        return;
    }
    ++AbandonedGaps;
    ClockSeconds = NowSeconds;
    SetPhase(EAkUGCRpgLinkPhase::Waiting, InReason.IsEmpty() ? FString(TEXT("waiting for the host")) : InReason);
    WaitingSince = NowSeconds;
}

void FAkUGCRpgClientLink::NoteKicked(const FString& InReason)
{
    ++Kicks;
    SetPhase(EAkUGCRpgLinkPhase::Kicked,
        InReason.IsEmpty() ? FString(TEXT("the host closed this connection")) : InReason);
}

void FAkUGCRpgClientLink::NoteRejoinRequested(double NowSeconds)
{
    if (Phase != EAkUGCRpgLinkPhase::Kicked && Phase != EAkUGCRpgLinkPhase::Rejoining)
    {
        // Asking to rejoin only means something from a dead end; anywhere else it is a no-op, not a state change.
        return;
    }
    ++RejoinAttempts;
    ClockSeconds = NowSeconds;
    SetPhase(EAkUGCRpgLinkPhase::Rejoining, FString::Printf(TEXT("正在重新加入…（第 %d 次）"), RejoinAttempts));
    RejoinRequestedSeconds = NowSeconds;
}

void FAkUGCRpgClientLink::NoteDegradedToSpectator(const FString& InReason)
{
    SetPhase(EAkUGCRpgLinkPhase::Spectating,
        InReason.IsEmpty() ? FString(TEXT("观战中：重连未能完成")) : InReason);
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
    // The host is the authority on whether a rejoin worked, so its "it failed" always lands - with one exception:
    // a duplicate/stale failure arriving while frames are actually flowing again must not kill a live match.
    const bool bFramesFlowing = Phase == EAkUGCRpgLinkPhase::Live
        && SecondsSinceFrame < AkUGCRpgLinkLimits::WaitingSeconds;
    if (bFramesFlowing)
    {
        return;
    }
    ++RejoinFailures;
    SetPhase(EAkUGCRpgLinkPhase::Kicked, InReason.IsEmpty() ? FString(TEXT("重连被拒绝")) : InReason);
}

void FAkUGCRpgClientLink::Tick(double NowSeconds)
{
    ClockSeconds = NowSeconds;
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
        SetPhase(EAkUGCRpgLinkPhase::Waiting, FString::Printf(TEXT("no frame for %.1fs"), SecondsSinceFrame));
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

void FAkUGCRpgRejoinSender::Reset()
{
    Chunks.Reset();
    Acked = 0;
    InFlight = INDEX_NONE;
    TotalFrames = 0;
    AckedFrames = 0;
    Resends = 0;
    Attempts = 0;
    SentAtSeconds = 0.0;
    bFailed = false;
    bHasSent = false;
    FailReason.Reset();
}

void FAkUGCRpgRejoinSender::Begin(const TArray<FAkUGCRpgRejoinChunk>& InChunks, double NowSeconds)
{
    Reset();
    Chunks = InChunks;
    for (const FAkUGCRpgRejoinChunk& Chunk : Chunks)
    {
        TotalFrames += Chunk.Frames.Num();
    }
    if (Chunks.Num() > 0)
    {
        InFlight = 0;
        bHasSent = false;
        Attempts = 0;
        SentAtSeconds = NowSeconds;
    }
}

void FAkUGCRpgRejoinSender::ArmTimeout(double NowSeconds)
{
    SentAtSeconds = NowSeconds;
    Attempts = 0;
    bHasSent = false;
}

int32 FAkUGCRpgRejoinSender::TakeDueChunk(double NowSeconds)
{
    if (bFailed || Chunks.Num() == 0 || IsComplete())
    {
        return INDEX_NONE;
    }
    if (!bHasSent)
    {
        // A fresh chunk (the first one, or the one an ACK just promoted): hand it over immediately.
        bHasSent = true;
        ++Attempts;
        SentAtSeconds = NowSeconds;
        return InFlight;
    }
    if (NowSeconds - SentAtSeconds < AkUGCRpgLinkLimits::ChunkAckTimeoutSeconds)
    {
        return INDEX_NONE;
    }
    // Timed out: send the same chunk again, until the host decides the guest is never coming back.
    ++Attempts;
    ++Resends;
    SentAtSeconds = NowSeconds;
    if (Attempts > AkUGCRpgLinkLimits::MaxChunkResends)
    {
        bFailed = true;
        FailReason = FString::Printf(TEXT("chunk %d was not acknowledged after %d attempts"), InFlight, Attempts - 1);
        return INDEX_NONE;
    }
    return InFlight;
}

bool FAkUGCRpgRejoinSender::Ack(int32 Index, double NowSeconds, FString* Error)
{
    if (bFailed)
    {
        if (Error)
        {
            *Error = FailReason;
        }
        return false;
    }
    if (Index == INDEX_NONE)
    {
        if (Error)
        {
            *Error = TEXT("no chunk was acknowledged");
        }
        return false;
    }
    if (Index < Acked)
    {
        if (Error)
        {
            // A duplicate ACK is harmless but must not advance anything: the host would skip a chunk.
            *Error = FString::Printf(TEXT("chunk %d was already acknowledged (%d so far)"), Index, Acked);
        }
        return false;
    }
    if (Index >= Chunks.Num())
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("chunk %d does not exist (there are %d)"), Index, Chunks.Num());
        }
        return false;
    }
    if (Index != InFlight)
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("chunk %d was acknowledged but %d is in flight"), Index, InFlight);
        }
        return false;
    }
    AckedFrames += Chunks[Index].Frames.Num();
    ++Acked;
    if (Acked >= Chunks.Num())
    {
        InFlight = INDEX_NONE;
        ArmTimeout(NowSeconds);
        return true;
    }
    InFlight = Acked;
    ArmTimeout(NowSeconds);
    return true;
}

void FAkUGCRpgRejoinWindow::Reset()
{
    Chunks.Reset();
    Slots.Reset();
    Received.Reset();
    SackReports = 0;
    SkippedResends = 0;
    Acked = 0;
    TotalFrames = 0;
    AckedFrames = 0;
    Resends = 0;
    bFailed = false;
    bBackedOff = false;
    Srtt = 0.0;
    RttVar = 0.0;
    RttSamples = 0;
    WindowGrowths = 0;
    WindowShrinks = 0;
    FailReason.Reset();
}

double FAkUGCRpgRejoinWindow::GetRtoSeconds() const
{
    if (RttSamples == 0)
    {
        // No measurement yet: the fixed constant is the honest answer, and it is what the tests pin.
        return AkUGCRpgLinkLimits::ChunkAckTimeoutSeconds;
    }
    const double Rto = Srtt + 4.0 * RttVar;
    return FMath::Clamp(Rto, AkUGCRpgLinkLimits::RtoMinSeconds, AkUGCRpgLinkLimits::RtoMaxSeconds);
}

void FAkUGCRpgRejoinWindow::Begin(const TArray<FAkUGCRpgRejoinChunk>& InChunks, double NowSeconds, int32 InWindow,
    bool bInAdaptive)
{
    Reset();
    Chunks = InChunks;
    Window = FMath::Max(1, InWindow);
    bAdaptive = bInAdaptive;
    Slots.Init(FSlot(), Chunks.Num());
    Received.Init(false, Chunks.Num());
    for (const FAkUGCRpgRejoinChunk& Chunk : Chunks)
    {
        TotalFrames += Chunk.Frames.Num();
    }
}

int32 FAkUGCRpgRejoinWindow::GetInFlight() const
{
    int32 Count = 0;
    for (int32 Index = Acked; Index < FMath::Min(Chunks.Num(), Acked + Window); ++Index)
    {
        if (Slots[Index].bSent)
        {
            ++Count;
        }
    }
    return Count;
}

void FAkUGCRpgRejoinWindow::Fail(const FString& Reason)
{
    bFailed = true;
    FailReason = Reason;
}

void FAkUGCRpgRejoinWindow::TakeDueChunks(double NowSeconds, TArray<int32>& OutIndices)
{
    OutIndices.Reset();
    if (bFailed || Chunks.Num() == 0 || IsComplete())
    {
        return;
    }
    // Fill the window first: everything from the frontier up to frontier+window goes out at once.
    const int32 Limit = FMath::Min(Chunks.Num(), Acked + Window);
    for (int32 Index = Acked; Index < Limit; ++Index)
    {
        if (!Slots[Index].bSent && !(Received.IsValidIndex(Index) && Received[Index]))
        {
            Slots[Index].bSent = true;
            Slots[Index].SentAtSeconds = NowSeconds;
            Slots[Index].Attempts = 1;
            OutIndices.Add(Index);
        }
    }
    // Then look for a hole: only the lowest timed-out chunk is resent, not the whole window.
    for (int32 Index = Acked; Index < Limit; ++Index)
    {
        FSlot& Slot = Slots[Index];
        if (Received.IsValidIndex(Index) && Received[Index])
        {
            // The guest already holds this one: resending it would only waste a chunk of the window.
            if (Slot.bSent)
            {
                ++SkippedResends;
                Slot.bSent = false;
            }
            continue;
        }
        if (!Slot.bSent || NowSeconds - Slot.SentAtSeconds < GetRtoSeconds())
        {
            continue;
        }
        ++Slot.Attempts;
        ++Resends;
        Slot.SentAtSeconds = NowSeconds;
        if (bAdaptive)
        {
            // Multiplicative decrease: a timeout is the one signal that says "slow down".
            const int32 Halved = FMath::Max(AkUGCRpgLinkLimits::ChunkWindowMin, Window / 2);
            if (Halved < Window)
            {
                Window = Halved;
                ++WindowShrinks;
                bBackedOff = true;
            }
        }
        if (Slot.Attempts > AkUGCRpgLinkLimits::MaxChunkResends)
        {
            Fail(FString::Printf(TEXT("chunk %d was not acknowledged after %d attempts"), Index, Slot.Attempts - 1));
            return;
        }
        OutIndices.Add(Index);
        return;
    }
}

bool FAkUGCRpgRejoinWindow::Ack(int32 Index, double NowSeconds, FString* Error)
{
    if (bFailed)
    {
        if (Error)
        {
            *Error = FailReason;
        }
        return false;
    }
    if (Index == INDEX_NONE)
    {
        if (Error)
        {
            *Error = TEXT("no chunk was acknowledged");
        }
        return false;
    }
    if (Index < Acked)
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("chunk %d was already acknowledged (%d so far)"), Index, Acked);
        }
        return false;
    }
    if (Index >= Chunks.Num())
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("chunk %d does not exist (there are %d)"), Index, Chunks.Num());
        }
        return false;
    }
    if (Index >= Acked + Window)
    {
        if (Error)
        {
            // Outside the window means the guest is acknowledging a chunk that was never sent: a protocol bug.
            *Error = FString::Printf(TEXT("chunk %d is outside the window [%d..%d)"), Index, Acked, Acked + Window);
        }
        return false;
    }
    // Measure the round trip of the newest chunk this ACK confirms, and let the window grow if it was clean.
    if (bAdaptive && Index < Slots.Num() && Slots[Index].bSent)
    {
        const double Sample = FMath::Max(0.0, NowSeconds - Slots[Index].SentAtSeconds);
        if (RttSamples == 0)
        {
            Srtt = Sample;
            RttVar = Sample * 0.5;
        }
        else
        {
            RttVar = 0.75 * RttVar + 0.25 * FMath::Abs(Srtt - Sample);
            Srtt = 0.875 * Srtt + 0.125 * Sample;
        }
        ++RttSamples;
        const int32 Limit = FMath::Min(Chunks.Num(), AkUGCRpgLinkLimits::ChunkWindowMax);
        if (Window < Limit && Slots[Index].Attempts <= 1)
        {
            // Additive increase: one clean acknowledgement buys one more chunk in flight.
            ++Window;
            ++WindowGrowths;
            bBackedOff = false;
        }
    }
    // Cumulative: everything up to and including Index is confirmed.
    for (int32 Filled = Acked; Filled <= Index; ++Filled)
    {
        if (Received.IsValidIndex(Filled))
        {
            Received[Filled] = true;
        }
    }
    AdvanceFrontier();
    (void)NowSeconds;
    return true;
}

void FAkUGCRpgRejoinWindow::AdvanceFrontier()
{
    // The frontier is the only place frames are counted: whatever path marks a chunk received, the frontier moving
    // over it is what "confirmed" means. Counting in two places double-counted whenever a SACK filled a hole.
    while (Acked < Chunks.Num() && Received.IsValidIndex(Acked) && Received[Acked])
    {
        AckedFrames += Chunks[Acked].Frames.Num();
        Slots[Acked] = FSlot();
        ++Acked;
    }
}

bool FAkUGCRpgRejoinWindow::IsReceived(int32 Index) const
{
    return Received.IsValidIndex(Index) && Received[Index];
}

int32 FAkUGCRpgRejoinWindow::GetReceivedAbove() const
{
    int32 Count = 0;
    for (int32 Index = Acked; Index < Received.Num(); ++Index)
    {
        if (Received[Index])
        {
            ++Count;
        }
    }
    return Count;
}

bool FAkUGCRpgRejoinWindow::AckSelective(int32 Highest, uint32 Bitmap, double NowSeconds, FString* Error)
{
    if (bFailed)
    {
        if (Error)
        {
            *Error = FailReason;
        }
        return false;
    }
    if (Highest == INDEX_NONE || Highest < 0)
    {
        if (Error)
        {
            *Error = TEXT("no chunk was acknowledged");
        }
        return false;
    }
    if (Highest >= Chunks.Num())
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("chunk %d does not exist (there are %d)"), Highest, Chunks.Num());
        }
        return false;
    }
    if (Highest >= Acked + Window)
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("chunk %d is outside the window [%d..%d)"), Highest, Acked, Acked + Window);
        }
        return false;
    }
    ++SackReports;
    // Read the send state *before* marking anything received: the marking clears bSent, and an RTT sample needs the
    // moment the chunk actually left.
    const bool bHighestWasSent = Slots.IsValidIndex(Highest) && Slots[Highest].bSent;
    const double HighestSentAt = bHighestWasSent ? Slots[Highest].SentAtSeconds : 0.0;
    bool bNew = false;
    for (int32 Index = Acked; Index <= Highest; ++Index)
    {
        if (AkUGCRpgDecodeSack(Bitmap, Highest, Index) && Received.IsValidIndex(Index) && !Received[Index])
        {
            Received[Index] = true;
            bNew = true;
            if (Slots.IsValidIndex(Index) && Slots[Index].bSent)
            {
                // The guest has it: take it out of flight so it can never be picked for a resend.
                Slots[Index].bSent = false;
                ++SkippedResends;
            }
        }
    }
    // An RTT sample only makes sense for a chunk that was actually sent; otherwise there is nothing to measure.
    if (bAdaptive && bHighestWasSent)
    {
        const double Sample = FMath::Max(0.0, NowSeconds - HighestSentAt);
        if (RttSamples == 0)
        {
            Srtt = Sample;
            RttVar = Sample * 0.5;
        }
        else
        {
            RttVar = 0.75 * RttVar + 0.25 * FMath::Abs(Srtt - Sample);
            Srtt = 0.875 * Srtt + 0.125 * Sample;
        }
        ++RttSamples;
    }
    AdvanceFrontier();
    if (bNew && bAdaptive)
    {
        const int32 Limit = FMath::Min(Chunks.Num(), AkUGCRpgLinkLimits::ChunkWindowMax);
        if (Window < Limit)
        {
            ++Window;
            ++WindowGrowths;
            bBackedOff = false;
        }
    }
    return true;
}

uint32 AkUGCRpgEncodeSack(const TArray<bool>& Received, int32 Highest)
{
    uint32 Bitmap = 0;
    if (Highest < 0)
    {
        return Bitmap;
    }
    for (int32 Offset = 0; Offset < 32 && Offset <= Highest; ++Offset)
    {
        const int32 Index = Highest - Offset;
        if (Received.IsValidIndex(Index) && Received[Index])
        {
            Bitmap |= (1u << Offset);
        }
    }
    return Bitmap;
}

bool AkUGCRpgDecodeSack(uint32 Bitmap, int32 Highest, int32 Index)
{
    if (Highest < 0 || Index < 0 || Index > Highest)
    {
        return false;
    }
    const int32 Offset = Highest - Index;
    return Offset < 32 && (Bitmap & (1u << Offset)) != 0;
}

void FAkUGCRpgRejoinDropPattern::Configure(int32 InEvery, double InPercent, int32 InBudget, int32 InSeed)
{
    Every = FMath::Max(0, InEvery);
    Percent = FMath::Clamp(InPercent, 0.0, 100.0);
    Budget = FMath::Max(0, InBudget);
    Random.Initialize(InSeed);
    Sent = 0;
    Dropped = 0;
}

void FAkUGCRpgRejoinDropPattern::Reset()
{
    Configure(0, 0.0, 0, 20260146);
}

bool FAkUGCRpgRejoinDropPattern::ShouldDrop()
{
    ++Sent;
    if (!IsEnabled())
    {
        return false;
    }
    if (Budget > 0 && Dropped >= Budget)
    {
        // The budget is spent: from here on the transport is healthy, which is what lets a retry succeed.
        return false;
    }
    bool bDrop = false;
    if (Every > 0 && (Sent % Every) == 0)
    {
        bDrop = true;
    }
    else if (Percent > 0.0 && Random.FRand() * 100.0 < Percent)
    {
        bDrop = true;
    }
    if (bDrop)
    {
        ++Dropped;
    }
    return bDrop;
}
