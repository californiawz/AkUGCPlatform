#pragma once

#include "CoreMinimal.h"
#include "AkUGCRpgDocument.generated.h"

/** Independent RPG schema; deliberately unrelated to the existing TD document version. */
namespace AkUGCRpgLimits
{
    inline constexpr int64 MaxJsonBytes = 1024 * 1024;
    inline constexpr int32 MaxUnits = 32;
    inline constexpr int32 MaxItems = 64;
    inline constexpr int32 MaxEntities = 256;
    inline constexpr int32 MaxRegions = 32;
    inline constexpr int32 MaxVariables = 128;
    inline constexpr int32 MaxTriggers = 128;
    inline constexpr int32 MaxConditionsPerTrigger = 16;
    inline constexpr int32 MaxActionsPerTrigger = 32;
    inline constexpr int32 MaxTotalOperations = 4096;
    inline constexpr int32 MaxEventOperations = 4096;
    inline constexpr int32 MaxIdLength = 64;
    inline constexpr int32 MaxDisplayNameLength = 128;
    inline constexpr int32 MaxTextLength = 1024;
    inline constexpr int32 MaxMessages = 64;
    inline constexpr double MaxCoordinate = 100000000.0;
    inline constexpr double MaxDamage = 100000.0;
    /**
     * Scalar variable the HUD shows as the player's money.
     *
     * A convention rather than a rule: the runtime has no notion of currency, and a map that names its counter
     * `gold` gets it on the HUD for free while every other map simply shows nothing.
     */
    inline constexpr const TCHAR* CurrencyVariable = TEXT("gold");
    /** Default unit footprint used by formations; a document only states a body radius when it differs. */
    inline constexpr double DefaultBodyRadius = 40.0;
    inline constexpr double MaxBodyRadius = 200.0;
    /** Level cap: high enough for any map, low enough that a runaway document cannot make the curve unreadable. */
    inline constexpr int32 MaxHeroLevel = 99;
    inline constexpr int32 MaxTimerFiringsPerAdvance = 64;
    inline constexpr double MinTimerPeriod = 0.05;
    inline constexpr double MaxTimerPeriod = 3600.0;
    /** Action-caused UnitKilled events may nest; all nested events share one operation budget. */
    inline constexpr int32 MaxEventDepth = 8;
    inline constexpr int32 MaxRandomRange = 1000000;
    /** Nesting of If/Repeat/ForEach blocks inside one trigger. */
    inline constexpr int32 MaxBlockDepth = 8;
    inline constexpr int32 MaxRepeatCount = 1000;
    /** Document entities plus runtime-created units. */
    inline constexpr int32 MaxRuntimeUnits = 512;
    inline constexpr int32 MaxSpawnPerAction = 16;
    /** Dead runtime-created units are removed after this many game seconds; document units stay revivable. */
    inline constexpr double CorpseSeconds = 8.0;
    /** Trigger debugger: per-action trace entries kept while tracing, plus watched values per entry. */
    inline constexpr int32 MaxDebugTraceSteps = 64;
    inline constexpr int32 MaxDebugWatchValues = 16;
    /** Unit movement/attack simulation step in game seconds. */
    inline constexpr double SimulationStep = 0.1;
    inline constexpr double DefaultMoveSpeed = 300.0;
    inline constexpr double MaxMoveSpeed = 2000.0;
    inline constexpr double DefaultAttackCooldown = 1.0;
    inline constexpr double MaxAcquireRange = 5000.0;
    inline constexpr int32 MaxAbilities = 64;
    inline constexpr int32 MaxBuffs = 64;
    inline constexpr int32 MaxAbilitiesPerUnit = 4;
    inline constexpr int32 MaxBuffsPerUnit = 8;
    inline constexpr int32 MaxInventorySlots = 6;
    inline constexpr int32 MaxDropsPerUnit = 8;
    inline constexpr int32 MaxGroundItems = 256;
    /** Friendly units pick up ground items within this 2D distance (cm). */
    inline constexpr double PickupRadius = 120.0;
    inline constexpr int32 MaxQuests = 32;
    inline constexpr int32 MaxObjectivesPerQuest = 8;
    inline constexpr int32 MaxObjectiveRequired = 999;
    /** Authored modal dialogs (war3 dialogs) and their buttons. */
    inline constexpr int32 MaxDialogs = 16;
    inline constexpr int32 MaxDialogButtons = 8;
    /** Lobby slots (war3 player slots) and the teams they may sit on. */
    inline constexpr int32 MaxPlayers = 12;
    inline constexpr int32 MaxTeams = 4;
    inline constexpr double MinHandicap = 0.25;
    inline constexpr double MaxHandicap = 4.0;
    /** Authored sound cues (war3 PlaySound), their pitch band and the runtime queue that feeds the audio layer. */
    inline constexpr int32 MaxSounds = 32;
    inline constexpr double MinSoundPitch = 0.25;
    inline constexpr double MaxSoundPitch = 4.0;
    inline constexpr int32 MaxAssetPathLength = 256;
    inline constexpr int32 MaxSoundEvents = 32;
    /** Ability casts and kills retained for observers; enough for a spectator to read a fight, not a whole match. */
    inline constexpr int32 MaxCombatEvents = 64;
    /** Authored HUD layout elements (war3 custom UI), the pixel offset band and the rect budget. */
    inline constexpr int32 MaxUiElements = 48;
    inline constexpr double MaxUiOffset = 4000.0;
    inline constexpr double MinUiSize = 8.0;
    inline constexpr double MaxUiSize = 4096.0;
    inline constexpr int32 MaxUiDepth = 99;
    /** Value that fills a bar completely when the element authors none; 100 is the default and is not written. */
    inline constexpr double DefaultUiBarMax = 100.0;
    /** Array variables (war3 variable arrays): element count per variable, and per-trigger locals. */
    inline constexpr int32 MaxArraySize = 64;
    inline constexpr int32 MaxLocalsPerTrigger = 8;
    /** Declared parameters of a Function trigger, and the arguments one RunFunction action passes. */
    inline constexpr int32 MaxFunctionParameters = 4;
    /** Authored terrain patches (rectangular height platforms) and decorative doodads. */
    inline constexpr int32 MaxTerrainPatches = 64;
    inline constexpr int32 MaxDoodads = 128;
    /** Half extents of one patch in centimetres; the top surface sits at Center.Z. */
    inline constexpr double MinTerrainHalfExtent = 50.0;
    inline constexpr double MaxTerrainHalfExtent = 20000.0;
    /** Patch thickness (Extent.Z) and the height band of its top surface. */
    inline constexpr double MinTerrainThickness = 5.0;
    inline constexpr double MaxTerrainThickness = 2000.0;
    inline constexpr double MaxTerrainHeight = 5000.0;
    /** Doodad placement offset and uniform scale. */
    inline constexpr double MaxDoodadHeight = 5000.0;
    inline constexpr double MinDoodadScale = 0.25;
    inline constexpr double MaxDoodadScale = 4.0;
    /** Destructible doodads: health 1..5000 (0 = indestructible) and 1..999 yielded item copies. */
    inline constexpr int32 MaxDoodadHealth = 5000;
    inline constexpr int32 MaxDoodadYield = 999;
    /** Authored heightmap: a Columns x Rows grid of walkable heights. */
    inline constexpr int32 MinHeightmapCellsPerAxis = 4;
    inline constexpr int32 MaxHeightmapCellsPerAxis = 64;
    inline constexpr int32 MaxHeightmapCells = 4096;
    /** Ground-texture palette entries of one layered heightmap (war3 tileset is a handful of textures). */
    inline constexpr int32 MaxHeightmapPalette = 4;
    /** World size of one heightmap cell in centimetres. */
    inline constexpr double MinHeightmapCellSize = 50.0;
    inline constexpr double MaxHeightmapCellSize = 2000.0;
    /** Tallest height a unit may climb from one nav cell to its neighbour; steeper cells block ground units. */
    inline constexpr double MaxWalkableStep = 120.0;
    /** Navigation grid cell size used when a document has geometry but no heightmap. */
    inline constexpr double DefaultNavCellSize = 200.0;
    /** Waypoint cap of one A* path. */
    inline constexpr int32 MaxPathWaypoints = 512;
    /** A unit counts as standing on a waypoint within this 2D distance. */
    inline constexpr double PathArrivalRadius = 30.0;
    /** Extra room a follower keeps behind its leader in a group march, on top of both body radii. */
    inline constexpr double FollowGap = 20.0;
    /** Inside this distance of its own slot a follower leaves the file and takes its place in the formation. */
    inline constexpr double FollowReleaseRadius = 260.0;
    /** Past this distance a follower stops queueing and walks its own way to the goal, then rejoins the file. */
    inline constexpr double MaxFollowDistance = 700.0;
    /** How far an idle unit may shift in one step to stop overlapping a neighbour (a shuffle, not a teleport). */
    inline constexpr double IdleSeparationPerStep = 24.0;
}

