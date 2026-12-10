#pragma once

#include "CoreMinimal.h"

struct FAkUGCRpgDocument;
class FAkUGCRpgRuntime;

/**
 * Multiplayer limits, mirroring the war3 lobby: at most 24 slots, and a frame only runs when every slot has
 * spoken for it. Everything here is a hard bound so a hostile or lagging peer can never grow our memory.
 */
namespace AkUGCRpgNetLimits
{
    /** Wire marker: a command that does not carry it is not ours and is refused outright. */
    inline constexpr const TCHAR* CommandFormat = TEXT("akugc.rpg.netcmd");
    inline constexpr int32 CommandFormatVersion = 3;
    /** One order covers a selection, not a whole army: the same cap the selection itself uses. */
    inline constexpr int32 MaxUnitsPerCommand = 64;
    /** war3's lobby cap; the authored document has its own, smaller, player limit. */
    inline constexpr int32 MaxPlayers = 24;
    /** Frame length bounds. 20 fps is the slowest we accept, matching war3's default turn rate order. */
    inline constexpr int32 MinFrameMilliseconds = 10;
    inline constexpr int32 MaxFrameMilliseconds = 200;
    inline constexpr int32 DefaultFrameMilliseconds = 50;
    /** A peer may not run ahead of the crowd by more than this many frames. */
    inline constexpr int32 MaxFrameLag = 32;
    /** Total buffered commands across all frames; a peer that spams is disconnected by back pressure. */
    inline constexpr int32 MaxQueuedCommands = 512;
    inline constexpr int32 MaxCommandJsonBytes = 1024;
    /** One command per slot per frame, so a frame has at most this many commands. */
    inline constexpr int32 MaxCommandsPerFrame = MaxPlayers;
}

/**
 * One player intent for one frame.
 *
 * Lockstep means the command is the *only* thing that crosses the wire: every peer loads the same document and
 * replays the same ordered command list, so the simulation is reproduced rather than transmitted. Field meaning
 * follows the document's own Key/Target convention and depends on Type:
 *  - OrderMove:    Actor = unit to walk, Location = goal.
 *  - CastAbility:  Actor = caster, Key = ability id, Target = optional explicit target.
 *  - UseItem:      Actor = unit, Slot = inventory slot, Target = optional explicit target.
 *  - Interact:     Actor = source unit, Target = interactable entity.
 *  - DialogButton: Actor = the player slot clicking, Key = dialog id, Target = button id.
 *  - Attack:       Actor = attacker, Target = victim unit or destructible prop.
 *  - NoOp:         nothing to do this frame; a silent slot would stall the whole match, so idling is explicit.
 */
enum class EAkUGCRpgNetCommandType : uint8
{
    NoOp,
    OrderMove,
    CastAbility,
    UseItem,
    Interact,
    DialogButton,
    /** Appended after 1.0 shipped, so existing wire values keep meaning; an RPG without combat is not an RPG. */
    Attack
};

/** What one click on the world means: the war3 rule, written once so every mouse path agrees. */
struct AKUGCCORE_API FAkUGCRpgClickOrder
{
    /** Nothing but ground under the cursor. */
    static bool IsGroundCommand(EAkUGCRpgNetCommandType Type) { return Type == EAkUGCRpgNetCommandType::OrderMove; }
    /**
     * The order a click resolves to.
     *
     * `bTargetIsUnit` says a unit was hit, `bHostile` whether its definition is hostile, `bTargetIsProp` whether a
     * destructible doodad was hit. Anything that is not ground is Interact by default, which is what makes clicking a
     * quest giver work without a special case per object.
     */
    static EAkUGCRpgNetCommandType Resolve(bool bTargetIsUnit, bool bHostile, bool bTargetIsProp)
    {
        if (bTargetIsUnit || bTargetIsProp)
        {
            // Attack the things that fight back (or can be broken); everything else is somebody to talk to.
            return bHostile || bTargetIsProp ? EAkUGCRpgNetCommandType::Attack : EAkUGCRpgNetCommandType::Interact;
        }
        return EAkUGCRpgNetCommandType::OrderMove;
    }
};

