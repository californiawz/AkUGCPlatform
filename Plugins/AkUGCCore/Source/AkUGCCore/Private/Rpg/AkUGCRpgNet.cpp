#include "Rpg/AkUGCRpgNet.h"

#include "Rpg/AkUGCRpgFormation.h"

#include "Dom/JsonObject.h"
#include "Pack/AkUGCLogicPackHasher.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    const TCHAR* const FrameKey = TEXT("frame");
    const TCHAR* const PlayerKey = TEXT("player");
    const TCHAR* const TypeKey = TEXT("type");
    const TCHAR* const ActorKey = TEXT("actor");
    const TCHAR* const TKey = TEXT("key");
    const TCHAR* const TargetKey = TEXT("target");
    const TCHAR* const LocationKey = TEXT("at");
    const TCHAR* const SlotKey = TEXT("slot");
    const TCHAR* const AttackMoveKey = TEXT("am");
    const TCHAR* const UnitsKey = TEXT("units");
    const TCHAR* const FormatKey = TEXT("format");
    const TCHAR* const VersionKey = TEXT("version");

    /** Fixed-precision text: peers must produce the same bytes for the same value, so no %f culture or noise. */
    FString Quantize(double Value)
    {
        return FString::Printf(TEXT("%d"), FMath::RoundToInt(Value * 100.0));
    }

    /** The value the wire text decodes to, so a local apply and a remote apply use the same number. */
    double SnapToWire(double Value)
    {
        return FMath::RoundToInt(Value * 100.0) / 100.0;
    }

    FString JoinNames(const TArray<FName>& Names)
    {
        TArray<FString> Parts;
        Parts.Reserve(Names.Num());
        for (const FName& Name : Names)
        {
            Parts.Add(Name.ToString());
        }
        return FString::Join(Parts, TEXT(","));
    }

    bool IsFiniteLocation(const FVector& Location)
    {
        return FMath::IsFinite(Location.X) && FMath::IsFinite(Location.Y) && FMath::IsFinite(Location.Z)
            && FMath::Abs(Location.X) <= AkUGCRpgLimits::MaxCoordinate
            && FMath::Abs(Location.Y) <= AkUGCRpgLimits::MaxCoordinate
            && FMath::Abs(Location.Z) <= AkUGCRpgLimits::MaxCoordinate;
    }
}

FString FAkUGCRpgNetCommandCodec::TypeToString(EAkUGCRpgNetCommandType Type)
{
    switch (Type)
    {
    case EAkUGCRpgNetCommandType::NoOp: return TEXT("noop");
    case EAkUGCRpgNetCommandType::OrderMove: return TEXT("order-move");
    case EAkUGCRpgNetCommandType::CastAbility: return TEXT("cast");
    case EAkUGCRpgNetCommandType::UseItem: return TEXT("use-item");
    case EAkUGCRpgNetCommandType::Interact: return TEXT("interact");
    case EAkUGCRpgNetCommandType::DialogButton: return TEXT("dialog-button");
    case EAkUGCRpgNetCommandType::Attack: return TEXT("attack");
    }
    return TEXT("noop");
}

bool FAkUGCRpgNetCommandCodec::TypeFromString(const FString& Text, EAkUGCRpgNetCommandType& OutType)
{
    static const TMap<FString, EAkUGCRpgNetCommandType> Table = {
        { TEXT("noop"), EAkUGCRpgNetCommandType::NoOp },
        { TEXT("order-move"), EAkUGCRpgNetCommandType::OrderMove },
        { TEXT("cast"), EAkUGCRpgNetCommandType::CastAbility },
        { TEXT("use-item"), EAkUGCRpgNetCommandType::UseItem },
        { TEXT("interact"), EAkUGCRpgNetCommandType::Interact },
        { TEXT("dialog-button"), EAkUGCRpgNetCommandType::DialogButton },
        { TEXT("attack"), EAkUGCRpgNetCommandType::Attack },
    };
    if (const EAkUGCRpgNetCommandType* Found = Table.Find(Text))
    {
        OutType = *Found;
        return true;
    }
    return false;
}

