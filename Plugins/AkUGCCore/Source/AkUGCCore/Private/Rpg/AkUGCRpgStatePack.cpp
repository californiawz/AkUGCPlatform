#include "Rpg/AkUGCRpgStatePack.h"

#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
    const TCHAR* const FormatKey = TEXT("format");
    const TCHAR* const VersionKey = TEXT("version");
    const TCHAR* const FrameKey = TEXT("frame");
    const TCHAR* const HashKey = TEXT("state");
    const TCHAR* const PayloadKey = TEXT("bytes");

    bool Fail(FString* Error, const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    }

    /** A hostile or truncated pack must not be able to ask for a huge allocation; the cap is per container. */
    constexpr int32 MaxPackElements = 200000;

    /** One element writer/reader per struct, so an array of them crosses the wire field by field. */
    template <typename T>
    void StreamStructArray(FArchive& Ar, TArray<T>& Array, void (*Element)(FArchive&, T&))
    {
        int32 Count = Array.Num();
        Ar << Count;
        if (Ar.IsLoading())
        {
            if (Count < 0 || Count > MaxPackElements)
            {
                Count = 0;
            }
            Array.SetNum(Count);
        }
        for (int32 Index = 0; Index < Count && Index < Array.Num(); ++Index)
        {
            Element(Ar, Array[Index]);
        }
    }

    /** Enums cross the wire as their numeric value; the wire is between two builds of the same enum. */
    void StreamEnum(FArchive& Ar, uint8& Value)
    {
        Ar << Value;
    }

    void StreamVariableValues(FArchive& Ar, FAkUGCRpgVariableValues& Value);

    void StreamBuff(FArchive& Ar, FAkUGCRpgBuffState& Value)
    {
        Ar << Value.BuffId;
        Ar << Value.Remaining;
    }

    void StreamGroundItem(FArchive& Ar, FAkUGCRpgGroundItem& Value)
    {
        Ar << Value.Id;
        Ar << Value.ItemId;
        Ar << Value.Location;
    }

    void StreamPlayer(FArchive& Ar, FAkUGCRpgPlayerState& Value)
    {
        Ar << Value.Id;
        Ar << Value.Team;
        Ar << Value.bActive;
        Ar << Value.Handicap;
    }

    void StreamUnit(FArchive& Ar, FAkUGCRpgUnitState& Value)
    {
        Ar << Value.Id;
        Ar << Value.UnitId;
        Ar << Value.Owner;
        Ar << Value.Location;
        Ar << Value.CurrentHealth;
        Ar << Value.MaximumHealth;
        Ar << Value.bAlive;
        Ar << Value.HomeLocation;
        Ar << Value.bSpawned;
        uint8 Order = static_cast<uint8>(Value.Order);
        StreamEnum(Ar, Order);
        Value.Order = static_cast<EAkUGCRpgUnitOrder>(Order);
        Ar << Value.OrderTarget;
        Ar << Value.OrderLocation;
        Ar << Value.bAutoOrder;
        Ar << Value.bAttackMove;
        Ar << Value.LeashAnchor;
        Ar << Value.AttackCooldownRemaining;
        Ar << Value.DeathTime;
        Ar << Value.Mana;
        Ar << Value.MaximumMana;
        Ar << Value.AbilityCooldowns;
        StreamStructArray(Ar, Value.Buffs, StreamBuff);
        Ar << Value.Items;
        Ar << Value.Path;
        Ar << Value.PathGoal;
        Ar << Value.bPathPlanned;
    }

    void StreamDoodad(FArchive& Ar, FAkUGCRpgDoodadState& Value)
    {
        Ar << Value.Id;
        Ar << Value.Health;
        Ar << Value.bDestroyed;
    }

    void StreamVariableValues(FArchive& Ar, FAkUGCRpgVariableValues& Value)
    {
        Ar << Value.Id;
        Ar << Value.Values;
    }

    void StreamScope(FArchive& Ar, FAkUGCRpgScope& Value)
    {
        Ar << Value.TriggerId;
        StreamStructArray(Ar, Value.Locals, StreamVariableValues);
    }

    void StreamQuest(FArchive& Ar, FAkUGCRpgQuestProgress& Value)
    {
        Ar << Value.QuestId;
        uint8 State = static_cast<uint8>(Value.State);
        StreamEnum(Ar, State);
        Value.State = static_cast<EAkUGCRpgQuestState>(State);
        Ar << Value.Objectives;
    }

    void StreamDialogButton(FArchive& Ar, FAkUGCRpgDialogButtonState& Value)
    {
        Ar << Value.ButtonId;
        Ar << Value.bEnabled;
        Ar << Value.Clicks;
    }

    void StreamDialog(FArchive& Ar, FAkUGCRpgDialogState& Value)
    {
        Ar << Value.DialogId;
        Ar << Value.bVisible;
        StreamStructArray(Ar, Value.Buttons, StreamDialogButton);
    }

    void StreamSoundEvent(FArchive& Ar, FAkUGCRpgSoundEvent& Value)
    {
        Ar << Value.Id;
        Ar << Value.Source;
        Ar << Value.Location;
        Ar << Value.Volume;
        Ar << Value.Pitch;
        Ar << Value.bLoop;
        Ar << Value.b3D;
    }

    void StreamCombatEvent(FArchive& Ar, FAkUGCRpgCombatEvent& Value)
    {
        uint8 Type = static_cast<uint8>(Value.Type);
        StreamEnum(Ar, Type);
        Value.Type = static_cast<EAkUGCRpgCombatEventType>(Type);
        Ar << Value.Source;
        Ar << Value.Target;
        Ar << Value.Ability;
        Ar << Value.Sequence;
        Ar << Value.TimeSeconds;
    }
}

