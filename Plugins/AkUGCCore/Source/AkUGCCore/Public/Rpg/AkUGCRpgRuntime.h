#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNavigation.h"
#include "AkUGCRpgRuntime.generated.h"

UENUM(BlueprintType)
enum class EAkUGCRpgUnitOrder : uint8
{
    None,
    Move,
    Attack
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgBuffState
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName BuffId;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double Remaining = 0.0;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgGroundItem
{
    GENERATED_BODY()

    /** "<itemId>@<serial>"; '@' never appears in authored IDs. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName ItemId;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FVector Location = FVector::ZeroVector;
};

/** How two units stand to each other: decided by player slots first, then by the definition faction. */
UENUM(BlueprintType)
enum class EAkUGCRpgRelation : uint8
{
    Allied,
    Hostile,
    Neutral
};

/** Runtime view of one authored player slot; Team and bActive never change during a run. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgPlayerState
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 Team = 0;
    /** Closed slots take no part in play: their units fall back to the definition faction. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bActive = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double Handicap = 1.0;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgUnitState
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName UnitId;
    /** Owning player slot, or None when the definition faction decides the unit's side. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Owner;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FVector Location = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double CurrentHealth = 0.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double MaximumHealth = 0.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bAlive = false;
    /** Revive location and AI leash anchor: authored location, or the spawn point of a created unit. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FVector HomeLocation = FVector::ZeroVector;
    /** Created by CreateUnit; such units get "<unitId>#<serial>" IDs and are removed CorpseSeconds after death. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bSpawned = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    EAkUGCRpgUnitOrder Order = EAkUGCRpgUnitOrder::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName OrderTarget;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FVector OrderLocation = FVector::ZeroVector;
    /** Attack chosen by acquisition AI, not by an author/player order. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bAutoOrder = false;
    /** Move is an attack-move; on an auto attack it means "resume the move to OrderLocation afterwards". */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bAttackMove = false;
    /** Where an idle unit acquired its target; it gives up beyond the leash and walks back here. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FVector LeashAnchor = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double AttackCooldownRemaining = 0.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double DeathTime = 0.0;
    /** 1 for everything that does not level; heroes climb by earning experience from kills. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 Level = 1;
    /** Experience banked towards the next level; spent on the way in, so it always shows progress, not a total. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double Experience = 0.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double Mana = 0.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double MaximumMana = 0.0;
    /** Remaining game seconds per ability; absent or <= 0 means ready. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TMap<FName, double> AbilityCooldowns;
    /** At most MaxBuffsPerUnit; cleared on death. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgBuffState> Buffs;
    /** Carried items in slot order (at most the definition's InventorySlots); kept through death and revive. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FName> Items;
    /** Remaining A* waypoints (XY on the nav grid, Z at ground height); empty when the unit walks straight. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FVector> Path;
    /** Goal the current Path was planned for; a moved goal within one cell reuses the plan. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FVector PathGoal = FVector::ZeroVector;
    /** True when a plan was made for PathGoal, so an empty Path means "already there", not "replan every step". */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bPathPlanned = false;
    /**
     * The unit this one follows in a group march, or None.
     *
     * A queue is not a formation: when several units are sent to one point, each follows the one ahead of it so they
     * file through a gap instead of fighting for the same square. Cleared by any order that is not a group order.
     */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName FollowTarget;
};

/** Runtime state of one authored doodad; destruction is work-local, like unit health. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDoodadState
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Id;
    /** Remaining health; 0 for indestructible props and for destroyed ones. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 Health = 0;
    /** One-way: a destroyed prop never comes back within a run. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bDestroyed = false;
};

/** One variable's elements: a global array (in Snapshot.Arrays) or a local (in Snapshot.Scopes). */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgVariableValues
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<int32> Values;
};