bool FAkUGCRpgNetCommandCodec::Validate(const FAkUGCRpgNetCommand& Command, FString* Error)
{
    auto Fail = [Error](const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    };

    if (Command.bAttackMove && Command.Type != EAkUGCRpgNetCommandType::OrderMove)
    {
        return Fail(TEXT("only an order-move can be an attack-move"));
    }
    if (!Command.ExtraUnits.IsEmpty())
    {
        // A shared order only means something for orders a unit can carry out on its own.
        if (Command.Type != EAkUGCRpgNetCommandType::OrderMove && Command.Type != EAkUGCRpgNetCommandType::Attack
            && Command.Type != EAkUGCRpgNetCommandType::Interact)
        {
            return Fail(TEXT("only move, attack and interact can address several units"));
        }
        if (Command.ExtraUnits.Num() + 1 > AkUGCRpgNetLimits::MaxUnitsPerCommand)
        {
            return Fail(FString::Printf(TEXT("an order cannot address more than %d units"),
                AkUGCRpgNetLimits::MaxUnitsPerCommand));
        }
        TSet<FName> Seen;
        if (!Command.Actor.IsNone()) { Seen.Add(Command.Actor); }
        for (const FName& Unit : Command.ExtraUnits)
        {
            if (Unit.IsNone() || Seen.Contains(Unit))
            {
                return Fail(TEXT("a shared order cannot name the same unit twice"));
            }
            Seen.Add(Unit);
        }
    }

    if (Command.Frame < 0)
    {
        return Fail(TEXT("command frame must not be negative"));
    }
    if (Command.Player.IsNone())
    {
        return Fail(TEXT("command must name the player slot that issued it"));
    }
    if (Command.Player.ToString().Len() > AkUGCRpgLimits::MaxIdLength)
    {
        return Fail(TEXT("player slot id is too long"));
    }
    switch (Command.Type)
    {
    case EAkUGCRpgNetCommandType::NoOp:
        return true;
    case EAkUGCRpgNetCommandType::OrderMove:
        if (Command.Actor.IsNone())
        {
            return Fail(TEXT("order-move needs an acting unit"));
        }
        if (!IsFiniteLocation(Command.Location))
        {
            return Fail(TEXT("order-move needs a finite destination inside the world bounds"));
        }
        return true;
    case EAkUGCRpgNetCommandType::CastAbility:
        if (Command.Actor.IsNone() || Command.Key.IsNone())
        {
            return Fail(TEXT("cast needs a caster and an ability id"));
        }
        return true;
    case EAkUGCRpgNetCommandType::UseItem:
        if (Command.Actor.IsNone())
        {
            return Fail(TEXT("use-item needs an acting unit"));
        }
        if (Command.Slot < 0 || Command.Slot > 63)
        {
            return Fail(TEXT("use-item slot must be 0..63"));
        }
        return true;
    case EAkUGCRpgNetCommandType::Interact:
        if (Command.Actor.IsNone() || Command.Target.IsNone())
        {
            return Fail(TEXT("interact needs a source unit and a target entity"));
        }
        return true;
    case EAkUGCRpgNetCommandType::DialogButton:
        if (Command.Actor.IsNone() || Command.Key.IsNone() || Command.Target.IsNone())
        {
            return Fail(TEXT("dialog-button needs the clicking slot, the dialog id and the button id"));
        }
        return true;
    case EAkUGCRpgNetCommandType::Attack:
        if (Command.Actor.IsNone() || Command.Target.IsNone())
        {
            return Fail(TEXT("attack needs an attacker and a victim"));
        }
        return true;
    }
    return Fail(TEXT("unknown command type"));
}

void FAkUGCRpgNetCommandCodec::Canonicalize(FAkUGCRpgNetCommand& Command)
{
    Command.Location = FVector(SnapToWire(Command.Location.X), SnapToWire(Command.Location.Y),
        SnapToWire(Command.Location.Z));
}

bool FAkUGCRpgNetCommandCodec::Serialize(const FAkUGCRpgNetCommand& Command, FString& OutJson, FString* Error)
{
    OutJson.Reset();
    if (!Validate(Command, Error))
    {
        return false;
    }

    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(FormatKey, AkUGCRpgNetLimits::CommandFormat);
    Root->SetNumberField(VersionKey, AkUGCRpgNetLimits::CommandFormatVersion);
    Root->SetNumberField(FrameKey, Command.Frame);
    Root->SetStringField(PlayerKey, Command.Player.ToString());
    Root->SetStringField(TypeKey, TypeToString(Command.Type));
    if (!Command.Actor.IsNone())
    {
        Root->SetStringField(ActorKey, Command.Actor.ToString());
    }
    if (!Command.Key.IsNone())
    {
        Root->SetStringField(TKey, Command.Key.ToString());
    }
    if (!Command.Target.IsNone())
    {
        Root->SetStringField(TargetKey, Command.Target.ToString());
    }
    if (Command.Type == EAkUGCRpgNetCommandType::OrderMove)
    {
        Root->SetStringField(LocationKey, FString::Printf(TEXT("%s,%s,%s"),
            *Quantize(Command.Location.X), *Quantize(Command.Location.Y), *Quantize(Command.Location.Z)));
    }
    if (Command.Type == EAkUGCRpgNetCommandType::UseItem)
    {
        Root->SetNumberField(SlotKey, Command.Slot);
    }
    // Absent means false: only the odd case costs a field, which keeps every other command byte-identical.
    if (Command.Type == EAkUGCRpgNetCommandType::OrderMove && Command.bAttackMove)
    {
        Root->SetBoolField(AttackMoveKey, true);
    }
    if (!Command.ExtraUnits.IsEmpty())
    {
        TArray<TSharedPtr<FJsonValue>> Names;
        Names.Reserve(Command.ExtraUnits.Num());
        for (const FName& Unit : Command.ExtraUnits)
        {
            Names.Add(MakeShared<FJsonValueString>(Unit.ToString()));
        }
        Root->SetArrayField(UnitsKey, Names);
    }

    FString Text;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        if (Error)
        {
            *Error = TEXT("failed to serialize command");
        }
        return false;
    }
    if (Text.Len() > AkUGCRpgNetLimits::MaxCommandJsonBytes)
    {
        if (Error)
        {
            *Error = FString::Printf(TEXT("command exceeds %d bytes"), AkUGCRpgNetLimits::MaxCommandJsonBytes);
        }
        return false;
    }
    OutJson = MoveTemp(Text);
    return true;
}