bool FAkUGCRpgStateCodec::RestoreRandom(FRandomStream& Stream, int32 InitialSeed, int32 CurrentSeed,
    FString* Error)
{
    Stream.Initialize(InitialSeed);
    if (Stream.GetCurrentSeed() == CurrentSeed)
    {
        return true;
    }
    // Walk the stream with the engine's own mutation until it reaches the sender's position. A frame consumes at most
    // a handful of draws, so the cap only ever fires on a corrupt or hostile pack.
    for (int32 Draw = 0; Draw < AkUGCRpgStateLimits::MaxRandomRestoreDraws; ++Draw)
    {
        Stream.GetUnsignedInt();
        if (Stream.GetCurrentSeed() == CurrentSeed)
        {
            return true;
        }
    }
    return Fail(Error, FString::Printf(
        TEXT("state pack random stream is unreachable from seed %d within %d draws"), InitialSeed,
        AkUGCRpgStateLimits::MaxRandomRestoreDraws));
}

void FAkUGCRpgStateCodec::Stream(FArchive& Ar, FAkUGCRpgSnapshot& State)
{
    Ar << State.Variables;
    StreamStructArray(Ar, State.Arrays, StreamVariableValues);
    StreamStructArray(Ar, State.Scopes, StreamScope);
    Ar << State.Inventory;
    StreamStructArray(Ar, State.Units, StreamUnit);
    StreamStructArray(Ar, State.Players, StreamPlayer);
    Ar << State.LocalPlayer;
    Ar << State.Messages;
    StreamStructArray(Ar, State.SoundEvents, StreamSoundEvent);
    StreamStructArray(Ar, State.CombatEvents, StreamCombatEvent);
    Ar << State.CombatEventSequence;
    Ar << State.ExecutedActions;
    Ar << State.KillCount;
    Ar << State.bStarted;
    Ar << State.ElapsedGameSeconds;
    Ar << State.TimerFirings;
    Ar << State.DisabledTriggers;
    Ar << State.TimerDueTimes;
    Ar << State.SpawnSerial;
    StreamStructArray(Ar, State.GroundItems, StreamGroundItem);
    Ar << State.GroundSerial;
    StreamStructArray(Ar, State.Quests, StreamQuest);
    StreamStructArray(Ar, State.Doodads, StreamDoodad);
    StreamStructArray(Ar, State.Dialogs, StreamDialog);
    // DebugTrace is a debugger artefact, never part of the simulation: it is deliberately not streamed.

    // The random stream is streamed as its two seeds and rebuilt by walking, because FRandomStream has no seed setter.
    int32 InitialSeed = State.Random.GetInitialSeed();
    int32 CurrentSeed = State.Random.GetCurrentSeed();
    Ar << InitialSeed;
    Ar << CurrentSeed;
    if (Ar.IsLoading())
    {
        FString RandomError;
        if (!RestoreRandom(State.Random, InitialSeed, CurrentSeed, &RandomError))
        {
            // A corrupt stream cannot be repaired; leaving the fresh seed in place is the honest outcome and the
            // caller's hash check will refuse the pack.
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgStatePack] %s"), *RandomError);
        }
    }

    Ar << State.RegionMembership;
}

bool FAkUGCRpgStateCodec::Encode(const FAkUGCRpgSnapshot& Snapshot, TArray<uint8>& OutBytes, FString* Error)
{
    OutBytes.Reset();
    FMemoryWriter Writer(OutBytes, /*bIsPersistent*/ true);
    FAkUGCRpgSnapshot Copy = Snapshot;
    Stream(Writer, Copy);
    if (OutBytes.Num() <= 0)
    {
        return Fail(Error, TEXT("state pack encoded to nothing"));
    }
    return true;
}

