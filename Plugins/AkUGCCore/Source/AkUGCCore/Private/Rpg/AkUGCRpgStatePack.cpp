#include "Rpg/AkUGCRpgStatePack.h"

#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
    const TCHAR* const StatePackFormatKey = TEXT("format");
    const TCHAR* const StatePackVersionKey = TEXT("version");
    const TCHAR* const StatePackFrameKey = TEXT("frame");
    const TCHAR* const StatePackHashKey = TEXT("state");
    const TCHAR* const StatePackPayloadKey = TEXT("bytes");

    bool FailPack(FString* Error, const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    }

    /** A hostile or truncated pack must not be able to ask for a huge allocation; the cap is per container. */
    constexpr int32 MaxStatePackElements = 200000;

    /** One element writer/reader per struct, so an array of them crosses the wire field by field. */
    template <typename T>
    void StreamPackStructArray(FArchive& Ar, TArray<T>& Array, void (*Element)(FArchive&, T&))
    {
        int32 Count = Array.Num();
        Ar << Count;
        if (Ar.IsLoading())
        {
            if (Count < 0 || Count > MaxStatePackElements)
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
    void StreamPackEnum(FArchive& Ar, uint8& Value)
    {
        Ar << Value;
    }

    void StreamPackVariableValues(FArchive& Ar, FAkUGCRpgVariableValues& Value);

    void StreamPackBuff(FArchive& Ar, FAkUGCRpgBuffState& Value)
    {
        Ar << Value.BuffId;
        Ar << Value.Remaining;
    }

    void StreamPackGroundItem(FArchive& Ar, FAkUGCRpgGroundItem& Value)
    {
        Ar << Value.Id;
        Ar << Value.ItemId;
        Ar << Value.Location;
    }

    void StreamPackPlayer(FArchive& Ar, FAkUGCRpgPlayerState& Value)
    {
        Ar << Value.Id;
        Ar << Value.Team;
        Ar << Value.bActive;
        Ar << Value.Handicap;
    }

    void StreamPackUnit(FArchive& Ar, FAkUGCRpgUnitState& Value)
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
        StreamPackEnum(Ar, Order);
        Value.Order = static_cast<EAkUGCRpgUnitOrder>(Order);
        Ar << Value.OrderTarget;
        Ar << Value.OrderLocation;
        Ar << Value.bAutoOrder;
        Ar << Value.bAttackMove;
        Ar << Value.LeashAnchor;
        Ar << Value.AttackCooldownRemaining;
        Ar << Value.DeathTime;
        Ar << Value.Level;
        Ar << Value.Experience;
        Ar << Value.FollowTarget;
        Ar << Value.Mana;
        Ar << Value.MaximumMana;
        Ar << Value.AbilityCooldowns;
        StreamPackStructArray(Ar, Value.Buffs, StreamPackBuff);
        Ar << Value.Items;
        Ar << Value.Path;
        Ar << Value.PathGoal;
        Ar << Value.bPathPlanned;
    }

    void StreamPackDoodad(FArchive& Ar, FAkUGCRpgDoodadState& Value)
    {
        Ar << Value.Id;
        Ar << Value.Health;
        Ar << Value.bDestroyed;
    }

    void StreamPackVariableValues(FArchive& Ar, FAkUGCRpgVariableValues& Value)
    {
        Ar << Value.Id;
        Ar << Value.Values;
    }

    void StreamPackScope(FArchive& Ar, FAkUGCRpgScope& Value)
    {
        Ar << Value.TriggerId;
        StreamPackStructArray(Ar, Value.Locals, StreamPackVariableValues);
    }

    void StreamPackQuest(FArchive& Ar, FAkUGCRpgQuestProgress& Value)
    {
        Ar << Value.QuestId;
        uint8 State = static_cast<uint8>(Value.State);
        StreamPackEnum(Ar, State);
        Value.State = static_cast<EAkUGCRpgQuestState>(State);
        Ar << Value.Objectives;
    }

    void StreamPackDialogButton(FArchive& Ar, FAkUGCRpgDialogButtonState& Value)
    {
        Ar << Value.ButtonId;
        Ar << Value.bEnabled;
        Ar << Value.Clicks;
    }

    void StreamPackDialog(FArchive& Ar, FAkUGCRpgDialogState& Value)
    {
        Ar << Value.DialogId;
        Ar << Value.bVisible;
        StreamPackStructArray(Ar, Value.Buttons, StreamPackDialogButton);
    }

    void StreamPackSoundEvent(FArchive& Ar, FAkUGCRpgSoundEvent& Value)
    {
        Ar << Value.Id;
        Ar << Value.Source;
        Ar << Value.Location;
        Ar << Value.Volume;
        Ar << Value.Pitch;
        Ar << Value.bLoop;
        Ar << Value.b3D;
    }

    void StreamPackCombatEvent(FArchive& Ar, FAkUGCRpgCombatEvent& Value)
    {
        uint8 Type = static_cast<uint8>(Value.Type);
        StreamPackEnum(Ar, Type);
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
    return FailPack(Error, FString::Printf(
        TEXT("state pack random stream is unreachable from seed %d within %d draws"), InitialSeed,
        AkUGCRpgStateLimits::MaxRandomRestoreDraws));
}

void FAkUGCRpgStateCodec::Stream(FArchive& Ar, FAkUGCRpgSnapshot& State)
{
    Ar << State.Variables;
    StreamPackStructArray(Ar, State.Arrays, StreamPackVariableValues);
    StreamPackStructArray(Ar, State.Scopes, StreamPackScope);
    Ar << State.Inventory;
    StreamPackStructArray(Ar, State.Units, StreamPackUnit);
    StreamPackStructArray(Ar, State.Players, StreamPackPlayer);
    Ar << State.LocalPlayer;
    Ar << State.Messages;
    StreamPackStructArray(Ar, State.SoundEvents, StreamPackSoundEvent);
    StreamPackStructArray(Ar, State.CombatEvents, StreamPackCombatEvent);
    Ar << State.CombatEventSequence;
    Ar << State.ExecutedActions;
    Ar << State.KillCount;
    Ar << State.bStarted;
    Ar << State.ElapsedGameSeconds;
    Ar << State.TimerFirings;
    Ar << State.DisabledTriggers;
    Ar << State.TimerDueTimes;
    Ar << State.SpawnSerial;
    StreamPackStructArray(Ar, State.GroundItems, StreamPackGroundItem);
    Ar << State.GroundSerial;
    StreamPackStructArray(Ar, State.Quests, StreamPackQuest);
    StreamPackStructArray(Ar, State.Doodads, StreamPackDoodad);
    StreamPackStructArray(Ar, State.Dialogs, StreamPackDialog);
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
        return FailPack(Error, TEXT("state pack encoded to nothing"));
    }
    return true;
}