bool FAkUGCRpgNetCommandCodec::Deserialize(const FString& Json, FAkUGCRpgNetCommand& OutCommand, FString* Error)
{
    auto Fail = [Error](const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    };

    if (Json.Len() > AkUGCRpgNetLimits::MaxCommandJsonBytes)
    {
        return Fail(FString::Printf(TEXT("command exceeds %d bytes"), AkUGCRpgNetLimits::MaxCommandJsonBytes));
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return Fail(TEXT("command is not valid JSON"));
    }
    FString Format;
    if (!Root->TryGetStringField(FormatKey, Format) || Format != AkUGCRpgNetLimits::CommandFormat)
    {
        return Fail(TEXT("command does not carry the RPG network format marker"));
    }
    double Version = 0.0;
    if (!Root->TryGetNumberField(VersionKey, Version)
        || FMath::RoundToInt(Version) != AkUGCRpgNetLimits::CommandFormatVersion)
    {
        return Fail(TEXT("command format version is not supported"));
    }

    FAkUGCRpgNetCommand Command;
    double Frame = 0.0;
    if (!Root->TryGetNumberField(FrameKey, Frame))
    {
        return Fail(TEXT("command has no frame"));
    }
    Command.Frame = FMath::RoundToInt(Frame);
    FString Player;
    if (!Root->TryGetStringField(PlayerKey, Player))
    {
        return Fail(TEXT("command has no player slot"));
    }
    Command.Player = FName(Player);
    FString TypeText;
    if (!Root->TryGetStringField(TypeKey, TypeText) || !TypeFromString(TypeText, Command.Type))
    {
        return Fail(TEXT("command has an unknown type"));
    }

    FString Actor;
    if (Root->TryGetStringField(ActorKey, Actor))
    {
        Command.Actor = FName(Actor);
    }
    FString Key;
    if (Root->TryGetStringField(TKey, Key))
    {
        Command.Key = FName(Key);
    }
    FString Target;
    if (Root->TryGetStringField(TargetKey, Target))
    {
        Command.Target = FName(Target);
    }
    FString Location;
    if (Root->TryGetStringField(LocationKey, Location))
    {
        TArray<FString> Parts;
        Location.ParseIntoArray(Parts, TEXT(","), true);
        if (Parts.Num() != 3
            || !Parts[0].IsNumeric() || !Parts[1].IsNumeric() || !Parts[2].IsNumeric())
        {
            return Fail(TEXT("order-move destination is not a quantized triple"));
        }
        Command.Location = FVector(
            FCString::Atoi(*Parts[0]) / 100.0,
            FCString::Atoi(*Parts[1]) / 100.0,
            FCString::Atoi(*Parts[2]) / 100.0);
    }
    double Slot = 0.0;
    if (Root->TryGetNumberField(SlotKey, Slot))
    {
        Command.Slot = FMath::RoundToInt(Slot);
    }
    const TArray<TSharedPtr<FJsonValue>>* ExtraUnits = nullptr;
    if (Root->TryGetArrayField(UnitsKey, ExtraUnits) && ExtraUnits)
    {
        for (const TSharedPtr<FJsonValue>& Entry : *ExtraUnits)
        {
            Command.ExtraUnits.Add(FName(*Entry->AsString()));
        }
    }
    bool bAttackMove = false;
    if (Root->TryGetBoolField(AttackMoveKey, bAttackMove))
    {
        // Only a move order can be an attack-move; anything else carrying the flag is refused by Validate.
        Command.bAttackMove = bAttackMove;
    }

    if (!Validate(Command, Error))
    {
        return false;
    }
    OutCommand = Command;
    return true;
}

