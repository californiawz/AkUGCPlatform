#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgRuntime.h"

/**
 * Simulation state on the wire: one frame's whole world, shipped to a peer that cannot replay it.
 *
 * A spectator that joins late can either re-run every frame from 0 (correct but slow, and it needs the host to keep
 * the entire command history) or take the host's current state and carry on from there (what war3 calls "joining in
 * progress"). This is the second option: the payload is the runtime snapshot in a binary codec we own, base64 inside
 * the same JSON envelope every other artefact uses, so it can be logged, bounded and rejected like the rest.
 *
 * The codec is written by hand rather than through reflection on purpose: every field is listed once, in one place,
 * so adding a field to the simulation without shipping it here is a compile error in tests, not a silent desync.
 */
namespace AkUGCRpgStateLimits
{
    /** Wire marker; a JSON blob without it is never adopted. */
    inline constexpr const TCHAR* Format = TEXT("akugc.rpg.state");
    /** Bumped whenever the payload layout changes: an old pack must be refused, never misread. */
    inline constexpr int32 FormatVersion = 2;
    /** Base64 length budget: a map with hundreds of units still fits well inside 512 KB of state. */
    inline constexpr int64 MaxStateCharacters = 512 * 1024;
    /** A stream restore walks the RNG forward one draw at a time; a runaway count means a corrupt pack. */
    inline constexpr int32 MaxRandomRestoreDraws = 1 << 20;
}

/** One frame of simulation state plus the host's hash of it, which the adopter must reproduce exactly. */
struct AKUGCCORE_API FAkUGCRpgStatePack
{
    /** Frame this state is *after*: the adopter's next frame is Frame + 1. */
    int32 Frame = 0;
    /** Host's state hash after that frame; the adopter verifies its own hash against it before carrying on. */
    FString Hash;
    /** Binary snapshot payload (see FAkUGCRpgStateCodec). */
    TArray<uint8> State;

    bool IsValid(FString* Error = nullptr) const;

    static bool Serialize(const FAkUGCRpgStatePack& In, FString& OutJson, FString* Error = nullptr);
    static bool Deserialize(const FString& Json, FAkUGCRpgStatePack& Out, FString* Error = nullptr);
};

/** Binary codec for FAkUGCRpgSnapshot: the only complete image of the simulation that crosses a process. */
struct AKUGCCORE_API FAkUGCRpgStateCodec
{
    /** Frame-indexed stream: one function writes and reads, so the two can never disagree. */
    static void Stream(FArchive& Ar, FAkUGCRpgSnapshot& State);

    static bool Encode(const FAkUGCRpgSnapshot& Snapshot, TArray<uint8>& OutBytes, FString* Error = nullptr);
    static bool Decode(const TArray<uint8>& Bytes, FAkUGCRpgSnapshot& Out, FString* Error = nullptr);

    /**
     * Puts a freshly seeded stream back where the sender's was.
     *
     * FRandomStream exposes its initial seed and its current seed but no setter for the latter, so the honest way to
     * restore it is to walk it forward with the engine's own mutation until the seeds agree - no reimplementation of
     * the generator, and a hard cap so a corrupt pack fails instead of spinning.
     */
    static bool RestoreRandom(FRandomStream& Stream, int32 InitialSeed, int32 CurrentSeed, FString* Error = nullptr);
};