UENUM(BlueprintType)
enum class EAkUGCRpgQuestState : uint8
{
    /** Never accepted; the quest log hides it. */
    Inactive,
    /** In the player's quest log; objectives track progress. */
    Active,
    Complete,
    Failed
};

UENUM(BlueprintType)
enum class EAkUGCRpgObjectiveKind : uint8
{
    /** Advanced only by the AdvanceObjective action. */
    Manual,
    /** Advanced automatically whenever a unit of Target's definition dies while the quest is active. */
    Kill
};

UENUM(BlueprintType)
enum class EAkUGCRpgItemKind : uint8
{
    /** Work-wide stash count (GiveItem/RemoveItem/ItemCount); never carried in unit slots. */
    Stash,
    /** Carried in unit slots; bonuses apply while carried; may have a reusable UseAbility. */
    Equipment,
    /** Carried in unit slots; using it casts UseAbility and consumes the item. */
    Consumable
};

UENUM(BlueprintType)
enum class EAkUGCRpgAbilityTarget : uint8
{
    /** Nearest living enemy within Range (or an explicitly chosen enemy). */
    Enemy,
    /** Most wounded living ally (including the caster) within Range. */
    Ally,
    Self,
    /** Centred on the caster; Radius selects the affected enemies. */
    NoTarget
};

UENUM(BlueprintType)
enum class EAkUGCRpgFaction : uint8
{
    Friendly,
    Hostile,
    Neutral
};

/**
 * Silhouette a unit is drawn with.
 *
 * Presentation only: the simulation never reads it, so a map can make a scout and a chieftain tell apart at a glance
 * without touching a single rule. `Auto` keeps the built-in creature mesh for hostiles and the plain body otherwise.
 */
UENUM(BlueprintType)
enum class EAkUGCRpgUnitShape : uint8
{
    Auto,
    Cylinder,
    Cube,
    Sphere,
    Cone
};

/** Lobby colour of a player slot; matches war3's twelve colours. Presentation only, never gameplay. */
UENUM(BlueprintType)
enum class EAkUGCRpgPlayerColor : uint8
{
    Red,
    Blue,
    Teal,
    Purple,
    Yellow,
    Orange,
    Green,
    Pink,
    Gray,
    LightBlue,
    DarkGreen,
    Brown
};

/** Who drives a slot: a human, the computer, or nobody (a closed slot that keeps its colour and team). */
UENUM(BlueprintType)
enum class EAkUGCRpgPlayerControl : uint8
{
    Human,
    Computer,
    None
};