/** One trigger call on the stack: the trigger that is running and its locals. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgScope
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName TriggerId;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgVariableValues> Locals;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgQuestProgress
{    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName QuestId;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    EAkUGCRpgQuestState State = EAkUGCRpgQuestState::Inactive;
    /** Aligned with the quest definition's Objectives; each value is clamped to that objective's Required. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<int32> Objectives;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDialogButtonState
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName ButtonId;
    /** Greying a button never removes it: the panel keeps its layout, clicks are just rejected. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bEnabled = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 Clicks = 0;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDialogState
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName DialogId;
    /** Only ShowDialog/HideDialog change this; clicking a button never hides the panel by itself. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bVisible = false;
    /** Aligned with the dialog definition's Buttons, in document order. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgDialogButtonState> Buttons;
};

/** One watched scalar in a debug step: a global variable, an array's first element, or a live local. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgWatchValue
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 Value = 0;
};

/** One traced action, recorded immediately before it runs, so Watch is the state the action sees. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDebugStep
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName TriggerId;
    /** Index into the trigger's Actions array. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 ActionIndex = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    EAkUGCRpgActionType ActionType = EAkUGCRpgActionType::Message;
    /** Trigger nesting depth: 0 for the fired trigger, +1 per RunTrigger/RunFunction. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 Depth = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgWatchValue> Watch;
};

/** One cue a PlaySound action raised. The runtime only queues it; the UE audio layer drains the queue each tick. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgSoundEvent
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Id;
    /** Entity that played the cue, or None for a cue with no source unit. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Source;
    /** Location captured when the cue was raised. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FVector Location = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double Volume = 1.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double Pitch = 1.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bLoop = false;
    /** False means the cue has no source unit, so the audio layer plays it as a 2D sound. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool b3D = false;
};

/** Things that happened in the simulation and are worth knowing about afterwards (spectating, replays, logs). */
UENUM(BlueprintType)
enum class EAkUGCRpgCombatEventType : uint8
{
    /** A unit started an ability. */
    AbilityCast,
    /** A unit died; `Source` is whoever dealt the blow. */
    Kill
};