bool FAkUGCRpgStateCodec::Decode(const TArray<uint8>& Bytes, FAkUGCRpgSnapshot& Out, FString* Error)
{
    if (Bytes.Num() <= 0)
    {
        return FailPack(Error, TEXT("state pack is empty"));
    }
    FMemoryReader Reader(Bytes, /*bIsPersistent*/ true);
    FAkUGCRpgSnapshot Loaded;
    Stream(Reader, Loaded);
    if (Reader.Tell() != Bytes.Num())
    {
        return FailPack(Error, FString::Printf(TEXT("state pack has %d trailing byte(s)"),
            Bytes.Num() - static_cast<int32>(Reader.Tell())));
    }
    if (!Loaded.bStarted || !FMath::IsFinite(Loaded.ElapsedGameSeconds) || Loaded.ElapsedGameSeconds < 0.0)
    {
        return FailPack(Error, TEXT("state pack is not a running world"));
    }
    Out = MoveTemp(Loaded);
    return true;
}

bool FAkUGCRpgStatePack::IsValid(FString* Error) const
{
    if (Frame < 0)
    {
        return FailPack(Error, TEXT("state pack has a negative frame"));
    }
    if (Hash.Len() != 64)
    {
        return FailPack(Error, TEXT("state pack hash is not a sha-256 hex digest"));
    }
    for (const TCHAR Character : Hash)
    {
        if (!FChar::IsHexDigit(Character) || FChar::IsUpper(Character))
        {
            return FailPack(Error, TEXT("state pack hash is not lowercase hex"));
        }
    }
    if (State.Num() <= 0)
    {
        return FailPack(Error, TEXT("state pack carries no state"));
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
        return FailPack(Error, FString::Printf(TEXT("state pack is %d characters, over the %d budget"),
            Payload.Len(), static_cast<int32>(AkUGCRpgStateLimits::MaxStateCharacters)));
    }
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(StatePackFormatKey, AkUGCRpgStateLimits::Format);
    Root->SetNumberField(StatePackVersionKey, AkUGCRpgStateLimits::FormatVersion);
    Root->SetNumberField(StatePackFrameKey, In.Frame);
    Root->SetStringField(StatePackHashKey, In.Hash);
    Root->SetStringField(StatePackPayloadKey, Payload);
    OutJson.Reset();
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        return FailPack(Error, TEXT("state pack could not be serialised"));
    }
    return true;
}

bool FAkUGCRpgStatePack::Deserialize(const FString& Json, FAkUGCRpgStatePack& Out, FString* Error)
{
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return FailPack(Error, TEXT("state pack is not valid JSON"));
    }
    FString Format;
    if (!Root->TryGetStringField(StatePackFormatKey, Format) || Format != AkUGCRpgStateLimits::Format)
    {
        return FailPack(Error, TEXT("state pack format marker is missing"));
    }
    int32 Version = 0;
    if (!Root->TryGetNumberField(StatePackVersionKey, Version) || Version != AkUGCRpgStateLimits::FormatVersion)
    {
        return FailPack(Error, FString::Printf(TEXT("state pack version %d is not supported"), Version));
    }
    FAkUGCRpgStatePack Loaded;
    if (!Root->TryGetNumberField(StatePackFrameKey, Loaded.Frame))
    {
        return FailPack(Error, TEXT("state pack has no frame"));
    }
    if (!Root->TryGetStringField(StatePackHashKey, Loaded.Hash))
    {
        return FailPack(Error, TEXT("state pack has no hash"));
    }
    FString Payload;
    if (!Root->TryGetStringField(StatePackPayloadKey, Payload))
    {
        return FailPack(Error, TEXT("state pack has no payload"));
    }
    if (Payload.Len() > AkUGCRpgStateLimits::MaxStateCharacters)
    {
        return FailPack(Error, FString::Printf(TEXT("state pack payload is %d characters, over the %d budget"),
            Payload.Len(), static_cast<int32>(AkUGCRpgStateLimits::MaxStateCharacters)));
    }
    if (!FBase64::Decode(Payload, Loaded.State))
    {
        return FailPack(Error, TEXT("state pack payload is not base64"));
    }
    if (!Loaded.IsValid(Error))
    {
        return false;
    }
    Out = MoveTemp(Loaded);
    return true;
}