/** Surface preset of a terrain patch; the底座 picks the material, authors never name assets. */
UENUM(BlueprintType)
enum class EAkUGCRpgTerrainKind : uint8
{
    Grass,
    Dirt,
    Water,
    Stone
};

/** Doodad prop preset; every kind maps to a fixed built-in shape so no asset paths enter the document. */
UENUM(BlueprintType)
enum class EAkUGCRpgDoodadKind : uint8
{
    Tree,
    Rock,
    Fence,
    Crate,
    Totem
};

UENUM(BlueprintType)
enum class EAkUGCRpgEventType : uint8
{
    GameStart,
    Interact,
    UnitKilled,
    RegionEnter,
    Timer,
    /** Never raised by the world; runs only through RunTrigger and inherits the caller's current unit. */
    Function,
    /** EventKey is an ability; the triggering unit is the caster, raised after the ability's built-in effects. */
    AbilityCast,
    /** EventKey is an item; the triggering unit picked it up from the ground. */
    ItemPickedUp,
    /** EventKey is a quest; raised after it became Active. No triggering unit. */
    QuestAccepted,
    /** EventKey is a quest; raised when its last objective filled or CompleteQuest ran. No triggering unit. */
    QuestCompleted,
    /** EventKey is a doodad that just lost its last health; the triggering unit is the attacker that broke it. */
    DoodadDestroyed,
    /** EventKey is a dialog button the player clicked; raised after the click was accepted. No triggering unit. */
    DialogButtonClicked
};

UENUM(BlueprintType)
enum class EAkUGCRpgConditionOperator : uint8
{
    Equal,
    NotEqual,
    Less,
    GreaterOrEqual,
    Greater,
    LessOrEqual
};

/** New values are only ever appended: enum order is the JSON/string table order. */
UENUM(BlueprintType)
enum class EAkUGCRpgActionType : uint8
{
    SetVariable,
    AddVariable,
    GiveItem,
    Message,
    /** Unit actions: Key is an entity, or None for the event's triggering unit. */
    DamageUnit,
    HealUnit,
    KillUnit,
    /** Restores a dead unit at its authored location with full health; no-op on a living unit. */
    ReviveUnit,
    /** Removes up to Amount, never below zero. */
    RemoveItem,
    /** On a Timer trigger, also (re)starts it from now when it is not scheduled, e.g. after a one-shot fired. */
    EnableTrigger,
    DisableTrigger,
    /** Block actions: If [Else] End, Repeat End, ForEach* End. Markers carry no key/amount. */
    If,
    Else,
    End,
    /** Runs its body Amount times (0..MaxRepeatCount); Key, if set, is a variable receiving 1..Amount. */
    Repeat,
    /** Picks living units at block start; inside the body an empty unit key means the picked unit. */
    ForEachUnitOfType,
    ForEachUnitInRegion,
    /** Runs another trigger's actions even if it is disabled; Amount 1 checks its conditions first, 0 skips them. */
    RunTrigger,
    /** Key is a unit definition, Target a region; creates Amount (1..16) units at random points inside it. */
    CreateUnit,
    /** Key is the ordered unit (None = current unit); Target a region (its centre) or an entity (its location now).
     * Amount 1 is attack-move: units with an acquire range fight enemies on the way, then resume; 0 is a plain move. */
    OrderMove,
    /** Target is an entity, or None for the current unit when Key names the attacker. */
    OrderAttack,
    OrderStop,
    /** Key is the caster (None = current unit), Target an ability it owns. Uses mana, cooldown and automatic
     * targeting like AI casting; a cast that is not ready or has no valid target is a no-op. */
    CastAbility,
    /** Key is the unit (None = current unit), Target a buff; reapplying refreshes the duration. */
    ApplyBuff,
    RemoveBuff,
    /** Key is the unit (None = current unit), Target a carried (non-Stash) item; adds up to Amount while slots are free. */
    GiveUnitItem,
    /** Removes up to Amount copies of Target from the unit's slots. */
    TakeUnitItem,
    /** Key is an item, Target a region; places Amount (1..16) items at random points on the ground. */
    CreateGroundItem,
    /** Key is a quest: puts it in the log as Active and resets every objective, i.e. it is repeatable. */
    AcceptQuest,
    /** Key is a quest: marks it Complete (objectives count as filled). No-op unless it is Active. */
    CompleteQuest,
    /** Key is a quest: marks it Failed. No-op unless it is Active. */
    FailQuest,
    /** Key is an objective of an Active quest; adds Amount (>=1) to its progress, clamped at Required. */
    AdvanceObjective,
    /** Key is a destructible doodad; subtracts Amount (>=1) health and destroys it at zero. */
    DamageDoodad,
    /** Key is a dialog; makes it visible to the player (author-driven modal panel). No amount. */
    ShowDialog,
    /** Key is a dialog; hides it again. */
    HideDialog,
    /** Key is a dialog, Target one of its buttons; Amount 1 enables the button, 0 disables (greyed) it. */
    SetDialogButtonEnabled,
    /** Key is a Function trigger; Arguments feed its Parameters in order. Conditions are never checked, and
     * locals of the caller are invisible inside the callee (one fresh scope per call).
     */
    RunFunction,
    /** Key is a sound; Target, when set, is the entity that plays it at its own location. With neither a target
     * nor a current unit the cue is a 2D sound. No amount.
     */
    PlaySound
};