FString FAkUGCRpgStateHasher::Describe(const FAkUGCRpgRuntime& Runtime)
{
    const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
    TArray<FString> Lines;
    Lines.Reserve(64);

    Lines.Add(TEXT("fmt=") + FString(AkUGCRpgNetLimits::CommandFormat)
        + FString::Printf(TEXT(" v%d"), AkUGCRpgNetLimits::CommandFormatVersion));
    Lines.Add(FString::Printf(TEXT("started=%d elapsed=%s kills=%d actions=%d timers=%d spawn=%d ground=%d"),
        Snapshot.bStarted ? 1 : 0, *Quantize(Snapshot.ElapsedGameSeconds), Snapshot.KillCount,
        Snapshot.ExecutedActions, Snapshot.TimerFirings, Snapshot.SpawnSerial, Snapshot.GroundSerial));

    // Maps are written sorted: TMap iteration order is bucket order, which is stable per run but must never be
    // part of a cross-peer hash.
    TArray<FName> VariableKeys;
    Snapshot.Variables.GetKeys(VariableKeys);
    VariableKeys.Sort(FNameLexicalLess());
    TArray<FString> VariableParts;
    for (const FName& VariableKey : VariableKeys)
    {
        VariableParts.Add(FString::Printf(TEXT("%s=%d"), *VariableKey.ToString(), Snapshot.Variables.FindRef(VariableKey)));
    }
    Lines.Add(TEXT("vars=") + FString::Join(VariableParts, TEXT(";")));

    TArray<FString> ArrayParts;
    for (const FAkUGCRpgVariableValues& Array : Snapshot.Arrays)
    {
        TArray<FString> Values;
        for (int32 Value : Array.Values)
        {
            Values.Add(FString::FromInt(Value));
        }
        ArrayParts.Add(Array.Id.ToString() + TEXT("[") + FString::Join(Values, TEXT(",")) + TEXT("]"));
    }
    Lines.Add(TEXT("arrays=") + FString::Join(ArrayParts, TEXT(";")));

    TArray<FString> InventoryParts;
    TArray<FName> ItemKeys;
    Snapshot.Inventory.GetKeys(ItemKeys);
    ItemKeys.Sort(FNameLexicalLess());
    for (const FName& ItemKey : ItemKeys)
    {
        InventoryParts.Add(FString::Printf(TEXT("%s=%d"), *ItemKey.ToString(), Snapshot.Inventory.FindRef(ItemKey)));
    }
    Lines.Add(TEXT("inv=") + FString::Join(InventoryParts, TEXT(";")));

    for (const FAkUGCRpgPlayerState& Player : Snapshot.Players)
    {
        Lines.Add(FString::Printf(TEXT("player=%s team=%d active=%d handicap=%s"),
            *Player.Id.ToString(), Player.Team, Player.bActive ? 1 : 0, *Quantize(Player.Handicap)));
    }

    for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
    {
        Lines.Add(FString::Printf(TEXT("unit=%s def=%s owner=%s alive=%d lv=%d xp=%s hp=%s mana=%s at=%s,%s,%s order=%d/%s auto=%d move=%d items=%d"),
            *Unit.Id.ToString(), *Unit.UnitId.ToString(), *Unit.Owner.ToString(), Unit.bAlive ? 1 : 0,
            Unit.Level, *Quantize(Unit.Experience),
            *Quantize(Unit.CurrentHealth), *Quantize(Unit.Mana),
            *Quantize(Unit.Location.X), *Quantize(Unit.Location.Y), *Quantize(Unit.Location.Z),
            static_cast<int32>(Unit.Order), *Unit.OrderTarget.ToString(), Unit.bAutoOrder ? 1 : 0,
            Unit.bAttackMove ? 1 : 0, Unit.Items.Num()));

        // Movement state the unit carries between frames. Leaving it out of the hash hid a divergence until it grew
        // large enough to move a position by one quantisation step - which is exactly how long it took to be noticed.
        TArray<FName> CooldownKeys;
        Unit.AbilityCooldowns.GetKeys(CooldownKeys);
        CooldownKeys.Sort(FNameLexicalLess());
        TArray<FString> CooldownParts;
        for (const FName& CooldownKey : CooldownKeys)
        {
            CooldownParts.Add(FString::Printf(TEXT("%s=%s"), *CooldownKey.ToString(),
                *Quantize(Unit.AbilityCooldowns.FindRef(CooldownKey))));
        }
        TArray<FString> BuffParts;
        for (const FAkUGCRpgBuffState& Buff : Unit.Buffs)
        {
            BuffParts.Add(FString::Printf(TEXT("%s:%s"), *Buff.BuffId.ToString(), *Quantize(Buff.Remaining)));
        }
        const FString NextWaypoint = Unit.Path.Num() > 0
            ? FString::Printf(TEXT("%s,%s,%s"), *Quantize(Unit.Path[0].X), *Quantize(Unit.Path[0].Y),
                *Quantize(Unit.Path[0].Z))
            : FString(TEXT("none"));
        Lines.Add(FString::Printf(TEXT("  where=%s,%s,%s leash=%s,%s,%s acd=%s death=%s cd=%s buffs=[%s] path=%d next=%s goal=%s,%s,%s planned=%d"),
            *Quantize(Unit.OrderLocation.X), *Quantize(Unit.OrderLocation.Y), *Quantize(Unit.OrderLocation.Z),
            *Quantize(Unit.LeashAnchor.X), *Quantize(Unit.LeashAnchor.Y), *Quantize(Unit.LeashAnchor.Z),
            *Quantize(Unit.AttackCooldownRemaining), *Quantize(Unit.DeathTime),
            *FString::Join(CooldownParts, TEXT(";")), *FString::Join(BuffParts, TEXT(";")),
            Unit.Path.Num(), *NextWaypoint,
            *Quantize(Unit.PathGoal.X), *Quantize(Unit.PathGoal.Y), *Quantize(Unit.PathGoal.Z),
            Unit.bPathPlanned ? 1 : 0));
    }

    for (const FAkUGCRpgDoodadState& Doodad : Snapshot.Doodads)
    {
        Lines.Add(FString::Printf(TEXT("doodad=%s hp=%s"), *Doodad.Id.ToString(), *Quantize(Doodad.Health)));
    }

    for (const FAkUGCRpgQuestProgress& Quest : Snapshot.Quests)
    {
        TArray<FString> Values;
        for (int32 Value : Quest.Objectives)
        {
            Values.Add(FString::FromInt(Value));
        }
        Lines.Add(FString::Printf(TEXT("quest=%s state=%d %s"), *Quest.QuestId.ToString(),
            static_cast<int32>(Quest.State), *FString::Join(Values, TEXT(","))));
    }

    // The random stream is part of the simulation, not an implementation detail: a peer that drew one number fewer
    // than the other diverges on the next roll, and nothing else in this text would say so.
    Lines.Add(FString::Printf(TEXT("rng=%d"), Snapshot.Random.GetCurrentSeed()));
    Lines.Add(FString::Printf(TEXT("ground-items=%d"), Snapshot.GroundItems.Num()));
    Lines.Add(TEXT("disabled-triggers=") + JoinNames(Snapshot.DisabledTriggers.Array()));

    return FString::Join(Lines, TEXT("\n"));
}

FString FAkUGCRpgStateHasher::Hash(const FAkUGCRpgRuntime& Runtime)
{
    return FAkUGCLogicPackHasher::Sha256Hex(Describe(Runtime));
}

bool FAkUGCRpgLockstepSession::Configure(const TArray<FName>& PlayerIds, int32 InFrameMilliseconds, FString* Error)
{
    auto Fail = [Error](const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    };

    Players.Reset();
    Pending.Reset();
    Frame = 0;
    FrameHash.Reset();
    bDesync = false;
    DesyncFrame = INDEX_NONE;
    DesyncDetail.Reset();

    if (PlayerIds.Num() == 0)
    {
        return Fail(TEXT("lockstep needs at least one player slot"));
    }
    if (PlayerIds.Num() > AkUGCRpgNetLimits::MaxPlayers)
    {
        return Fail(FString::Printf(TEXT("lockstep supports at most %d player slots"), AkUGCRpgNetLimits::MaxPlayers));
    }
    if (InFrameMilliseconds < AkUGCRpgNetLimits::MinFrameMilliseconds
        || InFrameMilliseconds > AkUGCRpgNetLimits::MaxFrameMilliseconds)
    {
        return Fail(FString::Printf(TEXT("frame length must be %d..%d ms"),
            AkUGCRpgNetLimits::MinFrameMilliseconds, AkUGCRpgNetLimits::MaxFrameMilliseconds));
    }
    for (const FName& Player : PlayerIds)
    {
        if (Player.IsNone() || Player.ToString().Len() > AkUGCRpgLimits::MaxIdLength)
        {
            return Fail(TEXT("player slot ids must be non-empty and short"));
        }
        if (Players.Contains(Player))
        {
            return Fail(FString::Printf(TEXT("player slot '%s' is listed twice"), *Player.ToString()));
        }
        Players.Add(Player);
    }

    FrameMilliseconds = InFrameMilliseconds;
    return true;
}

