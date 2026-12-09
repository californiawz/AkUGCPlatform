#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgNetRoom.h"

struct FAkUGCRpgDocument;
class FAkUGCRpgRuntime;

/**
 * Match archive: the whole match as an ordered command log, plus the identity of the map it ran on.
 *
 * This is war3's replay in the only form that survives a code change: no state is stored, only *what the players
 * said, frame by frame*. Playing it back re-runs the same command list through the same runtime, so a mismatch at
 * the end means either the map or the simulation changed - and that is a bug report, not a corrupt file. The format
 * is JSON text, matching every other artefact in this codebase, so a replay can be diffed and read by hand.
 */
namespace AkUGCRpgReplayLimits
{
    /** Wire marker; a JSON file without it is never loaded as a match. */
    inline constexpr const TCHAR* Format = TEXT("akugc.rpg.replay");
    inline constexpr int32 FormatVersion = 1;
    /** 20 minutes at 20 frames per second is 24000 frames; this is the hard stop, not the expected size. */
    inline constexpr int32 MaxFrames = 240000;
    inline constexpr int64 MaxReplayBytes = 48 * 1024 * 1024;
}

/** What a replay records about the match before the first frame. */
struct AKUGCCORE_API FAkUGCRpgReplayHeader
{
    /** Canonical document hash of the map the match ran on (see FAkUGCRpgPackageCodec::ComputeContentHash). */
    FString MapHash;
    /** Slot order, identical to the room's player order: it is the application order of every frame. */
    TArray<FName> Slots;
    int32 FrameMilliseconds = AkUGCRpgNetLimits::DefaultFrameMilliseconds;
    /** Number of frames stored, so a truncated file can be detected without counting first. */
    int32 FrameCount = 0;
    /** Host state hash after the last applied frame; the anchor a replay is verified against. */
    FString FinalHash;
};

/** One recorded match. */
struct AKUGCCORE_API FAkUGCRpgReplay
{
    FAkUGCRpgReplayHeader Header;
    TArray<FAkUGCRpgRoomFrame> Frames;

    /** Frames must be 0..N-1 with no gaps, and the header must be self-consistent. */
    bool Validate(FString* Error = nullptr) const;

    static bool Serialize(const FAkUGCRpgReplay& In, FString& OutJson, FString* Error = nullptr);
    static bool Deserialize(const FString& Json, FAkUGCRpgReplay& Out, FString* Error = nullptr);

    /** Saved/Rpg/Replays, next to the installed map packs. */
    static FString ReplayDirectory();
    /** Serializes, writes, then reads the file back and verifies it; a failed write leaves no half replay. */
    static bool SaveFile(const FAkUGCRpgReplay& In, const FString& Path, FString* Error = nullptr);
    static bool LoadFile(const FString& Path, FAkUGCRpgReplay& Out, FString* Error = nullptr);

    /**
     * Re-runs the match on the given document from frame 0 and reports the state hash of every frame.
     *
     * The document is loaded and started here, so a caller cannot accidentally replay onto a half-played world.
     * Refuses to run when the document's hash differs from the recorded MapHash: replaying a log onto a different
     * map would produce a wrong answer instead of an error.
     */
    bool Playback(const FAkUGCRpgDocument& Document, TArray<FString>& OutHashes, FString* Error = nullptr) const;

    /** Playback plus the end-of-match check: the last replayed frame must hash to Header.FinalHash. */
    bool VerifyPlayback(const FAkUGCRpgDocument& Document, FString* Error = nullptr) const;
};

/**
 * Host-side recorder: appends every frame the relay broadcasts.
 *
 * A recorder that refuses a frame is a recorder that failed to keep the log honest, so every append is validated
 * against the previous frame number and the header; the caller reports the error rather than writing a broken file.
 */
class AKUGCCORE_API FAkUGCRpgReplayRecorder
{
public:
    /** Starts a fresh log. Slots must be non-empty and match the room's player order. */
    bool Begin(const TArray<FName>& Slots, const FString& MapHash,
        int32 InFrameMilliseconds = AkUGCRpgNetLimits::DefaultFrameMilliseconds, FString* Error = nullptr);
    bool IsRecording() const { return bRecording; }
    int32 GetFrameCount() const { return Replay.Frames.Num(); }
    const FAkUGCRpgReplay& GetReplay() const { return Replay; }
    /** Drops the log without producing a replay; a match that never started is not worth archiving. */
    void Reset();

    /** Frames must arrive in order starting at 0; anything else means the relay and the recorder disagree. */
    bool Append(const FAkUGCRpgRoomFrame& Frame, FString* Error = nullptr);
    /** Appends every frame of one relay tick. */
    bool AppendAll(const TArray<FAkUGCRpgRoomFrame>& Frames, FString* Error = nullptr);

    /** Freezes the log with the host's final state hash and hands over the archive. */
    bool Finish(const FString& FinalHash, FAkUGCRpgReplay& Out, FString* Error = nullptr);

private:
    FAkUGCRpgReplay Replay;
    bool bRecording = false;
};