UENUM(BlueprintType)
enum class EAkUGCRpgOperandType : uint8
{
    Literal,
    Variable,
    /** Inclusive Value..MaxValue from the runtime's seeded deterministic stream. */
    Random,
    ItemCount,
    /** Key is an entity, or None for the triggering unit; truncated toward zero. */
    UnitHealth,
    /** Key is a unit definition; counts its living instances. */
    AliveUnits,
    ElapsedSeconds,
    KillCount,
    /** Key is an entity, or None for the current unit; truncated toward zero. */
    UnitMana,
    /** Key is a buff; 1 if the current unit has it, else 0. */
    UnitHasBuff,
    /** Key is a carried item; how many the current unit holds. */
    UnitItemCount,
    /** Key is an entity, or None for the current unit; empty inventory slots it has. */
    UnitFreeSlots,
    /** Key is a quest; 0 Inactive, 1 Active, 2 Complete, 3 Failed. */
    QuestState,
    /** Key is an objective; its recorded progress. */
    QuestProgress,
    /** Key is a doodad; remaining health (0 once destroyed, and for indestructible props). */
    DoodadHealth,
    /** Key is a dialog; 1 while it is on screen, else 0. */
    DialogVisible,
    /** Key is a dialog button; how many times it has been clicked in this run. */
    DialogButtonClicks,
    /** Key is a declared array variable (or a local array): reads one element. IndexKey names a scalar
     * variable holding the index; when IndexKey is None, Value is the constant index. Out-of-range
     * indices clamp to the array bounds instead of failing the trigger.
     */
    IndexedVariable
};

UENUM(BlueprintType)
enum class EAkUGCRpgArithmetic : uint8
{
    None,
    Add,
    Subtract,
    Multiply,
    /** Truncates toward zero; dividing by zero fails the command. */
    Divide,
    Modulo,
    Min,
    Max
};