int32 FAkUGCRpgLockstepSession::SlotOf(FName Player) const
{
    return Players.IndexOfByKey(Player);
}

bool FAkUGCRpgLockstepSession::HasCommand(int32 InFrame, FName Player) const
{
    const int32 Slot = SlotOf(Player);
    if (Slot == INDEX_NONE)
    {
        return false;
    }
    const TArray<TOptional<FAkUGCRpgNetCommand>>* Commands = Pending.Find(InFrame);
    return Commands && Commands->IsValidIndex(Slot) && (*Commands)[Slot].IsSet();
}

TArray<FName> FAkUGCRpgLockstepSession::WaitingFor(int32 InFrame) const
{
    TArray<FName> Missing;
    for (const FName& Player : Players)
    {
        if (!HasCommand(InFrame, Player))
        {
            Missing.Add(Player);
        }
    }
    return Missing;
}

int32 FAkUGCRpgLockstepSession::CountReadyFrames() const
{
    int32 Ready = 0;
    for (const TPair<int32, TArray<TOptional<FAkUGCRpgNetCommand>>>& Pair : Pending)
    {
        if (Pair.Key < Frame)
        {
            continue;
        }
        bool bComplete = true;
        for (const TOptional<FAkUGCRpgNetCommand>& Command : Pair.Value)
        {
            if (!Command.IsSet())
            {
                bComplete = false;
                break;
            }
        }
        if (bComplete && Pair.Value.Num() == Players.Num())
        {
            ++Ready;
        }
    }
    return Ready;
}

int32 FAkUGCRpgLockstepSession::CountBufferedCommands() const
{
    int32 Count = 0;
    for (const TPair<int32, TArray<TOptional<FAkUGCRpgNetCommand>>>& Pair : Pending)
    {
        for (const TOptional<FAkUGCRpgNetCommand>& Command : Pair.Value)
        {
            if (Command.IsSet())
            {
                ++Count;
            }
        }
    }
    return Count;
}

bool FAkUGCRpgLockstepSession::GetFrameCommands(int32 InFrame, TArray<FAkUGCRpgNetCommand>& OutCommands,
    FString* Error) const
{
    if (!IsConfigured())
    {
        Fail(Error, TEXT("lockstep session is not configured"));
        return false;
    }
    const TArray<TOptional<FAkUGCRpgNetCommand>>* FrameCommands = Pending.Find(InFrame);
    if (!FrameCommands || FrameCommands->Num() != Players.Num())
    {
        Fail(Error, FString::Printf(TEXT("frame %d has no commands buffered"), InFrame));
        return false;
    }
    OutCommands.Reset(Players.Num());
    for (int32 Index = 0; Index < FrameCommands->Num(); ++Index)
    {
        const TOptional<FAkUGCRpgNetCommand>& Command = (*FrameCommands)[Index];
        if (!Command.IsSet())
        {
            Fail(Error, FString::Printf(TEXT("frame %d is still waiting for slot '%s'"),
                InFrame, *Players[Index].ToString()));
            return false;
        }
        OutCommands.Add(Command.GetValue());
    }
    return true;
}

void FAkUGCRpgLockstepSession::Fail(FString* Error, const FString& Message) const
{
    if (Error)
    {
        *Error = Message;
    }
}

bool FAkUGCRpgLockstepSession::Submit(const FString& CommandJson, FString* Error)
{
    FAkUGCRpgNetCommand Command;
    if (!FAkUGCRpgNetCommandCodec::Deserialize(CommandJson, Command, Error))
    {
        return false;
    }
    return SubmitCommand(Command, Error);
}

bool FAkUGCRpgLockstepSession::AdoptState(int32 InFrame, const FString& InHash, FString* Error)
{
    if (!IsConfigured())
    {
        Fail(Error, TEXT("lockstep session is not configured"));
        return false;
    }
    if (InFrame < 0)
    {
        Fail(Error, FString::Printf(TEXT("cannot adopt a state from frame %d"), InFrame));
        return false;
    }
    if (InHash.Len() != 64)
    {
        Fail(Error, TEXT("adopted state hash is not a sha-256 hex digest"));
        return false;
    }
    // Buffered commands belong to a candidate history that no longer applies: the adopter starts at InFrame + 1.
    Pending.Reset();
    Frame = InFrame + 1;
    FrameHash = InHash;
    bDesync = false;
    DesyncFrame = INDEX_NONE;
    DesyncDetail.Reset();
    RejectedCommands = 0;
    LastRejectedReason.Reset();
    return true;
}

bool FAkUGCRpgLockstepSession::SubmitCommand(const FAkUGCRpgNetCommand& Command, FString* Error)
{
    if (!IsConfigured())
    {
        Fail(Error, TEXT("lockstep session is not configured"));
        return false;
    }
    if (bDesync)
    {
        Fail(Error, FString::Printf(TEXT("frame %d already desynced; this match cannot continue"), DesyncFrame));
        return false;
    }
    if (!FAkUGCRpgNetCommandCodec::Validate(Command, Error))
    {
        return false;
    }
    const int32 Slot = SlotOf(Command.Player);
    if (Slot == INDEX_NONE)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is not a slot of this session"), *Command.Player.ToString()));
        return false;
    }
    if (Command.Frame < Frame)
    {
        Fail(Error, FString::Printf(TEXT("frame %d is already history (simulation is at frame %d)"),
            Command.Frame, Frame));
        return false;
    }
    if (Command.Frame > Frame + AkUGCRpgNetLimits::MaxFrameLag)
    {
        Fail(Error, FString::Printf(TEXT("frame %d is more than %d frames ahead of the simulation (frame %d)"),
            Command.Frame, AkUGCRpgNetLimits::MaxFrameLag, Frame));
        return false;
    }
    if (HasCommand(Command.Frame, Command.Player))
    {
        Fail(Error, FString::Printf(TEXT("slot '%s' already submitted a command for frame %d"),
            *Command.Player.ToString(), Command.Frame));
        return false;
    }
    if (CountBufferedCommands() >= AkUGCRpgNetLimits::MaxQueuedCommands)
    {
        Fail(Error, FString::Printf(TEXT("command buffer is full (%d)"), AkUGCRpgNetLimits::MaxQueuedCommands));
        return false;
    }

    TArray<TOptional<FAkUGCRpgNetCommand>>& FrameCommands = Pending.FindOrAdd(Command.Frame);
    if (FrameCommands.Num() < Players.Num())
    {
        FrameCommands.SetNum(Players.Num());
    }
    // Stored in wire precision: the author applies the same number the peers will decode, otherwise the two worlds
    // steer towards targets a hundredth apart and drift until the hash notices.
    FAkUGCRpgNetCommand Stored = Command;
    FAkUGCRpgNetCommandCodec::Canonicalize(Stored);
    FrameCommands[Slot] = Stored;
    return true;
}

