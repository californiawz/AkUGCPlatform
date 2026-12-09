#include "Rpg/AkUGCRpgReplay.h"
#include "Rpg/AkUGCRpgPackage.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
    const TCHAR* const AkUGCRpgReplayFileFormatKey = TEXT("format");
    const TCHAR* const AkUGCRpgReplayFileVersionKey = TEXT("version");
    const TCHAR* const AkUGCRpgReplayFileMapHashKey = TEXT("mapHash");
    const TCHAR* const AkUGCRpgReplayFileSlotsKey = TEXT("slots");
    const TCHAR* const AkUGCRpgReplayFileFrameMillisecondsKey = TEXT("frameMilliseconds");
    const TCHAR* const AkUGCRpgReplayFileFrameCountKey = TEXT("frameCount");
    const TCHAR* const AkUGCRpgReplayFileFinalHashKey = TEXT("finalHash");
    const TCHAR* const AkUGCRpgReplayFileFramesKey = TEXT("frames");

    inline bool AkUGCRpgReplayFail(FString* Error, const FString& Message)
    {
        if (Error)
        {
            *Error = Message;
        }
        return false;
    }
}

bool FAkUGCRpgReplay::Validate(FString* Error) const
{
    if (Header.Slots.Num() <= 0 || Header.Slots.Num() > AkUGCRpgNetLimits::MaxPlayers)
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("replay has %d slots (expected 1..%d)"), Header.Slots.Num(), AkUGCRpgNetLimits::MaxPlayers));
    }
    if (Header.FrameMilliseconds <= 0)
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay frame length is not positive"));
    }
    if (Header.FrameCount != Frames.Num())
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("replay header claims %d frames but holds %d"), Header.FrameCount, Frames.Num()));
    }
    if (Frames.Num() > AkUGCRpgReplayLimits::MaxFrames)
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("replay holds %d frames (limit %d)"), Frames.Num(), AkUGCRpgReplayLimits::MaxFrames));
    }
    for (int32 Index = 0; Index < Frames.Num(); ++Index)
    {
        const FAkUGCRpgRoomFrame& Frame = Frames[Index];
        if (!Frame.Validate(Error))
        {
            return false;
        }
        // A gap would make the log unreplayable, so the numbering is the format, not a hint.
        if (Frame.Frame != Index)
        {
            return AkUGCRpgReplayFail(Error, FString::Printf(
                TEXT("replay frame %d is out of order (expected %d)"), Frame.Frame, Index));
        }
        if (Frame.Commands.Num() != Header.Slots.Num())
        {
            return AkUGCRpgReplayFail(Error, FString::Printf(
                TEXT("replay frame %d carries %d commands but the match had %d slots"),
                Frame.Frame, Frame.Commands.Num(), Header.Slots.Num()));
        }
    }
    return true;
}

bool FAkUGCRpgReplay::Serialize(const FAkUGCRpgReplay& In, FString& OutJson, FString* Error)
{
    OutJson.Reset();
    if (!In.Validate(Error))
    {
        return false;
    }
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(AkUGCRpgReplayFileFormatKey, AkUGCRpgReplayLimits::Format);
    Root->SetNumberField(AkUGCRpgReplayFileVersionKey, AkUGCRpgReplayLimits::FormatVersion);
    Root->SetStringField(AkUGCRpgReplayFileMapHashKey, In.Header.MapHash);
    Root->SetNumberField(AkUGCRpgReplayFileFrameMillisecondsKey, In.Header.FrameMilliseconds);
    Root->SetNumberField(AkUGCRpgReplayFileFrameCountKey, In.Header.FrameCount);
    Root->SetStringField(AkUGCRpgReplayFileFinalHashKey, In.Header.FinalHash);

    TArray<TSharedPtr<FJsonValue>> SlotValues;
    SlotValues.Reserve(In.Header.Slots.Num());
    for (const FName& Player : In.Header.Slots)
    {
        SlotValues.Add(MakeShared<FJsonValueString>(Player.ToString()));
    }
    Root->SetArrayField(AkUGCRpgReplayFileSlotsKey, SlotValues);

    TArray<TSharedPtr<FJsonValue>> FrameValues;
    FrameValues.Reserve(In.Frames.Num());
    for (const FAkUGCRpgRoomFrame& Frame : In.Frames)
    {
        FString FrameJson;
        if (!FAkUGCRpgRoomFrame::Serialize(Frame, FrameJson, Error))
        {
            return false;
        }
        const TSharedRef<FJsonObject> FrameObject = MakeShared<FJsonObject>();
        FrameObject->SetNumberField(TEXT("frame"), Frame.Frame);
        TArray<TSharedPtr<FJsonValue>> CommandValues;
        CommandValues.Reserve(Frame.Commands.Num());
        for (const FString& Command : Frame.Commands)
        {
            // Commands stay text: a replay is only useful if it holds exactly what went over the wire.
            CommandValues.Add(MakeShared<FJsonValueString>(Command));
        }
        FrameObject->SetArrayField(TEXT("commands"), CommandValues);
        FrameValues.Add(MakeShared<FJsonValueObject>(FrameObject));
    }
    Root->SetArrayField(AkUGCRpgReplayFileFramesKey, FrameValues);

    FString Text;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        return AkUGCRpgReplayFail(Error, TEXT("failed to serialize RPG replay"));
    }
    if (Text.Len() > AkUGCRpgReplayLimits::MaxReplayBytes)
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(TEXT("RPG replay exceeds %lld bytes"),
            static_cast<int64>(AkUGCRpgReplayLimits::MaxReplayBytes)));
    }
    OutJson = MoveTemp(Text);
    return true;
}