/** Unused fields must stay at their defaults so each value has exactly one canonical encoding. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgOperand
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgOperandType Type = EAkUGCRpgOperandType::Literal;
    /** Literal value, or the Random minimum. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Value = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 MaxValue = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Key;
    /** IndexedVariable only: scalar variable holding the element index. None means Value is the index.
     * Stays None everywhere else so every value keeps one canonical encoding.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName IndexKey;

    bool operator==(const FAkUGCRpgOperand& Other) const
    {
        return Type == Other.Type && Value == Other.Value && MaxValue == Other.MaxValue
            && Key == Other.Key && IndexKey == Other.IndexKey;
    }
};

/** Left [Operator Right]. A plain literal is never stored here: it lives in the owning Amount/Value. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgExpression
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgOperand Left;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgArithmetic Operator = EAkUGCRpgArithmetic::None;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgOperand Right;

    bool IsUnused() const { return Left == FAkUGCRpgOperand() && Operator == EAkUGCRpgArithmetic::None && Right == FAkUGCRpgOperand(); }
    bool operator==(const FAkUGCRpgExpression& Other) const
    {
        return Left == Other.Left && Operator == Other.Operator && Right == Other.Right;
    }
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDropDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Item;
    /** Independent chance in (0, 1] rolled from the seeded stream on death. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Chance = 1.0;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgUnitDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double MaxHealth = 100.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double AttackDamage = 10.0;
    /** Centimetres. The presentation layer, not Damage(), owns attack-range checks. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double AttackRange = 200.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgFaction Faction = EAkUGCRpgFaction::Neutral;
    /** Centimetres per game second for orders and AI; 0 makes the unit immobile. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double MoveSpeed = AkUGCRpgLimits::DefaultMoveSpeed;
    /** Game seconds between simulated attacks (0.1..60). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double AttackCooldown = AkUGCRpgLimits::DefaultAttackCooldown;
    /** Idle units attack the nearest enemy (Friendly vs Hostile) within this range; 0 never auto-attacks. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double AcquireRange = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double MaxMana = 0.0;
    /** Mana per game second. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double ManaRegen = 0.0;
    /** Up to MaxAbilitiesPerUnit ability IDs; units with an acquire range cast them automatically. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FName> Abilities;
    /** 0..MaxInventorySlots carried-item slots. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 InventorySlots = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgDropDefinition> Drops;
    /**
     * How much this unit matters when somebody (a spectator, an AI director) has to choose what to look at. The
     * simulation never reads it: it is a presentation weight, so a document can say "the boss matters more than a
     * grunt" without changing a single rule.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double ThreatWeight = 1.0;
    /** Experience the killer earns when this unit dies; 0 for units that are not worth anything. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double ExperienceBounty = 0.0;
    /**
     * Experience needed to reach level 2; every further level costs this much more. 0 disables levelling entirely,
     * which is what every unit that is not a hero wants - a map has to opt into progression.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double LevelExperience = 0.0;
    /** Max health gained per level. Current health rises with it, so a level-up is a heal, not a free wound. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double LevelHealthGrowth = 0.0;
    /** Attack damage gained per level, added to the weapon before handicaps. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double LevelDamageGrowth = 0.0;
    /** How wide the unit stands. Formations read it so a big body claims room instead of overlapping its neighbours. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double BodyRadius = AkUGCRpgLimits::DefaultBodyRadius;
    /** Silhouette used when the unit is drawn; see EAkUGCRpgUnitShape. Presentation only. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgUnitShape Shape = EAkUGCRpgUnitShape::Auto;
    /**
     * Drawn colour as `#RRGGBB`, or empty to keep the material's own colour.
     *
     * Presentation only, like the shape: a scout, a brute and a chieftain should be tellable apart by colour as well as
     * by silhouette, and a map author should not need a new material to say so.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString VisualColor;
    /** Drawn size multiplier on top of the body radius: a chieftain reads as a boss before it is clicked. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double VisualScale = 1.0;
    /**
     * Static mesh asset used to draw this unit, e.g. `/Game/War3/Models/SM_War3Grunt.SM_War3Grunt`.
     *
     * Presentation only, like `shape`: a document can hand a unit a real model without the runtime knowing anything
     * about that model. Empty falls back to the built-in primitive silhouette, so old documents keep working.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString VisualModel;
    /** Levels this unit can reach; 1 means "no progression". */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 MaxLevel = 1;
    /**
     * Whether a unit with no order attacks whatever walks into its acquire range.
     *
     * Off by default, which is what a war3 map wants for the player's hero: standing still in the middle of a camp
     * should not start a fight the player never asked for. Attack-move and an explicit attack order engage regardless,
     * and stationary guards/flavour monsters can opt in.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bAutoAcquireIdle = false;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgAbilityDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgAbilityTarget Target = EAkUGCRpgAbilityTarget::Enemy;
    /** Cast range for Enemy/Ally (cm); must be 0 for Self/NoTarget. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Range = 600.0;
    /** 0 affects only the target; otherwise every matching unit within Radius of the target (or caster). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Radius = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double ManaCost = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Cooldown = 5.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Damage = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Heal = 0.0;
    /** Buff applied to every affected unit; None for no buff. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Buff;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgBuffDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Duration = 5.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double DamagePerSecond = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double HealPerSecond = 0.0;
    /** Multiplies move speed while active; 0 roots the unit. Several buffs multiply together. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double MoveSpeedMultiplier = 1.0;
    /** Added to simulated attack damage while active (result is never below 0). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double AttackDamageBonus = 0.0;
    /** Stunned units neither move, attack nor cast. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bStun = false;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgItemDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    /** Optional fields below are omitted from JSON at their defaults; Stash items must keep all of them default. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgItemKind Kind = EAkUGCRpgItemKind::Stash;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double AttackBonus = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double HealthBonus = 0.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double ManaBonus = 0.0;
    /** Added to move speed (cm/s) before buff multipliers. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double SpeedBonus = 0.0;
    /** Ability cast on use, ignoring ownership and mana; required for Consumable. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName UseAbility;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgObjectiveDefinition
{
    GENERATED_BODY()

    /** Globally unique like every other ID, so AdvanceObjective/QuestProgress can name it directly. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    /** Player-facing objective line shown in the quest log. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString Text;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgObjectiveKind Kind = EAkUGCRpgObjectiveKind::Manual;
    /** Kill only: the unit definition whose deaths advance this objective; None otherwise. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Target;
    /** Progress needed to fill the objective (1..MaxObjectiveRequired); 1 is the default and is not written. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Required = 1;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgQuestDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    /** Quest log title. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    /** Quest log summary; empty means the log shows no description line. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString Description;
    /** 1..MaxObjectivesPerQuest objectives; the quest completes when all of them are filled. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgObjectiveDefinition> Objectives;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDialogButtonDefinition
{
    GENERATED_BODY()

    /** Globally unique like every other ID; SetDialogButtonEnabled and DialogButtonClicked name it directly. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    /** Player-facing button caption. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString Text;
    /** False starts the run with this button greyed out (no runtime state is authored). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bEnabled = true;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDialogDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    /** Panel title; empty means the panel has no title line. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    /** Panel body text; {variable_id} placeholders are replaced with current values when shown. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString Message;
    /** 1..MaxDialogButtons buttons, drawn in authored order. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgDialogButtonDefinition> Buttons;
};

/** One lobby slot (war3 player slot). Units are sided by their owner's team, so a slot decides alliances. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgPlayerDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgPlayerColor Color = EAkUGCRpgPlayerColor::Red;
    /** 0..MaxTeams-1. Slots on the same team are allied; different teams are hostile. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Team = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgPlayerControl Control = EAkUGCRpgPlayerControl::Human;
    /** A closed slot keeps its colour and team but takes no part in play, like an empty war3 slot. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bActive = true;
    /** Health and damage multiplier for owned units, MinHandicap..MaxHandicap. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Handicap = 1.0;
    /** Where the slot starts; authored start-town triggers read it, the runtime itself never moves units here. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector StartLocation = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgEntityDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName UnitId;
    /** Owning player slot, or None for an unowned unit whose definition faction decides its side. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Owner;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector Location = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgRegionDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector Center = FVector::ZeroVector;
    /** Axis-aligned half extents in centimetres; boundary is inside. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector Extent = FVector(100.0);
};

/** Axis-aligned rectangular platform. Center.Z is the walkable top surface; the block hangs below it by Extent.Z.
 * Blocking patches stop unit movement in 2D, like a cliff or a wall; non-blocking ones are pure decoration.
 */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgTerrainPatch
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector Center = FVector::ZeroVector;
    /** Half extents; X/Y are the footprint and Z is the thickness below Center.Z. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector Extent = FVector(500.0, 500.0, 20.0);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgTerrainKind Kind = EAkUGCRpgTerrainKind::Grass;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bBlocking = false;
};

/** Decorative prop. Location.Z is the ground height it stands on; it never changes unit height. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDoodadDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgDoodadKind Kind = EAkUGCRpgDoodadKind::Tree;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector Location = FVector::ZeroVector;
    /** Degrees around Z; canonical form omits 0. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Yaw = 0.0;
    /** Uniform scale in 0.25..4; canonical form omits 1. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Scale = 1.0;
    /** Radius that the prop blocks unit movement with (see AkUGCRpgDoodadBlockingRadius). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bBlocking = true;
    /** Health of a destructible prop in 1..5000; 0 means indestructible (a plain decoration). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Health = 0;
    /** Ground item spawned when the prop is destroyed; requires Health > 0 and omits together with YieldCount. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName YieldItem;
    /** Copies of YieldItem dropped on destruction, 1..999 (unused unless YieldItem is set). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 YieldCount = 1;
};

/** Authored heightmap: a regular grid of walkable heights with a per-cell surface kind.
 * Origin is the world position of the centre of cell (0,0); Heights are relative to Origin.Z, so
 * translating the grid moves the terrain without reshaping it. Row 0 is the lowest Y (north edge).
 */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgHeightmap
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector Origin = FVector::ZeroVector;
    /** World size of one cell in centimetres (both axes). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double CellSize = 200.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Columns = 16;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Rows = 16;
    /** Exactly Columns*Rows heights relative to Origin.Z, row-major (index = Row*Columns + Column). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<double> Heights;
    /** Optional Columns*Rows surface kinds; empty means every cell is Grass.
     * Legacy single-layer paint: forbidden together with Palette. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<EAkUGCRpgTerrainKind> Surfaces;
    /** Optional ground-texture palette (1..4 unique kinds), the tileset of a war3-style layered map.
     * When set, per-cell layers below replace Surfaces. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<EAkUGCRpgTerrainKind> Palette;
    /** Columns*Rows palette indices for the cell floor; empty means every cell uses Palette[0]. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<uint8> BaseLayers;
    /** Columns*Rows palette indices blended over the floor; empty means no cell has an overlay. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<uint8> OverlayLayers;
    /** Columns*Rows weights (0..255) of the overlay layer; 0 means the cell shows only its floor. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<uint8> BlendWeights;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgVariableDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 InitialValue = 0;
    /** 0 = scalar variable. 1..MaxArraySize declares an array whose every element starts at InitialValue. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 ArraySize = 0;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgCondition
{
    GENERATED_BODY()

    /** Left side; must be None when LeftExpression is used. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Variable;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgConditionOperator Operator = EAkUGCRpgConditionOperator::Equal;
    /** Right side literal; must be 0 when ValueExpression is used. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Value = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgExpression LeftExpression;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgExpression ValueExpression;

    bool operator==(const FAkUGCRpgCondition& Other) const
    {
        return Variable == Other.Variable && Operator == Other.Operator && Value == Other.Value
            && LeftExpression == Other.LeftExpression && ValueExpression == Other.ValueExpression;
    }
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgAction
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgActionType Type = EAkUGCRpgActionType::Message;
    /** Variable/item/entity/trigger ID depending on Type; None for Message. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Key;
    /** Literal amount; must be 0 when AmountExpression is used. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Amount = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgExpression AmountExpression;
    /** Message text; {variable_id} placeholders are replaced with current values. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString Text;
    /** If only; must stay default on every other action type. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgCondition Condition;
    /** Secondary reference for CreateUnit/OrderMove/OrderAttack; None elsewhere. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Target;
    /** SetVariable/AddVariable on an array variable: which element. Stays unused (Literal 0) elsewhere,
     * which is also the encoding for "element 0 of an array".
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgOperand Index;
    /** RunFunction only: one expression per declared parameter; empty on every other action type. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgExpression> Arguments;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgTriggerDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgEventType Event = EAkUGCRpgEventType::GameStart;
    /** Entity for Interact, unit definition for UnitKilled, region for RegionEnter; None for GameStart/Timer. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName EventKey;
    /** Timer-only configuration. Starts when the project starts, measured in game seconds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double TimerPeriodSeconds = 1.0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bTimerRepeating = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgCondition> Conditions;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgAction> Actions;
    /** Per-call scoped variables (war3 locals). Each call starts from these initial values and the scope is
     * dropped on return, so recursive calls never share state. Ids must not shadow a global variable.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgVariableDefinition> Locals;
    /** Function triggers only: local Ids that RunFunction binds positionally from its Arguments. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FName> Parameters;
};

/** One authored sound cue. The document stores only the content path of the asset, so the schema stays free of
 * engine audio types and a headless run keeps validating; the UE layer resolves the path when it plays the cue.
 */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgSoundDefinition
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    /** Palette label; empty shows the ID instead. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    /** Content path of a USoundBase asset, e.g. /Game/Audio/SwordSwing. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString AssetPath;
    /** Playback volume 0..1; 1 is the default and is not written. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Volume = 1.0;
    /** Pitch multiplier 0.25..4; 1 is the default and is not written. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double Pitch = 1.0;
    /** A looping cue keeps playing; the audio layer stops it when the work unloads. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool bLoop = false;
    /** True plays at the source unit's location; false is a 2D cue. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    bool b3D = true;
};

/** Which screen point an element hangs off, mirroring war3 frame anchoring. */
UENUM(BlueprintType)
enum class EAkUGCRpgUiAnchor : uint8
{
    TopLeft,
    TopCenter,
    TopRight,
    CenterLeft,
    Center,
    CenterRight,
    BottomLeft,
    BottomCenter,
    BottomRight,
};