bool FAkUGCRpgLockstepSession::QueueLocal(FName Player, EAkUGCRpgNetCommandType Type, FName Actor, FName Key,
    FName Target, FVector Location, int32 Slot, FString* Error)
{
    if (!IsConfigured())
    {
        Fail(Error, TEXT("lockstep session is not configured"));
        return false;
    }
    const int32 PlayerSlot = SlotOf(Player);
    if (PlayerSlot == INDEX_NONE)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is not a slot of this session"), *Player.ToString()));
        return false;
    }
    int32 Target2 = Frame;
    while (HasCommand(Target2, Player))
    {
        ++Target2;
    }
    if (Target2 > Frame + AkUGCRpgNetLimits::MaxFrameLag)
    {
        Fail(Error, FString::Printf(TEXT("slot '%s' is already queued %d frames ahead"),
            *Player.ToString(), AkUGCRpgNetLimits::MaxFrameLag));
        return false;
    }

    FAkUGCRpgNetCommand Command;
    Command.Frame = Target2;
    Command.Player = Player;
    Command.Type = Type;
    Command.Actor = Actor;
    Command.Key = Key;
    Command.Target = Target;
    Command.Location = Location;
    Command.Slot = Slot;
    return SubmitCommand(Command, Error);
}

bool FAkUGCRpgLockstepSession::Idle(FName Player, FString* Error)
{
    if (!IsConfigured())
    {
        Fail(Error, TEXT("lockstep session is not configured"));
        return false;
    }
    if (SlotOf(Player) == INDEX_NONE)
    {
        Fail(Error, FString::Printf(TEXT("'%s' is not a slot of this session"), *Player.ToString()));
        return false;
    }
    int32 Frontier = Frame;
    for (const TPair<int32, TArray<TOptional<FAkUGCRpgNetCommand>>>& Pair : Pending)
    {
        Frontier = FMath::Max(Frontier, Pair.Key);
    }
    for (int32 InFrame = Frame; InFrame <= Frontier; ++InFrame)
    {
        if (HasCommand(InFrame, Player))
        {
            continue;
        }
        FAkUGCRpgNetCommand Command;
        Command.Frame = InFrame;
        Command.Player = Player;
        Command.Type = EAkUGCRpgNetCommandType::NoOp;
        if (!SubmitCommand(Command, Error))
        {
            return false;
        }
    }
    return true;
}

bool FAkUGCRpgLockstepSession::Check(FAkUGCRpgRuntime& Runtime, const FAkUGCRpgNetCommand& Command,
    FString* Error, bool* bOwnershipViolation) const
{
    if (bOwnershipViolation)
    {
        *bOwnershipViolation = false;
    }
    const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
    if (Command.Type == EAkUGCRpgNetCommandType::NoOp)
    {
        return true;
    }
    if (Command.Type == EAkUGCRpgNetCommandType::DialogButton)
    {
        // A dialog is shared work state, but only the clicking slot may claim the click.
        if (Command.Actor != Command.Player)
        {
            if (bOwnershipViolation) { *bOwnershipViolation = true; }
            Fail(Error, FString::Printf(TEXT("slot '%s' cannot click for '%s'"),
                *Command.Player.ToString(), *Command.Actor.ToString()));
            return false;
        }
        return true;
    }

    // A shared order is checked for every unit it names: one sloppy extra must not slip past authority.
    for (const FName& Named : Command.AllUnits())
    {
        const FAkUGCRpgUnitState* Named2 = Snapshot.Units.FindByPredicate(
            [Named](const FAkUGCRpgUnitState& Candidate) { return Candidate.Id == Named; });
        if (!Named2)
        {
            Fail(Error, FString::Printf(TEXT("unit '%s' does not exist"), *Named.ToString()));
            return false;
        }
        if (!Named2->bAlive)
        {
            Fail(Error, FString::Printf(TEXT("unit '%s' is not alive"), *Named.ToString()));
            return false;
        }
        if (Snapshot.Players.Num() > 0 && Runtime.GetUnitOwner(Named) != Command.Player)
        {
            if (bOwnershipViolation) { *bOwnershipViolation = true; }
            Fail(Error, FString::Printf(TEXT("unit '%s' belongs to '%s', not '%s'"), *Named.ToString(),
                *Runtime.GetUnitOwner(Named).ToString(), *Command.Player.ToString()));
            return false;
        }
    }

    const FAkUGCRpgUnitState* Unit = Snapshot.Units.FindByPredicate(
        [&Command](const FAkUGCRpgUnitState& Candidate) { return Candidate.Id == Command.Actor; });
    if (!Unit)
    {
        Fail(Error, FString::Printf(TEXT("unit '%s' does not exist"), *Command.Actor.ToString()));
        return false;
    }
    if (!Unit->bAlive)
    {
        Fail(Error, FString::Printf(TEXT("unit '%s' is not alive"), *Command.Actor.ToString()));
        return false;
    }
    if (Command.Type == EAkUGCRpgNetCommandType::Interact || Command.Type == EAkUGCRpgNetCommandType::Attack)
    {
        const bool bIsUnit = Snapshot.Units.ContainsByPredicate(
            [&Command](const FAkUGCRpgUnitState& Candidate) { return Candidate.Id == Command.Target; });
        const bool bIsDoodad = Snapshot.Doodads.ContainsByPredicate(
            [&Command](const FAkUGCRpgDoodadState& Candidate) { return Candidate.Id == Command.Target; });
        if (!bIsUnit && !bIsDoodad)
        {
            Fail(Error, FString::Printf(TEXT("'%s' is not an interactable entity"), *Command.Target.ToString()));
            return false;
        }
    }
    return true;
}