bool FAkUGCRpgReplay::Deserialize(const FString& Json, FAkUGCRpgReplay& Out, FString* Error)
{
    if (Json.Len() > AkUGCRpgReplayLimits::MaxReplayBytes)
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(TEXT("RPG replay exceeds %lld bytes"),
            static_cast<int64>(AkUGCRpgReplayLimits::MaxReplayBytes)));
    }
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay is not valid JSON"));
    }
    FString Format;
    if (!Root->TryGetStringField(AkUGCRpgReplayFileFormatKey, Format) || Format != AkUGCRpgReplayLimits::Format)
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay does not carry the replay format marker"));
    }
    double Version = 0.0;
    if (!Root->TryGetNumberField(AkUGCRpgReplayFileVersionKey, Version)
        || FMath::RoundToInt(Version) != AkUGCRpgReplayLimits::FormatVersion)
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay format version is not supported"));
    }
    FAkUGCRpgReplay Parsed;
    if (!Root->TryGetStringField(AkUGCRpgReplayFileMapHashKey, Parsed.Header.MapHash))
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay has no map hash"));
    }
    Root->TryGetStringField(AkUGCRpgReplayFileFinalHashKey, Parsed.Header.FinalHash);
    double FrameMilliseconds = 0.0;
    if (!Root->TryGetNumberField(AkUGCRpgReplayFileFrameMillisecondsKey, FrameMilliseconds))
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay has no frame length"));
    }
    Parsed.Header.FrameMilliseconds = FMath::RoundToInt(FrameMilliseconds);
    double FrameCount = 0.0;
    if (!Root->TryGetNumberField(AkUGCRpgReplayFileFrameCountKey, FrameCount))
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay has no frame count"));
    }
    const TArray<TSharedPtr<FJsonValue>>* SlotValues = nullptr;
    if (!Root->TryGetArrayField(AkUGCRpgReplayFileSlotsKey, SlotValues) || !SlotValues)
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay has no slot list"));
    }
    for (const TSharedPtr<FJsonValue>& Value : *SlotValues)
    {
        FString Name;
        if (!Value.IsValid() || !Value->TryGetString(Name) || Name.IsEmpty())
        {
            return AkUGCRpgReplayFail(Error, TEXT("RPG replay holds an invalid slot name"));
        }
        const FName Player(*Name);
        if (Parsed.Header.Slots.Contains(Player))
        {
            return AkUGCRpgReplayFail(Error, FString::Printf(
                TEXT("RPG replay lists '%s' twice"), *Name));
        }
        Parsed.Header.Slots.Add(Player);
    }
    const TArray<TSharedPtr<FJsonValue>>* FrameValues = nullptr;
    if (!Root->TryGetArrayField(AkUGCRpgReplayFileFramesKey, FrameValues) || !FrameValues)
    {
        return AkUGCRpgReplayFail(Error, TEXT("RPG replay has no frame list"));
    }
    const int32 DeclaredFrames = FMath::RoundToInt(FrameCount);
    if (DeclaredFrames != FrameValues->Num())
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("RPG replay header claims %d frames but the file holds %d"), DeclaredFrames, FrameValues->Num()));
    }
    Parsed.Header.FrameCount = DeclaredFrames;
    Parsed.Frames.Reserve(DeclaredFrames);
    for (const TSharedPtr<FJsonValue>& Value : *FrameValues)
    {
        const TSharedPtr<FJsonObject>* FrameObject = nullptr;
        if (!Value.IsValid() || !Value->TryGetObject(FrameObject) || !FrameObject)
        {
            return AkUGCRpgReplayFail(Error, TEXT("RPG replay holds an invalid frame entry"));
        }
        double FrameNumber = 0.0;
        if (!(*FrameObject)->TryGetNumberField(TEXT("frame"), FrameNumber))
        {
            return AkUGCRpgReplayFail(Error, TEXT("RPG replay frame has no number"));
        }
        const TArray<TSharedPtr<FJsonValue>>* CommandValues = nullptr;
        if (!(*FrameObject)->TryGetArrayField(TEXT("commands"), CommandValues) || !CommandValues)
        {
            return AkUGCRpgReplayFail(Error, TEXT("RPG replay frame has no command list"));
        }
        FAkUGCRpgRoomFrame Frame;
        Frame.Frame = FMath::RoundToInt(FrameNumber);
        Frame.Commands.Reserve(CommandValues->Num());
        for (const TSharedPtr<FJsonValue>& CommandValue : *CommandValues)
        {
            FString Command;
            if (!CommandValue.IsValid() || !CommandValue->TryGetString(Command) || Command.IsEmpty())
            {
                return AkUGCRpgReplayFail(Error, TEXT("RPG replay frame holds an invalid command"));
            }
            Frame.Commands.Add(MoveTemp(Command));
        }
        Parsed.Frames.Add(MoveTemp(Frame));
    }
    if (!Parsed.Validate(Error))
    {
        return false;
    }
    Out = MoveTemp(Parsed);
    return true;
}

