#include "Rpg/AkUGCRpgNetFault.h"

void FAkUGCRpgNetFaultInjector::Configure(double InDropPercent, double InDelaySeconds, double InJitterSeconds,
    int32 Seed)
{
    DropPercent = FMath::Clamp(InDropPercent, 0.0, AkUGCRpgNetFaultLimits::MaxPercent);
    DelaySeconds = FMath::Clamp(InDelaySeconds, 0.0, AkUGCRpgNetFaultLimits::MaxDelaySeconds);
    Jitter = FMath::Clamp(InJitterSeconds, 0.0, AkUGCRpgNetFaultLimits::MaxJitterSeconds);
    Random.Initialize(Seed);
    bEnabled = DropPercent > 0.0 || DelaySeconds > 0.0 || Jitter > 0.0;
    Seen = 0;
    Dropped = 0;
    Held = 0;
    Delayed = 0;
    bStallArmed = false;
    bStallFired = false;
    StallEndSeconds = 0.0;
}

void FAkUGCRpgNetFaultInjector::Reset()
{
    Configure(0.0, 0.0, 0.0, 0);
}

void FAkUGCRpgNetFaultInjector::ArmStall(double NowSeconds, double DurationSeconds)
{
    const double Clamped = FMath::Clamp(DurationSeconds, 0.0, AkUGCRpgNetFaultLimits::MaxStallSeconds);
    if (Clamped <= 0.0)
    {
        return;
    }
    bEnabled = true;
    bStallArmed = true;
    bStallFired = false;
    StallEndSeconds = NowSeconds + Clamped;
}

FAkUGCRpgNetFaultResult FAkUGCRpgNetFaultInjector::Decide(double NowSeconds)
{
    FAkUGCRpgNetFaultResult Result;
    Result.DeliverAt = NowSeconds;
    if (!bEnabled)
    {
        return Result;
    }
    ++Seen;
    // A stall wins over everything: it is the "the stream stopped" scenario, and the frames it swallows would
    // otherwise be emitted one by one and hide it.
    if (bStallArmed)
    {
        if (NowSeconds < StallEndSeconds)
        {
            bStallFired = true;
            ++Held;
            Result.Decision = EAkUGCRpgNetFaultDecision::Hold;
            Result.DeliverAt = StallEndSeconds;
            return Result;
        }
        // The stall is over: frames flow again, and the backlog the caller kept is released by its own deadlines.
        bStallArmed = false;
    }
    if (DropPercent > 0.0 && Random.FRand() * 100.0 < DropPercent)
    {
        ++Dropped;
        Result.Decision = EAkUGCRpgNetFaultDecision::Drop;
        return Result;
    }
    double Extra = DelaySeconds;
    if (Jitter > 0.0)
    {
        // Symmetric jitter: a transport that is only ever late is a slow transport, not a jittery one.
        Extra += Random.FRandRange(-Jitter, Jitter);
    }
    Extra = FMath::Max(0.0, Extra);
    if (Extra > 0.0)
    {
        ++Delayed;
        Result.Decision = EAkUGCRpgNetFaultDecision::Hold;
        Result.DeliverAt = NowSeconds + Extra;
        return Result;
    }
    return Result;
}