bool FAkUGCRpgLockstepSession::Apply(FAkUGCRpgRuntime& Runtime, const FAkUGCRpgNetCommand& Command,
    FString* Error) const
{
    switch (Command.Type)
    {
    case EAkUGCRpgNetCommandType::NoOp:
        return true;
    case EAkUGCRpgNetCommandType::OrderMove:
    {
        // One command, one selection: every unit named gets the same order in the same frame, spread around the point so
        // a group walks as a block instead of piling onto one spot. The layout is computed here, from the command and
        // nothing else, so every peer produces the same formation.
        const TArray<FName> Units = Command.AllUnits();
        // The step comes from what the group is (bodies and ranges) and shrinks to the ground around the target.
        const FAkUGCRpgDocument& Document = Runtime.GetDocument();
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        double Step = AkUGCRpgFormationLimits::MinSpacing;
        for (const FName& Unit : Units)
        {
            const FAkUGCRpgUnitState* State = Snapshot.Units.FindByPredicate(
                [&Unit](const FAkUGCRpgUnitState& Candidate) { return Candidate.Id == Unit; });
            const FAkUGCRpgUnitDefinition* Definition = State
                ? Document.Units.FindByPredicate([State](const FAkUGCRpgUnitDefinition& D)
                    { return D.Id == State->UnitId; })
                : nullptr;
            if (Definition)
            {
                Step = FMath::Max(Step, FAkUGCRpgFormation::SpacingFor(Definition->BodyRadius, Definition->AttackRange));
            }
        }
        // Available ground: a target inside a region is limited by that region's edge, elsewhere the default radius.
        double Available = AkUGCRpgFormationLimits::DefaultRadius;
        for (const FAkUGCRpgRegionDefinition& Region : Document.Regions)
        {
            const double Dx = FMath::Abs(Command.Location.X - Region.Center.X);
            const double Dy = FMath::Abs(Command.Location.Y - Region.Center.Y);
            if (Dx > Region.Extent.X || Dy > Region.Extent.Y) { continue; }
            const double Room = FMath::Min(Region.Extent.X - Dx, Region.Extent.Y - Dy);
            Available = FMath::Min(Available, FMath::Max(AkUGCRpgFormationLimits::MinShrunkSpacing, Room));
        }
        TArray<FVector> Points;
        FAkUGCRpgFormation::Spread(Units.Num(), Command.Location, Step, Available, Points);
        for (int32 Index = 0; Index < Units.Num(); ++Index)
        {
            const FVector Destination = Points.IsValidIndex(Index) ? Points[Index] : Command.Location;
            if (Runtime.OrderMove(Units[Index], Destination, Error, Command.bAttackMove))
            {
                continue;
            }
            // A slot can land on a wall or outside the map; that unit falls back to the point everyone was sent to,
            // which is what a player would expect from "go there" rather than from a failed frame.
            if (!Runtime.OrderMove(Units[Index], Command.Location, Error, Command.bAttackMove)) { return false; }
        }
        return true;
    }
    case EAkUGCRpgNetCommandType::CastAbility:
        return Runtime.CastAbility(Command.Actor, Command.Key, Command.Target, Error);
    case EAkUGCRpgNetCommandType::UseItem:
        return Runtime.UseItem(Command.Actor, Command.Slot, Command.Target, Error);
    case EAkUGCRpgNetCommandType::Interact:
    {
        for (const FName& Unit : Command.AllUnits())
        {
            if (!Runtime.Dispatch(EAkUGCRpgEventType::Interact, Command.Target, Unit, Error)) { return false; }
        }
        return true;
    }
    case EAkUGCRpgNetCommandType::DialogButton:
        return Runtime.ClickDialogButton(Command.Key, Command.Target, Error);
    case EAkUGCRpgNetCommandType::Attack:
    {
        for (const FName& Unit : Command.AllUnits())
        {
            if (!Runtime.Attack(Unit, Command.Target, Error)) { return false; }
        }
        return true;
    }
    }
    Fail(Error, TEXT("unknown command type"));
    return false;
}