struct AKUGCCORE_API FAkUGCRpgNetCommand
{
    /** Frame this intent belongs to; the session owns the ordering, so peers never negotiate it. */
    int32 Frame = 0;
    /** Authored player slot id that issued the intent. */
    FName Player;
    EAkUGCRpgNetCommandType Type = EAkUGCRpgNetCommandType::NoOp;
    /** Unit acting, or the player slot for DialogButton. */
    FName Actor;
    /** Ability id, dialog id, or None. */
    FName Key;
    /** Explicit target entity, button id, or None. */
    FName Target;
    FVector Location = FVector::ZeroVector;
    int32 Slot = 0;
    /** OrderMove only: fight anything hostile met on the way, instead of walking past it. */
    bool bAttackMove = false;
    /**
     * The rest of a multi-unit order: `Actor` is the first selected unit, these are the others.
     *
     * War3 sends one order for a whole selection, and so does this: an empty list is exactly the old single-unit
     * command, which keeps every existing path (and every recorded frame) meaning what it did.
     */
    TArray<FName> ExtraUnits;

    /** Everything this command applies to: the actor first, then the extras. */
    TArray<FName> AllUnits() const
    {
        TArray<FName> All;
        if (!Actor.IsNone()) { All.Add(Actor); }
        All.Append(ExtraUnits);
        return All;
    }
};

/**
 * Command wire format: one flat JSON object per command, small enough to send per frame.
 *
 * The codec is symmetric and canonical (a serialize/deserialize round trip is byte-identical), because peers
 * exchange these texts and any formatting difference would make two identical matches hash differently.
 */
struct AKUGCCORE_API FAkUGCRpgNetCommandCodec
{
    static FString TypeToString(EAkUGCRpgNetCommandType Type);
    static bool TypeFromString(const FString& Text, EAkUGCRpgNetCommandType& OutType);

    /** Rejects anything the session would have to guess about: unknown type, missing ids, non-finite location. */
    static bool Validate(const FAkUGCRpgNetCommand& Command, FString* Error = nullptr);
    /**
     * Snaps the command to the precision the wire format carries (1/100 units), in place.
     *
     * The codec is canonical, so a destination that travels gets rounded to two decimals. Applying the unrounded value
     * on the machine that authored the order and the rounded value everywhere else meant the same command produced two
     * slightly different steering goals - the divergence stayed under the hash's quantisation for ~80 frames and then
     * surfaced as a one-step position difference. The session canonicalises every command on submit so the local apply
     * is byte-identical to the peers'.
     */
    static void Canonicalize(FAkUGCRpgNetCommand& Command);
    static bool Serialize(const FAkUGCRpgNetCommand& Command, FString& OutJson, FString* Error = nullptr);
    static bool Deserialize(const FString& Json, FAkUGCRpgNetCommand& OutCommand, FString* Error = nullptr);
};

/**
 * Deterministic state checksum.
 *
 * Peers compare this after every frame instead of shipping state, which is what makes a desync a *detected*
 * event rather than a silent drift. Doubles are quantized (positions and resources to 1/100) and every map is
 * written in sorted order, so the hash depends on the simulation only, never on container layout or float noise.
 */
struct AKUGCCORE_API FAkUGCRpgStateHasher
{
    /** SHA-256 hex of the canonical text of the simulation state. */
    static FString Hash(const FAkUGCRpgRuntime& Runtime);
    /** The canonical text itself, for diagnosing a desync: diff two peers' texts to see what diverged. */
    static FString Describe(const FAkUGCRpgRuntime& Runtime);
};

/**
 * Lockstep session: the multiplayer clock.
 *
 * The session advances one fixed frame at a time and only when every configured slot has submitted exactly one
 * command for that frame. That single rule is what war3's netcode rests on: no peer ever sees a frame the others
 * have not also decided, so no state is authoritative and no rollback is needed.
 */
class AKUGCCORE_API FAkUGCRpgLockstepSession
{
public:
    /** Slots are the document's active player ids; order is the application order, so it must be identical
     *  on every peer. Reconfiguring clears all buffered commands and the desync state.
     */
    bool Configure(const TArray<FName>& PlayerIds,
        int32 InFrameMilliseconds = AkUGCRpgNetLimits::DefaultFrameMilliseconds, FString* Error = nullptr);
    bool IsConfigured() const { return Players.Num() > 0 && FrameMilliseconds > 0; }
    const TArray<FName>& GetPlayers() const { return Players; }
    int32 GetPlayerCount() const { return Players.Num(); }
    int32 GetFrameMilliseconds() const { return FrameMilliseconds; }
    double GetFrameSeconds() const { return FrameMilliseconds / 1000.0; }
    /** Next frame to run. Frames below it are history and their commands are refused. */
    int32 GetFrame() const { return Frame; }
    /** Checksum of the state after the last advanced frame; empty before the first frame. */
    const FString& GetFrameHash() const { return FrameHash; }
    int32 GetAdvancedFrames() const { return Frame; }