UENUM(BlueprintType)
enum class EAkUGCRpgUiElementKind : uint8
{
    /** Wrapped body text filling the rect. */
    Text,
    /** Bar filled by a scalar variable, with Text as its caption. */
    Bar,
    /** Plain background block: no text, no value binding. */
    Panel,
};

/** Fixed palette, so the schema carries no colour structs (war3 ships a small UI palette too). */
UENUM(BlueprintType)
enum class EAkUGCRpgUiColor : uint8
{
    White,
    Gold,
    Cyan,
    Green,
    Red,
    Dim,
};

/** One authored HUD element. Layout only: all state it shows lives in variables. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgUiElement
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName Id;
    /** Caption/body text; {variable_id} placeholders are replaced with current values. Bar uses it as a label. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString Text;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgUiElementKind Kind = EAkUGCRpgUiElementKind::Text;
    /** Pinned screen point; Offset moves the rect inward from it. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgUiAnchor Anchor = EAkUGCRpgUiAnchor::BottomLeft;
    /** Pixels from the anchor point; y grows downward. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector2D Offset = FVector2D::ZeroVector;
    /** Rect size in pixels; text wraps to the width. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FVector2D Size = FVector2D(320.0, 40.0);
    /** Draw order: lower first; equal depth keeps authored order. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 Depth = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    EAkUGCRpgUiColor Color = EAkUGCRpgUiColor::White;
    /** Bar only: scalar variable whose value fills the bar. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FName ValueVariable;
    /** Bar only: value that fills the bar completely; 100 is the default and is not written. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    double MaxValue = 100.0;
};

/** Resolved pixel rect of one element inside a viewport. */
struct AKUGCCORE_API FAkUGCRpgUiRect
{
    double X = 0.0;
    double Y = 0.0;
    double Width = 0.0;
    double Height = 0.0;