/**
 * One thing that happened. Ordered by `Sequence`, which only ever grows, so a consumer can ask "what is new since I
 * last looked" without diffing snapshots.
 */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgCombatEvent
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    EAkUGCRpgCombatEventType Type = EAkUGCRpgCombatEventType::AbilityCast;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Source;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Target;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName Ability;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 Sequence = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double TimeSeconds = 0.0;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgSnapshot
{
    GENERATED_BODY()

    /** Work-local global variables; never persistent MMO/account state. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TMap<FName, int32> Variables;
    /** Elements of every declared array variable, in document order. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgVariableValues> Arrays;
    /** One entry per trigger call currently on the stack; empty whenever no trigger is running. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgScope> Scopes;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TMap<FName, int32> Inventory;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgUnitState> Units;
    /** Lobby slots copied from the document at Load; empty for documents without players. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgPlayerState> Players;
    /** Slot the local player drives (first active human), or None when the document has no players. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    FName LocalPlayer;
    /** Oldest to newest, retaining the last MaxMessages messages. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FString> Messages;
    /** Oldest to newest, retaining the last MaxSoundEvents cues; the audio layer drains what it has not played. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgSoundEvent> SoundEvents;
    /** Recent ability casts and kills, oldest first, bounded; consumers track `Sequence` to read only what is new. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgCombatEvent> CombatEvents;
    /** Only ever grows; the newest event's sequence, 0 before the first event. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 CombatEventSequence = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 ExecutedActions = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 KillCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    bool bStarted = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    double ElapsedGameSeconds = 0.0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 TimerFirings = 0;
    /** Initialised from document bEnabled, then changed by Enable/DisableTrigger actions. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TSet<FName> DisabledTriggers;
    /** Per document trigger; negative means not scheduled. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<double> TimerDueTimes;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 SpawnSerial = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgGroundItem> GroundItems;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    int32 GroundSerial = 0;
    /** One entry per document quest, in document order; progress is aligned with its objectives. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgQuestProgress> Quests;
    /** One entry per document doodad, in document order; destroyed props stop blocking and rendering. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgDoodadState> Doodads;
    /** One entry per document dialog, in document order; hidden until ShowDialog runs. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgDialogState> Dialogs;
    /** Oldest to newest, only filled while the trigger debugger is tracing; bounded by MaxDebugTraceSteps. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC|RPG")
    TArray<FAkUGCRpgDebugStep> DebugTrace;

    FRandomStream Random;
    TMap<FName, TSet<FName>> RegionMembership;
};

/** Single-threaded, pure native C++ ECA evaluator; no UObject/world/script/file/network access.
 * Every command is atomic, including health, messages, region membership, timers, random state and rewards.
 * Triggers run in document order and evaluate AND conditions against current command state.
 * Lethal Damage/KillUnit actions emit UnitKilled immediately and RunTrigger calls another trigger; both nest
 * up to MaxEventDepth and share the command's operation budget, which also bounds every loop.
 */
class AKUGCCORE_API FAkUGCRpgRuntime
{
public:
    /** Successful load resets this instance; invalid load preserves the old runtime. */
    bool Load(const FAkUGCRpgDocument& Document, FString* Error = nullptr);
    /** Only between Load and Start. Load resets the seed to a fixed default for reproducible tests. */
    bool SetRandomSeed(int32 Seed, FString* Error = nullptr);
    /**
     * The seed every peer must use for a given document.
     *
     * Lockstep only works when both machines roll the same numbers, and a wall-clock seed is the one value that can
     * never match across two processes. Deriving it from the document text means two peers that loaded the same map
     * start from the same random stream with nothing extra on the wire.
     */
    static int32 DocumentSeed(const FString& DocumentJson);
    /** Trigger debugger: records one FAkUGCRpgDebugStep per executed action into Snapshot.DebugTrace.
     * Off by default, so shipped play pays nothing; toggling never changes rule outcomes.
     */
    void SetDebugTraceEnabled(bool bEnabled) { bDebugTraceEnabled = bEnabled; }
    bool IsDebugTraceEnabled() const { return bDebugTraceEnabled; }
    /** Drops the recorded trace (leaving tracing on or off as configured). */
    void ClearDebugTrace();
    /** Title for one traced action, for debugger lists and the in-game overlay. */
    FString DescribeDebugStep(const FAkUGCRpgDebugStep& Step) const;
    /** Emits GameStart once; initial region membership does not emit RegionEnter. */
    bool Start(FString* Error = nullptr);
    /** Player clicked one button of a visible dialog: counts the click and emits DialogButtonClicked
     * (EventKey = button id, no triggering unit). Hidden dialogs and disabled buttons reject the click,
     * so the panel needs no runtime state of its own. Clicking never hides the dialog.
     */
    bool ClickDialogButton(FName DialogId, FName ButtonId, FString* Error = nullptr);
    /** Only live Friendly sources may Interact/RegionEnter. UnitKilled/GameStart are private.
     * Interact key must be a live registered target. RegionEnter also requires an actual
     * unconsumed authoritative outside-to-inside edge; Move normally consumes that edge.
     */
    bool Dispatch(EAkUGCRpgEventType Event, FName Key, FName SourceEntity, FString* Error = nullptr);
    /** Both source/target must be live. Any faction may damage any faction, including self.
     * Legal amount: finite 0..100000. No range, unit attack-damage or quest policy checks.
     * Death keeps the unit state and internally emits UnitKilled exactly once.
     */
    bool Damage(FName SourceEntity, FName TargetEntity, double Amount, FString* Error = nullptr);
    /** Chops/hits a destructible doodad (Health > 0). Lethal damage drops its yield, removes its blocking
     * and raises DoodadDestroyed with the attacker as the triggering unit (None for environment damage).
     */
    bool DamageDoodad(FName DoodadId, double Amount, FName SourceEntity = NAME_None, FString* Error = nullptr);
    /** Any live unit may move; only Friendly units emit region-enter events. */
    bool Move(FName EntityId, FVector Location, FString* Error = nullptr);
    /** Walks to Location over time instead of teleporting: sets a Move order and, when the document has
     * a nav grid, a waypoint path around blocking geometry. A blocked click walks as close as possible.
     */
    bool OrderMove(FName EntityId, FVector Location, FString* Error = nullptr, bool bAttackMove = false);
    /**
     * A group march: one destination, but the units are also linked in a queue (each follows the one ahead).
     *
     * This is what makes a squad file through a doorway instead of piling into it: the queue is part of the
     * simulation (and of the hash), not of whichever client sent the order.
     */
    bool OrderMoveGroup(const TArray<FName>& Units, FVector Location, FString* Error = nullptr,
        bool bAttackMove = false);
    /** Player/authority cast of an ability the caster owns. Target None picks automatically; an explicit target
     * must suit the ability (enemy/ally) and be within range. Fails without side effects when not castable.
     */
    bool CastAbility(FName Caster, FName Ability, FName Target, FString* Error = nullptr);
    /** Uses the carried item in Slot: casts its UseAbility (no ownership or mana needed; cooldown keyed by the
     * ability) and consumes Consumables. Fails without side effects when not usable.
     */
    bool UseItem(FName UnitId, int32 Slot, FName Target, FString* Error = nullptr);
    /** One swing of the attacker's own weapon: the policy every peer must reproduce when a player right-clicks.
     * The attacker must be live and off cooldown, the victim a hostile unit or a destructible prop in reach;
     * damage is EffectiveAttackDamage and the cooldown is Def->AttackCooldown, counted in game time (no wall
     * clock), so a replayed command list always lands the same hits.
     */
    bool Attack(FName Attacker, FName Victim, FString* Error = nullptr);
    /** Definition damage plus equipment and buff bonuses (never below 0); 0 for unknown units. */
    double EffectiveAttackDamage(FName UnitId) const;
    /** Atomic game-time advance. Timers fire at exact due times (document order on ties); units move/attack in
     * SimulationStep slices between them, so unit outcomes may differ slightly with chunking. No wall clock.
     */
    bool AdvanceTime(double DeltaSeconds, FString* Error = nullptr);
    const FAkUGCRpgDocument& GetDocument() const { return Document; }
    FAkUGCRpgSnapshot GetSnapshot() const { return Snapshot; }
    /**
     * Replaces the whole simulation state with `In` - the adoption path for a peer that never saw frame 0.
     *
     * A late spectator cannot always replay the match (the host would have to keep every command ever issued), so it
     * takes the host's state instead and carries on from there. The document must already be loaded and the state must
     * be a started world; everything the runtime derives from the state (the nav grid, which doodads no longer block)
     * is rebuilt here rather than trusted from the caller.
     */
    bool ImportState(const FAkUGCRpgSnapshot& In, FString* Error = nullptr);
    /** Audio layer drain: drops the cues it has already played. Cues are a snapshot ring, so the presentation
     * consumer calls this once per frame; dropping them never changes simulation state.
     */
    void DrainSoundEvents() { Snapshot.SoundEvents.Reset(); }
    /** Dialog body with {variable} placeholders resolved against current state; empty for unknown dialogs.
     * Presentation-only helper: it never changes state.
     */
    FString DialogMessage(FName DialogId) const;
    /** Player slot with this ID, or nullptr. */
    const FAkUGCRpgPlayerState* PlayerState(FName PlayerId) const;
    /** Slot the local player drives, or None for documents without player slots. */
    FName GetLocalPlayer() const { return Snapshot.LocalPlayer; }
    /** Owner of a live or dead unit; None for unknown units and unowned units. */
    FName GetUnitOwner(FName UnitId) const;
    /** Re-sides one unit (war3 "change ownership"): the owner must be an authored slot or None. */
    bool SetUnitOwner(FName UnitId, FName Owner, FString* Error = nullptr);
    /** True when A treats B as an enemy. Slots decide first; unowned units use their definition faction.
     * A closed slot (bActive false) behaves like an unowned unit, so disabled slots never ally anyone.
     */
    EAkUGCRpgRelation RelationBetween(const FAkUGCRpgUnitState& A, const FAkUGCRpgUnitState& B) const;
    /** True when A and B are on hostile terms; the usual guard for damage and targeting. */
    bool IsHostile(const FAkUGCRpgUnitState& A, const FAkUGCRpgUnitState& B) const
    {
        return RelationBetween(A, B) == EAkUGCRpgRelation::Hostile;
    }

private:
    /** Appends one traced action (bounded ring) when tracing is on; never fails and never changes outcomes. */
    void RecordDebugStep(FAkUGCRpgSnapshot& State, FName TriggerId, int32 ActionIndex,
        EAkUGCRpgActionType ActionType, int32 Depth) const;
    bool RequireStarted(FString* Error) const;
    /** Where a follower should walk: a point one body-gap behind its leader, or the leader itself when far behind. */
    FVector FollowPoint(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit,
        const FAkUGCRpgUnitState& Leader) const;
    /** Footprint a unit claims: its body radius, or the document default for a unit without a definition. */
    double RadiusOf(const FAkUGCRpgUnitState& Unit) const;
    /**
     * Nudges `Desired` out of every live neighbour it would overlap.
     *
     * Deterministic by construction: neighbours are visited in snapshot order and the correction is a pure function of
     * the two positions, so every peer computes the same nudge from the same frame.
     */
    FVector ResolveSeparation(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit,
        const FVector& Desired, double MaxNudge) const;
    /**
     * A destination this unit can actually stand on: `Desired` itself when it is free, otherwise the nearest free
     * point found by a deterministic ring search (fixed directions, fixed radii, so peers agree).
     */
    FVector FindFreeDestination(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit,
        const FVector& Desired) const;
    /**
     * Detour a marching unit around the bodies standing in its way.
     *
     * Purely geometric on purpose: the side is chosen by the cross product of "where I am going" against "where the
     * blocker is", so the choice only flips once the unit has actually walked past it (that is the hysteresis), and
     * nothing is stored between frames - every peer derives the same detour from the same snapshot.
     */
    FVector AvoidCrowd(const FAkUGCRpgSnapshot& State, const FAkUGCRpgUnitState& Unit, const FVector& SteerGoal) const;
    /** Awards experience to a living unit and levels it up as often as the banked total allows. Never fails. */

    void AwardExperience(FAkUGCRpgSnapshot& State, FName UnitId, double Amount) const;
    bool IsFriendly(const FAkUGCRpgUnitState& Unit) const;
    /** Depth 0 for commands; action-caused events run at Depth + 1. Triggering may be None. */
    bool Evaluate(FAkUGCRpgSnapshot& State, EAkUGCRpgEventType Event, FName Key, FName Triggering,
        int32& Budget, int32 Depth, FString* Error, FName OnlyTrigger = NAME_None) const;
    bool ExecuteTrigger(FAkUGCRpgSnapshot& State, const FAkUGCRpgTriggerDefinition& Trigger, FName Unit,
        int32& Budget, int32 Depth, bool bCheckConditions, FString* Error) const;
    /** Runs a Function trigger with freshly bound parameters: one new scope, no condition check, no return value. */
    bool ExecuteFunction(FAkUGCRpgSnapshot& State, const FAkUGCRpgTriggerDefinition& Trigger, const TArray<int32>& Arguments,
        FName Unit, int32& Budget, int32 Depth, FString* Error) const;
    /** Executes Actions[Begin, End) of one trigger; Unit is the current (triggering or picked) unit. */
    bool RunBlock(FAkUGCRpgSnapshot& State, const FAkUGCRpgTriggerDefinition& Trigger, const TArray<int32>& Match,
        int32 Begin, int32 End, FName Unit, int32& Budget, int32 Depth, FString* Error) const;
    bool Check(FAkUGCRpgSnapshot& State, const FAkUGCRpgCondition& Condition, FName Unit, bool& bPass, FString* Error) const;
    bool RunAction(FAkUGCRpgSnapshot& State, const FAkUGCRpgAction& Action, FName Triggering,
        int32& Budget, int32 Depth, FString* Error) const;
    bool Kill(FAkUGCRpgSnapshot& State, FName EntityId, int32& Budget, int32 EventDepth, FString* Error,
        FName Killer = NAME_None) const;
    /** Appends one observed event, trimming the oldest; `Sequence` is what consumers use to read only what is new. */
    void NoteCombatEvent(FAkUGCRpgSnapshot& State, EAkUGCRpgCombatEventType Type, FName Source, FName Target,
        FName Ability) const;
    /** Shared by Move and simulation: relocates a live unit and raises Friendly RegionEnter edges. */
    bool Relocate(FAkUGCRpgSnapshot& State, FName EntityId, FVector Location, int32& Budget, FString* Error) const;
    bool Simulate(FAkUGCRpgSnapshot& State, double DeltaSeconds, int32& Budget, FString* Error) const;
    const FAkUGCRpgUnitDefinition* Definition(FName UnitId) const;
    /** Reduces health and raises UnitKilled (at EventDepth) when lethal; dead targets are ignored. */
    bool DealDamage(FAkUGCRpgSnapshot& State, FName TargetId, double Amount, int32& Budget, int32 EventDepth,
        FString* Error, FName SourceId = NAME_None) const;
    void ApplyBuff(FAkUGCRpgSnapshot& State, FName UnitId, FName BuffId) const;
    /** bAI adds "worth casting" checks. Sets Reason (and returns true with bCast false) when not castable. */
    /** bFromItem skips the ownership and mana checks for item use. */
    bool TryCast(FAkUGCRpgSnapshot& State, FName CasterId, FName AbilityId, FName ExplicitTarget, bool bAI,
        bool& bCast, FString& Reason, int32& Budget, int32 Depth, FString* Error, bool bFromItem = false) const;
    const FAkUGCRpgItemDefinition* ItemDef(FName ItemId) const;
    /** Recomputes item-derived maxima, moving current health/mana by the same delta (clamped). */
    void RecomputeStats(FAkUGCRpgUnitState& Unit) const;
    /** Adds up to Count copies of a carried item while slots are free; returns how many were added. */
    int32 GiveCarried(FAkUGCRpgSnapshot& State, FName UnitId, FName ItemId, int32 Count) const;
    /** False only when the ground item cap is reached (the drop is skipped, not an error). */
    bool AddGroundItem(FAkUGCRpgSnapshot& State, FName ItemId, FVector Location) const;
    /** Friendly units collect nearby ground items; raises ItemPickedUp per item. */
    bool PickUp(FAkUGCRpgSnapshot& State, FName UnitId, int32& Budget, FString* Error) const;
    EAkUGCRpgFaction FactionOf(const FAkUGCRpgUnitState& Unit) const;
    /** Health/damage multiplier of the unit's owning active slot, 1.0 for unowned units. */
    double HandicapOf(const FAkUGCRpgUnitState& Unit) const;
    /** Effective slot of a unit: its owner when that slot exists and is active, else None. */
    FName ActiveOwnerOf(const FAkUGCRpgUnitState& Unit) const;
    double SpeedMultiplier(const FAkUGCRpgUnitState& Unit) const;
    double AttackBonus(const FAkUGCRpgUnitState& Unit) const;
    bool IsStunned(const FAkUGCRpgUnitState& Unit) const;
    bool Resolve(FAkUGCRpgSnapshot& State, const FAkUGCRpgExpression& Expression, int32 Literal, FName Triggering,
        int32& Out, FString* Error) const;
    bool ResolveOperand(FAkUGCRpgSnapshot& State, const FAkUGCRpgOperand& Operand, FName Triggering,
        int64& Out, FString* Error) const;
    /** Quest progress entry for a registered quest, or nullptr. */
    FAkUGCRpgQuestProgress* QuestState(FAkUGCRpgSnapshot& State, FName QuestId) const;
    const FAkUGCRpgQuestProgress* QuestState(const FAkUGCRpgSnapshot& State, FName QuestId) const;
    /** Adds Delta to one objective of an Active quest (clamped), then completes the quest when every objective is full. */
    bool AdvanceObjective(FAkUGCRpgSnapshot& State, FName ObjectiveId, int32 Delta, int32& Budget, int32 Depth,
        bool& bAdvanced, FString* Error) const;
    /** Counts a death toward every Active quest objective that targets this unit definition. */
    bool RecordKillForQuests(FAkUGCRpgSnapshot& State, FName UnitDefinitionId, int32& Budget, int32 Depth, FString* Error) const;
    /** Plans (or clears) the unit's waypoint list toward Goal using the nav grid. Runs on replan only. */
    void PlanPath(FAkUGCRpgUnitState& Unit, const FVector2D& Goal) const;
    /** Doodads destroyed so far; blocking checks skip them and the nav grid excludes them. */
    TSet<FName> BrokenDoodads(const FAkUGCRpgSnapshot& State) const;
    /** AkUGCRpgIsBlockedAt plus the runtime's destroyed-doodad state. */
    bool IsBlockedNow(const FAkUGCRpgSnapshot& State, FVector Location, FName* OutObstacle = nullptr) const;
    /** Drops the yield and raises DoodadDestroyed; shared by the action, the public command and actions. */
    bool BreakDoodad(FAkUGCRpgSnapshot& State, FName DoodadId, FName SourceEntity, int32& Budget, int32 EventDepth,
        FString* Error) const;
    /** Runtime state for a registered dialog, or nullptr. */
    FAkUGCRpgDialogState* DialogState(FAkUGCRpgSnapshot& State, FName DialogId) const;
    /** Applies damage to a doodad inside a command; returns false only on invalid references. */
    bool DealDoodadDamage(FAkUGCRpgSnapshot& State, FName DoodadId, double Amount, FName SourceEntity,
        int32& Budget, int32 EventDepth, FString* Error) const;

    FAkUGCRpgDocument Document;
    FAkUGCRpgSnapshot Snapshot;
    /** Walkability grid of the loaded document; only heightmap documents get one (see AkUGCRpgBuildNavGrid).
     * Mutable: breaking a blocking doodad opens cells, so const command paths refresh it in place.
     */
    mutable FAkUGCRpgNavGrid NavGrid;
    mutable bool bHasNavGrid = false;
    /** Debugger switch; mutable so const evaluation paths can trace without changing results. */
    mutable bool bDebugTraceEnabled = false;
    bool bLoaded = false;
};