FString FAkUGCRpgReplay::ReplayDirectory()
{
    return FPaths::ProjectSavedDir() / TEXT("Rpg/Replays");
}

bool FAkUGCRpgReplay::SaveFile(const FAkUGCRpgReplay& In, const FString& Path, FString* Error)
{
    FString Json;
    if (!Serialize(In, Json, Error))
    {
        return false;
    }
    if (Path.IsEmpty())
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay path is empty"));
    }
    if (!FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(TEXT("failed to write replay '%s'"), *Path));
    }
    // Read the file back: a replay that cannot be loaded is worse than no replay, because a player only finds
    // out when they try to watch it.
    FAkUGCRpgReplay Reloaded;
    FString ReloadError;
    if (!LoadFile(Path, Reloaded, &ReloadError))
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("replay '%s' did not read back: %s"), *Path, *ReloadError));
    }
    return true;
}

bool FAkUGCRpgReplay::LoadFile(const FString& Path, FAkUGCRpgReplay& Out, FString* Error)
{
    if (Path.IsEmpty())
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay path is empty"));
    }
    if (!IFileManager::Get().FileExists(*Path))
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(TEXT("replay '%s' does not exist"), *Path));
    }
    FString Json;
    if (!FFileHelper::LoadFileToString(Json, *Path))
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(TEXT("failed to read replay '%s'"), *Path));
    }
    return Deserialize(Json, Out, Error);
}

bool FAkUGCRpgReplay::Playback(const FAkUGCRpgDocument& Document, TArray<FString>& OutHashes, FString* Error) const
{
    OutHashes.Reset();
    if (!Validate(Error))
    {
        return false;
    }
    if (!Header.MapHash.IsEmpty())
    {
        FString HashError;
        FString DocumentJson;
        const bool bJson = FAkUGCRpgDocumentCodec::ToJson(Document, DocumentJson, &HashError);
        if (!bJson || DocumentJson.IsEmpty())
        {
            return AkUGCRpgReplayFail(Error, FString::Printf(
                TEXT("replay document could not be hashed: %s"), *HashError));
        }
        const FString MapHash = FAkUGCRpgPackageCodec::ComputeContentHash(DocumentJson, &HashError);
        if (MapHash.IsEmpty())
        {
            return AkUGCRpgReplayFail(Error, FString::Printf(
                TEXT("replay document could not be hashed: %s"), *HashError));
        }
        if (!MapHash.Equals(Header.MapHash, ESearchCase::IgnoreCase))
        {
            return AkUGCRpgReplayFail(Error, FString::Printf(
                TEXT("replay was recorded on map %s but this document hashes to %s"), *Header.MapHash, *MapHash));
        }
    }

    FAkUGCRpgRuntime Runtime;
    if (!Runtime.Load(Document, Error) || !Runtime.Start(Error))
    {
        return false;
    }
    // Playback uses the peer side of the room, not a bespoke loop: a replay that applies differently from what a
    // real guest applied would not prove anything.
    FAkUGCRpgRoomClient Client;
    if (!Client.Configure(Header.Slots, Header.Slots[0], Header.FrameMilliseconds, Error))
    {
        return false;
    }
    OutHashes.Reserve(Frames.Num());
    for (const FAkUGCRpgRoomFrame& Frame : Frames)
    {
        if (!Client.ReceiveFrame(Frame, Error))
        {
            return false;
        }
        TArray<FAkUGCRpgRoomApplyReport> Reports;
        if (!Client.ApplyReady(Runtime, Reports, Error))
        {
            return false;
        }
        if (Reports.Num() != 1)
        {
            return AkUGCRpgReplayFail(Error, FString::Printf(
                TEXT("replay stuck at frame %d: the client applied %d frames"), Frame.Frame, Reports.Num()));
        }
        OutHashes.Add(Reports[0].Hash);
    }
    return true;
}