    bool operator==(const FAkUGCRpgUiRect& Other) const
    {
        return X == Other.X && Y == Other.Y && Width == Other.Width && Height == Other.Height;
    }
};

/** One element ready to draw; the ID keeps the lookup back into the document explicit. */
struct AKUGCCORE_API FAkUGCRpgUiPlacement
{
    FName Id;
    FAkUGCRpgUiRect Rect;
};

USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgDocument
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    int32 SchemaVersion = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgUnitDefinition> Units;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgItemDefinition> Items;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgEntityDefinition> Entities;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgRegionDefinition> Regions;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgVariableDefinition> Variables;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgTriggerDefinition> Triggers;
    /** Optional JSON arrays, written only when non-empty. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgAbilityDefinition> Abilities;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgBuffDefinition> Buffs;
    /** Optional, written only when non-empty: the quest log offered to players. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgQuestDefinition> Quests;
    /** Optional, written only when non-empty: modal dialogs shown by ShowDialog and answered by the player. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgDialogDefinition> Dialogs;
    /** Optional, written only when non-empty: lobby slots. Entities name one of these in their Owner. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgPlayerDefinition> Players;
    /** Optional, written only when non-empty: sound cues a PlaySound action can name. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgSoundDefinition> Sounds;
    /** Optional, written only when non-empty: authored HUD layout drawn over the built-in panels. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgUiElement> Ui;
    /** Optional, written only when non-empty: authored height platforms. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgTerrainPatch> Terrain;
    /** Optional, written only when non-empty: authored decorative props. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    TArray<FAkUGCRpgDoodadDefinition> Doodads;
    /** Optional: authored heightmap terrain. May coexist with Terrain patches; the taller surface wins. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG")
    FAkUGCRpgHeightmap Heightmap;
};

/** Movement-blocking radius (cm) of a doodad kind at scale 1; 0 when the kind never blocks. */
AKUGCCORE_API double AkUGCRpgDoodadBlockingRadius(EAkUGCRpgDoodadKind Kind);

/** True when authored terrain or a doodad blocks movement at Location (blocking is purely 2D, like a cliff).
 * OutObstacle receives the blocking patch/doodad ID. Cheap enough to call per simulated unit step.
 * BrokenDoodads lists doodads destroyed at runtime; those stop blocking.
 */
AKUGCCORE_API bool AkUGCRpgIsBlockedAt(const FAkUGCRpgDocument& Document, FVector Location,
    FName* OutObstacle = nullptr, const TSet<FName>* BrokenDoodads = nullptr);

/** Authored player slot with this ID, or nullptr. */
AKUGCCORE_API const FAkUGCRpgPlayerDefinition* AkUGCRpgFindPlayer(const FAkUGCRpgDocument& Document, FName PlayerId);

/** Authored sound cue with this ID, or nullptr. */
AKUGCCORE_API const FAkUGCRpgSoundDefinition* AkUGCRpgFindSound(const FAkUGCRpgDocument& Document, FName SoundId);

/** Authored HUD element with this ID, or nullptr. */
AKUGCCORE_API const FAkUGCRpgUiElement* AkUGCRpgFindUiElement(const FAkUGCRpgDocument& Document, FName ElementId);

/** Presentation colour of a UI palette entry. */
AKUGCCORE_API FLinearColor AkUGCRpgUiColorValue(EAkUGCRpgUiColor Color);

/** Screen-space layout of the authored HUD. Pure math, so the editor can preview it without a viewport. */
class AKUGCCORE_API FAkUGCRpgUiLayout
{
public:
    /** Rect of one element: its anchor point plus Offset, growing inward so a corner element stays pinned,
     * then nudged so the rect stays fully on screen whenever it fits. */
    static FAkUGCRpgUiRect Resolve(const FAkUGCRpgUiElement& Element, const FVector2D& ViewportSize);
    /** Every element resolved and sorted for drawing: lower Depth first, authored order within a depth. */
    static void ResolveInDrawOrder(const FAkUGCRpgDocument& Document, const FVector2D& ViewportSize,
        TArray<FAkUGCRpgUiPlacement>& OutPlacements);
};

/** Presentation colour of a slot colour (team-agnostic, like the war3 lobby swatch). */
AKUGCCORE_API FLinearColor AkUGCRpgPlayerColorValue(EAkUGCRpgPlayerColor Color);

/** Authored doodad with this ID, or nullptr. */
AKUGCCORE_API const FAkUGCRpgDoodadDefinition* AkUGCRpgFindDoodad(const FAkUGCRpgDocument& Document, FName DoodadId);

/** True when Document has authored geometry at all (patches, doodads or a heightmap). */
inline bool AkUGCRpgHasGeometry(const FAkUGCRpgDocument& Document)
{
    return !Document.Terrain.IsEmpty() || !Document.Doodads.IsEmpty() || !Document.Heightmap.Heights.IsEmpty();
}

/** True when the document carries a usable heightmap grid. */
AKUGCCORE_API bool AkUGCRpgHasHeightmap(const FAkUGCRpgDocument& Document);

/** World XY of the centre of cell (Column, Row). */
AKUGCCORE_API FVector2D AkUGCRpgHeightmapCellCenter(const FAkUGCRpgHeightmap& Map, int32 Column, int32 Row);

/** True when XY is inside the heightmap footprint (cells are sampled by their centres, edges extend half a cell). */
AKUGCCORE_API bool AkUGCRpgHeightmapContains(const FAkUGCRpgHeightmap& Map, const FVector2D& XY);