bool FAkUGCRpgStateCodec::Decode(const TArray<uint8>& Bytes, FAkUGCRpgSnapshot& Out, FString* Error)
{
    if (Bytes.Num() <= 0)
    {
        return Fail(Error, TEXT("state pack is empty"));
    }
    FMemoryReader Reader(Bytes, /*bIsPersistent*/ true);
    FAkUGCRpgSnapshot Loaded;
    Stream(Reader, Loaded);
    if (Reader.Tell() != Bytes.Num())
    {
        return Fail(Error, FString::Printf(TEXT("state pack has %d trailing byte(s)"),
            Bytes.Num() - static_cast<int32>(Reader.Tell())));
    }
    if (!Loaded.bStarted || !FMath::IsFinite(Loaded.ElapsedGameSeconds) || Loaded.ElapsedGameSeconds < 0.0)
    {
        return Fail(Error, TEXT("state pack is not a running world"));
    }
    Out = MoveTemp(Loaded);
    return true;
}

bool FAkUGCRpgStatePack::IsValid(FString* Error) const
{
    if (Frame < 0)
    {
        return Fail(Error, TEXT("state pack has a negative frame"));
    }
    if (Hash.Len() != 64)
    {
        return Fail(Error, TEXT("state pack hash is not a sha-256 hex digest"));
    }
    for (const TCHAR Character : Hash)
    {
        if (!FChar::IsHexDigit(Character) || FChar::IsUpper(Character))
        {
            return Fail(Error, TEXT("state pack hash is not lowercase hex"));
        }
    }
    if (State.Num() <= 0)
    {
        return Fail(Error, TEXT("state pack carries no state"));
    }
    return true;
}

bool FAkUGCRpgStatePack::Serialize(const FAkUGCRpgStatePack& In, FString& OutJson, FString* Error)
{
    if (!In.IsValid(Error))
    {
        return false;
    }
    const FString Payload = FBase64::Encode(In.State);
    if (Payload.Len() > AkUGCRpgStateLimits::MaxStateCharacters)
    {
        return Fail(Error, FString::Printf(TEXT("state pack is %d characters, over the %d budget"),
            Payload.Len(), static_cast<int32>(AkUGCRpgStateLimits::MaxStateCharacters)));
    }
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(FormatKey, AkUGCRpgStateLimits::Format);
    Root->SetNumberField(VersionKey, AkUGCRpgStateLimits::FormatVersion);
    Root->SetNumberField(FrameKey, In.Frame);
    Root->SetStringField(HashKey, In.Hash);
    Root->SetStringField(PayloadKey, Payload);
    OutJson.Reset();
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        return Fail(Error, TEXT("state pack could not be serialised"));
    }
    return true;
}

bool FAkUGCRpgStatePack::Deserialize(const FString& Json, FAkUGCRpgStatePack& Out, FString* Error)
{
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return Fail(Error, TEXT("state pack is not valid JSON"));
    }
    FString Format;
    if (!Root->TryGetStringField(FormatKey, Format) || Format != AkUGCRpgStateLimits::Format)
    {
        return Fail(Error, TEXT("state pack format marker is missing"));
    }
    int32 Version = 0;
    if (!Root->TryGetNumberField(VersionKey, Version) || Version != AkUGCRpgStateLimits::FormatVersion)
    {
        return Fail(Error, FString::Printf(TEXT("state pack version %d is not supported"), Version));
    }
    FAkUGCRpgStatePack Loaded;
    if (!Root->TryGetNumberField(FrameKey, Loaded.Frame))
    {
        return Fail(Error, TEXT("state pack has no frame"));
    }
    if (!Root->TryGetStringField(HashKey, Loaded.Hash))
    {
        return Fail(Error, TEXT("state pack has no hash"));
    }
    FString Payload;
    if (!Root->TryGetStringField(PayloadKey, Payload))
    {
        return Fail(Error, TEXT("state pack has no payload"));
    }
    if (Payload.Len() > AkUGCRpgStateLimits::MaxStateCharacters)
    {
        return Fail(Error, FString::Printf(TEXT("state pack payload is %d characters, over the %d budget"),
            Payload.Len(), static_cast<int32>(AkUGCRpgStateLimits::MaxStateCharacters)));
    }
    if (!FBase64::Decode(Payload, Loaded.State))
    {
        return Fail(Error, TEXT("state pack payload is not base64"));
    }
    if (!Loaded.IsValid(Error))
    {
        return false;
    }
    Out = MoveTemp(Loaded);
    return true;
}