bool FAkUGCRpgLockstepSession::Advance(FAkUGCRpgRuntime& Runtime, FString* Error,
    TArray<FAkUGCRpgNetCommand>* OutApplied)
{
    if (!IsConfigured())
    {
        Fail(Error, TEXT("lockstep session is not configured"));
        return false;
    }
    if (bDesync)
    {
        Fail(Error, FString::Printf(TEXT("frame %d desynced; this match is over"), DesyncFrame));
        return false;
    }

    const TArray<FName> Missing = WaitingFor(Frame);
    if (Missing.Num() > 0)
    {
        Fail(Error, FString::Printf(TEXT("frame %d is waiting for: %s"), Frame, *JoinNames(Missing)));
        return false;
    }
    const TArray<TOptional<FAkUGCRpgNetCommand>>* Commands = Pending.Find(Frame);
    if (!Commands || Commands->Num() != Players.Num())
    {
        Fail(Error, FString::Printf(TEXT("frame %d has no command list"), Frame));
        return false;
    }

    // Two phases: check every command first, so a rejected frame never leaves the simulation half-applied. An
    // *invalid* command, however, is the peer's problem, not the room's: war3 drops a bad order and keeps the match
    // running. Failing the whole frame here used to stall every peer because one player pressed attack twice.
    TArray<FAkUGCRpgNetCommand> Runnable;
    Runnable.Reserve(Commands->Num());
    for (const TOptional<FAkUGCRpgNetCommand>& Entry : *Commands)
    {
        if (!Entry.IsSet())
        {
            Fail(Error, FString::Printf(TEXT("frame %d has a gap"), Frame));
            return false;
        }
        FString Reason;
        bool bOwnershipViolation = false;
        if (Check(Runtime, Entry.GetValue(), &Reason, &bOwnershipViolation))
        {
            Runnable.Add(Entry.GetValue());
            continue;
        }
        if (bOwnershipViolation)
        {
            // Authority is not negotiable: a command that tries to drive somebody else's unit still fails the frame.
            Fail(Error, Reason);
            return false;
        }
        // Demote to NoOp: the slot still ran, the intent did not. The reason is reported once per frame at most.
        FAkUGCRpgNetCommand NoOp;
        NoOp.Frame = Entry.GetValue().Frame;
        NoOp.Player = Entry.GetValue().Player;
        Runnable.Add(NoOp);
        ++RejectedCommands;
        LastRejectedReason = Reason;
    }

    const int32 FrameToRun = Frame;
    for (int32 Index = 0; Index < Runnable.Num(); ++Index)
    {
        const FAkUGCRpgNetCommand& Command = Runnable[Index];
        if (Apply(Runtime, Command, Error))
        {
            continue;
        }
        // The command validated but the runtime still refused it (an attack that went on cooldown between the check
        // and the run, a target that died to an earlier command in the same frame). Every one of those refusals happens
        // before the runtime mutates anything, so continuing is safe - and failing the frame here would stop the clock
        // for every peer because one player sent an order that had just become invalid.
        ++RejectedCommands;
        LastRejectedReason = *Error;
        // ...and it is demoted in the record too: `OutApplied` is what the room broadcasts, so a command that the
        // runtime refused must not be replayed on the peers as if it had run.
        FAkUGCRpgNetCommand NoOp;
        NoOp.Frame = Command.Frame;
        NoOp.Player = Command.Player;
        Runnable[Index] = NoOp;
    }
    if (OutApplied)
    {
        // The demoted list, not the submitted one: a peer that applied the original would run a different world.
        *OutApplied = Runnable;
    }
    if (!Runtime.AdvanceTime(GetFrameSeconds(), Error))
    {
        return false;
    }
    // The counter moves only once the frame really ran. Bumping it first meant a failure in Apply/AdvanceTime left the
    // session one frame ahead of anything that was ever released - the host's meter read frame=124 released=120, the
    // missing frames never reached the peers, and the recorder's frame list became non-contiguous.
    Pending.Remove(FrameToRun);
    Frame = FrameToRun + 1;
    FrameHash = FAkUGCRpgStateHasher::Hash(Runtime);
    DumpFrameForDiagnosis(FrameToRun, Runnable, Runtime);
    return true;
}

void FAkUGCRpgLockstepSession::DumpFrameForDiagnosis(int32 CompletedFrame,
    const TArray<FAkUGCRpgNetCommand>& Applied, const FAkUGCRpgRuntime& Runtime)
{
    // `-RpgDumpFrame=N` prints the canonical state after frame N on every peer, so a desync report can be diagnosed
    // by diffing the two logs instead of guessing which subsystem diverged.
    static const int32 DumpFrom = []()
    {
        int32 Value = INDEX_NONE;
        FParse::Value(FCommandLine::Get(), TEXT("RpgDumpFrame="), Value);
        return Value;
    }();
    static const int32 DumpTo = []()
    {
        int32 Value = INDEX_NONE;
        FParse::Value(FCommandLine::Get(), TEXT("RpgDumpUntil="), Value);
        return Value == INDEX_NONE ? TNumericLimits<int32>::Max() : Value;
    }();
    if (DumpFrom == INDEX_NONE || CompletedFrame < DumpFrom || CompletedFrame > DumpTo)
    {
        return;
    }
    TArray<FString> Parts;
    for (const FAkUGCRpgNetCommand& Command : Applied)
    {
        Parts.Add(FString::Printf(TEXT("%s:%s:%s>%s"), *Command.Player.ToString(),
            *FAkUGCRpgNetCommandCodec::TypeToString(Command.Type), *Command.Actor.ToString(),
            *Command.Target.ToString()));
    }
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] DUMP frame=%d hash=%s commands=[%s]"),
        CompletedFrame, *FAkUGCRpgStateHasher::Hash(Runtime), *FString::Join(Parts, TEXT(" ")));
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] STATE %s"), *FAkUGCRpgStateHasher::Describe(Runtime));
}

bool FAkUGCRpgLockstepSession::CompareRemoteHash(int32 RemoteFrame, const FString& RemoteHash, FString* Error)
{
    if (RemoteFrame != Frame - 1 || FrameHash.IsEmpty())
    {
        Fail(Error, FString::Printf(TEXT("no local hash for frame %d (local simulation is at frame %d)"),
            RemoteFrame, Frame));
        return false;
    }
    if (RemoteHash == FrameHash)
    {
        return true;
    }
    bDesync = true;
    DesyncFrame = RemoteFrame;
    DesyncDetail = FString::Printf(TEXT("frame %d: local %s, remote %s"), RemoteFrame, *FrameHash, *RemoteHash);
    Fail(Error, DesyncDetail);
    return false;
}