/** Bilinearly interpolated world Z of the heightmap at XY; returns 0 and sets bOutCovered=false outside the grid. */
AKUGCCORE_API double AkUGCRpgHeightmapHeightAt(const FAkUGCRpgHeightmap& Map, const FVector2D& XY, bool* bOutCovered = nullptr);

/** Highest walkable surface at XY: the heightmap sample, or the taller authored patch top (never below 0). */
AKUGCCORE_API double AkUGCRpgGroundHeight(const FAkUGCRpgDocument& Document, const FVector2D& XY);

/** Surface kind of the nearest heightmap cell; Grass when the document has no heightmap or XY is outside it.
 * Layered maps report the dominant layer: the overlay when its blend weight is at least half, else the floor. */
AKUGCCORE_API EAkUGCRpgTerrainKind AkUGCRpgSurfaceAt(const FAkUGCRpgDocument& Document, const FVector2D& XY);

/** True when the heightmap carries a palette, i.e. it is painted with per-cell layers instead of Surfaces. */
AKUGCCORE_API bool AkUGCRpgHeightmapHasLayers(const FAkUGCRpgHeightmap& Map);

/** Palette index of Kind, or INDEX_NONE when the palette does not contain it. */
AKUGCCORE_API int32 AkUGCRpgHeightmapPaletteIndex(const FAkUGCRpgHeightmap& Map, EAkUGCRpgTerrainKind Kind);

/** Appends Kind to the palette and returns its index; returns the existing index, or INDEX_NONE when the
 * palette is full. Adding the first kind turns the heightmap into a layered map. */
AKUGCCORE_API int32 AkUGCRpgAddHeightmapPaletteKind(FAkUGCRpgHeightmap& Map, EAkUGCRpgTerrainKind Kind);

/** Layers of one cell; always safe (missing arrays read as floor Palette[0] with no overlay).
 * OutBlend is 0..255 and OutOverlay is meaningless when it is 0. */
AKUGCCORE_API void AkUGCRpgHeightmapCellLayer(const FAkUGCRpgHeightmap& Map, int32 Column, int32 Row,
    EAkUGCRpgTerrainKind& OutBase, EAkUGCRpgTerrainKind& OutOverlay, int32& OutBlend);

/** War3 texture brush: blends Kind over the floor in a soft circular stroke, or erases it when bErase is set.
 * Opacity is the peak weight (1..255). Painting the floor kind, or painting outside the grid, changes nothing.
 * Kinds missing from the palette are appended while there is room. Returns the number of touched cells.
 */
AKUGCCORE_API int32 AkUGCRpgPaintTerrainLayer(FAkUGCRpgDocument& Document, const FVector2D& Center, double RadiusCm,
    EAkUGCRpgTerrainKind Kind, int32 Opacity, bool bErase);

/** Heightmap sculpting modes: Raise/Lower add Strength, Flatten pulls toward the centre height, Paint recolours. */
UENUM(BlueprintType)
enum class EAkUGCRpgTerrainBrush : uint8
{
    Raise,
    Lower,
    Flatten,
    Paint,
};

/** Rebuilds a flat heightmap of Columns x Rows cells at 0 and Grass surfaces, keeping Origin/CellSize. */
AKUGCCORE_API void AkUGCRpgInitHeightmap(FAkUGCRpgDocument& Document, int32 Columns, int32 Rows, double CellSize,
    const FVector2D& Origin);

/** Applies one circular brush stroke around Center (world XY) and returns the number of affected cells.
 * Falloff is smooth (1 at the centre, 0 at RadiusCm); heights clamp to +/-MaxTerrainHeight.
 * Paint writes the floor layer (palette index of Surface) and clears the overlay, so it ignores StrengthCm.
 * Heavily invalid input affects nothing.
 */
AKUGCCORE_API int32 AkUGCRpgApplyTerrainBrush(FAkUGCRpgDocument& Document, const FVector2D& Center, double RadiusCm,
    double StrengthCm, EAkUGCRpgTerrainBrush Brush, EAkUGCRpgTerrainKind Surface = EAkUGCRpgTerrainKind::Grass);

/** Strict lower-camel-case JSON, exact enum strings, required fields, no aliases or extensions.
 * All IDs are globally unique (FName/case-insensitive), non-None ASCII identifiers.
 * Failure leaves document/JSON outputs unchanged. No file, native-script or network commands.
 */
class AKUGCCORE_API FAkUGCRpgDocumentCodec
{
public:
    static bool Validate(const FAkUGCRpgDocument& Document, FString* Error = nullptr);
    static bool ToJson(const FAkUGCRpgDocument& Document, FString& Json, FString* Error = nullptr);
    static bool FromJson(const FString& Json, FAkUGCRpgDocument& Document, FString* Error = nullptr);
    static FAkUGCRpgDocument CreateExample();
    /** Visits every {identifier} placeholder in Message text as (start index, length including braces, ID). */
    static void VisitPlaceholders(const FString& Text, TFunctionRef<void(int32, int32, FName)> Visit);
    /** Interact, UnitKilled and RegionEnter carry a triggering unit; GameStart and Timer do not.
     * Function inherits its caller's unit, so a missing unit there fails at run time instead. */
    static bool HasTriggeringUnit(EAkUGCRpgEventType Event);
    /** Authoring/JSON spelling of an action type, e.g. "SetVariable"; used by the trigger debugger. */
    static FString ActionTypeToString(EAkUGCRpgActionType Type);
    static bool IsBlockOpener(EAkUGCRpgActionType Type);
    static bool IsUnitLoop(EAkUGCRpgActionType Type);
    /** Checks block balance and depth. Match: If->Else or End, Else->End, Repeat/ForEach->End, End->opener, else INDEX_NONE. */
    static bool MatchBlocks(const TArray<FAkUGCRpgAction>& Actions, TArray<int32>& Match, FString* Error = nullptr);
};