    /**
     * Moves the clock to the frame after an adopted state: `InFrame` is a frame that already ran somewhere else.
     *
     * Everything buffered is dropped (those frames describe a history this peer never applied) and any desync latch
     * is cleared, because adopting a state is how a peer that fell behind rejoins without replaying from frame 0.
     * The hash is stored as the anchor the next comparison is made against.
     */
    bool AdoptState(int32 InFrame, const FString& InHash, FString* Error = nullptr);

    bool HasCommand(int32 Frame, FName Player) const;
    /** Slots that still owe a command for this frame; empty means the frame is ready to run. */
    TArray<FName> WaitingFor(int32 Frame) const;
    /** Frames that already have every slot's command, oldest first; the session never buffers more than MaxFrameLag. */
    int32 CountReadyFrames() const;
    /** The complete command list of a ready frame, in slot order - exactly what a host broadcasts before advancing. */
    bool GetFrameCommands(int32 Frame, TArray<FAkUGCRpgNetCommand>& OutCommands, FString* Error = nullptr) const;
    int32 CountBufferedCommands() const;
    /** Commands demoted to NoOp because they were invalid; a healthy room keeps this at zero. */
    int32 GetRejectedCommands() const { return RejectedCommands; }
    const FString& GetLastRejectedReason() const { return LastRejectedReason; }

    /** Wire entry: parses and submits one peer's command. */
    bool Submit(const FString& CommandJson, FString* Error = nullptr);
    bool SubmitCommand(const FAkUGCRpgNetCommand& Command, FString* Error = nullptr);
    /** Convenience for the local player: stamps the next frame that slot still owes and submits it. */
    bool QueueLocal(FName Player, EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
        FVector Location, int32 Slot, FString* Error = nullptr);
    /** Submits NoOp for every frame this slot owes up to the current frontier, i.e. "I am here, nothing to do". */
    bool Idle(FName Player, FString* Error = nullptr);

    /**
     * Runs one frame: applies every slot's command in configured slot order, advances the simulation by exactly
     * one frame length, then recomputes the checksum. Returns false (and changes nothing) while a slot is missing.
     */
    /**
     * Runs the current frame. `OutApplied` (optional) receives the commands that actually ran - invalid ones already
     * demoted to NoOp - so a caller can broadcast exactly what was applied instead of the pre-demotion list.
     */
    bool Advance(FAkUGCRpgRuntime& Runtime, FString* Error = nullptr, TArray<FAkUGCRpgNetCommand>* OutApplied = nullptr);

    /**
     * Compares a peer's checksum for a frame with ours. The first mismatch latches a desync report and every later
     * frame is refused, because continuing would only make the two states drift further apart.
     */
    bool CompareRemoteHash(int32 RemoteFrame, const FString& RemoteHash, FString* Error = nullptr);
    bool HasDesync() const { return bDesync; }
    int32 GetDesyncFrame() const { return DesyncFrame; }
    const FString& GetDesyncDetail() const { return DesyncDetail; }

private:
    int32 SlotOf(FName Player) const;
    /** `-RpgDumpFrame=N` diagnostic: prints the canonical state after frame N on every peer. */
    static void DumpFrameForDiagnosis(int32 CompletedFrame, const TArray<FAkUGCRpgNetCommand>& Applied,
        const FAkUGCRpgRuntime& Runtime);
    /** Pre-flight for one command: ownership, live units and reference shape, without touching state. */
    /**
     * True when the order can run. `bOwnershipViolation` (optional) distinguishes "somebody tried to drive another
     * slot's unit" - which is an authority problem and must fail the frame - from "the owner's order cannot run right
     * now" (cooldown, out of range, no mana), which is dropped and the frame runs on.
     */
    bool Check(FAkUGCRpgRuntime& Runtime, const FAkUGCRpgNetCommand& Command, FString* Error,
        bool* bOwnershipViolation = nullptr) const;
    /** Applies one command; ownership and reference checks happened in Check, so this only mutates. */
    bool Apply(FAkUGCRpgRuntime& Runtime, const FAkUGCRpgNetCommand& Command, FString* Error) const;
    void Fail(FString* Error, const FString& Message) const;

    TArray<FName> Players;
    int32 FrameMilliseconds = AkUGCRpgNetLimits::DefaultFrameMilliseconds;
    int32 Frame = 0;
    FString FrameHash;
    /** Command per (frame, slot), so a duplicate submission is an error instead of a hidden second action. */
    TMap<int32, TArray<TOptional<FAkUGCRpgNetCommand>>> Pending;
    bool bDesync = false;
    int32 RejectedCommands = 0;
    FString LastRejectedReason;
    int32 DesyncFrame = INDEX_NONE;
    FString DesyncDetail;
};