bool FAkUGCRpgReplay::VerifyPlayback(const FAkUGCRpgDocument& Document, FString* Error) const
{
    if (Header.FinalHash.IsEmpty())
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay carries no final hash; the match never finished"));
    }
    TArray<FString> Hashes;
    if (!Playback(Document, Hashes, Error))
    {
        return false;
    }
    const FString& Last = Hashes.Last();
    if (!Last.Equals(Header.FinalHash, ESearchCase::IgnoreCase))
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("replay verified to %s but the match ended at %s"), *Last, *Header.FinalHash));
    }
    return true;
}

// ---------------------------------------------------------------- recorder

bool FAkUGCRpgReplayRecorder::Begin(const TArray<FName>& Slots, const FString& MapHash,
    int32 InFrameMilliseconds, FString* Error)
{
    Replay = FAkUGCRpgReplay();
    if (Slots.Num() <= 0 || Slots.Num() > AkUGCRpgNetLimits::MaxPlayers)
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("cannot record a match with %d slots (expected 1..%d)"), Slots.Num(), AkUGCRpgNetLimits::MaxPlayers));
    }
    if (InFrameMilliseconds <= 0)
    {
        return AkUGCRpgReplayFail(Error, TEXT("cannot record a match with a non-positive frame length"));
    }
    Replay.Header.MapHash = MapHash;
    Replay.Header.Slots = Slots;
    Replay.Header.FrameMilliseconds = InFrameMilliseconds;
    bRecording = true;
    return true;
}

void FAkUGCRpgReplayRecorder::Reset()
{
    Replay = FAkUGCRpgReplay();
    bRecording = false;
}

bool FAkUGCRpgReplayRecorder::Append(const FAkUGCRpgRoomFrame& Frame, FString* Error)
{
    if (!bRecording)
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay recorder is not running"));
    }
    if (!Frame.Validate(Error))
    {
        return false;
    }
    if (Replay.Frames.Num() >= AkUGCRpgReplayLimits::MaxFrames)
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("replay reached its %d frame limit"), AkUGCRpgReplayLimits::MaxFrames));
    }
    const int32 Expected = Replay.Frames.Num();
    if (Frame.Frame != Expected)
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("replay recorder expected frame %d but got %d"), Expected, Frame.Frame));
    }
    if (Frame.Commands.Num() != Replay.Header.Slots.Num())
    {
        return AkUGCRpgReplayFail(Error, FString::Printf(
            TEXT("frame %d carries %d commands but the match has %d slots"),
            Frame.Frame, Frame.Commands.Num(), Replay.Header.Slots.Num()));
    }
    Replay.Frames.Add(Frame);
    Replay.Header.FrameCount = Replay.Frames.Num();
    return true;
}

bool FAkUGCRpgReplayRecorder::AppendAll(const TArray<FAkUGCRpgRoomFrame>& Frames, FString* Error)
{
    for (const FAkUGCRpgRoomFrame& Frame : Frames)
    {
        if (!Append(Frame, Error))
        {
            return false;
        }
    }
    return true;
}

bool FAkUGCRpgReplayRecorder::Finish(const FString& FinalHash, FAkUGCRpgReplay& Out, FString* Error)
{
    if (!bRecording)
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay recorder is not running"));
    }
    if (Replay.Frames.Num() <= 0)
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay recorder captured no frames"));
    }
    if (FinalHash.IsEmpty())
    {
        return AkUGCRpgReplayFail(Error, TEXT("replay needs the host's final state hash"));
    }
    Replay.Header.FinalHash = FinalHash;
    Replay.Header.FrameCount = Replay.Frames.Num();
    if (!Replay.Validate(Error))
    {
        return false;
    }
    Out = Replay;
    bRecording = false;
    return true;
}
