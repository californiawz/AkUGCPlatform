#include "Rpg/AkUGCRpgPackage.h"

#include "Algo/Sort.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Pack/AkUGCLogicPackHasher.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Validation/AkUGCInputBudget.h"

namespace AkUGCRpgPackagePrivate
{
    bool Fail(FString* Error, const FString& Message)
    {
        if (Error) { *Error = Message; }
        return false;
    }

    /** Rejects unknown keys so a future field can never be silently dropped by an older build. */
    bool Fields(const TSharedPtr<FJsonObject>& Object, std::initializer_list<const TCHAR*> Expected,
        FString* Error, const TCHAR* Context)
    {
        for (const auto& Pair : Object->Values)
        {
            const FString Key(Pair.Key.ToView());
            bool bKnown = false;
            for (const TCHAR* ExpectedKey : Expected)
            {
                if (Key.Equals(ExpectedKey, ESearchCase::CaseSensitive)) { bKnown = true; break; }
            }
            if (!bKnown) { return Fail(Error, FString::Printf(TEXT("Unknown field '%s' in %s."), *Key, Context)); }
        }
        return true;
    }

    bool Required(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FString* Error, const TCHAR* Context)
    {
        if (!Object->HasField(Key))
        {
            return Fail(Error, FString::Printf(TEXT("Missing field '%s' in %s."), Key, Context));
        }
        return true;
    }

    bool String(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FString& Out, int32 Limit, bool bRequired,
        FString* Error, const TCHAR* Context)
    {
        if (!Object->HasField(Key))
        {
            return bRequired ? Fail(Error, FString::Printf(TEXT("Missing field '%s' in %s."), Key, Context)) : true;
        }
        if (!Object->TryGetStringField(Key, Out))
        {
            return Fail(Error, FString::Printf(TEXT("Field '%s' in %s must be a string."), Key, Context));
        }
        if (Out.Len() > Limit)
        {
            return Fail(Error, FString::Printf(TEXT("Field '%s' in %s is longer than %d characters."), Key, Context, Limit));
        }
        return true;
    }

    bool Integer(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, int32& Out, int32 Min, int32 Max,
        bool bRequired, FString* Error, const TCHAR* Context)
    {
        if (!Object->HasField(Key))
        {
            return bRequired ? Fail(Error, FString::Printf(TEXT("Missing field '%s' in %s."), Key, Context)) : true;
        }
        int32 Value = 0;
        if (!Object->TryGetNumberField(Key, Value))
        {
            return Fail(Error, FString::Printf(TEXT("Field '%s' in %s must be an integer."), Key, Context));
        }
        if (Value < Min || Value > Max)
        {
            return Fail(Error, FString::Printf(TEXT("Field '%s' in %s must be %d..%d."), Key, Context, Min, Max));
        }
        Out = Value;
        return true;
    }

    bool Guid(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FGuid& Out, FString* Error, const TCHAR* Context)
    {
        FString Text;
        if (!String(Object, Key, Text, 64, true, Error, Context)) { return false; }
        if (!FGuid::ParseExact(Text, EGuidFormats::DigitsWithHyphens, Out) || !Out.IsValid())
        {
            return Fail(Error, FString::Printf(TEXT("Field '%s' in %s must be a valid GUID."), Key, Context));
        }
        return true;
    }

    bool StringArray(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, TArray<FString>& Out, int32 Limit,
        int32 PerItemLimit, FString* Error, const TCHAR* Context)
    {
        const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
        if (!Object->TryGetArrayField(Key, Values) || !Values)
        {
            return Fail(Error, FString::Printf(TEXT("Field '%s' in %s must be an array."), Key, Context));
        }
        if (Values->Num() > Limit)
        {
            return Fail(Error, FString::Printf(TEXT("Field '%s' in %s holds more than %d entries."), Key, Context, Limit));
        }
        for (const TSharedPtr<FJsonValue>& Value : *Values)
        {
            FString Item;
            if (!Value.IsValid() || !Value->TryGetString(Item) || Item.IsEmpty() || Item.Len() > PerItemLimit)
            {
                return Fail(Error, FString::Printf(TEXT("Field '%s' in %s holds an invalid entry."), Key, Context));
            }
            Out.Add(Item);
        }
        return true;
    }

    /** Author-visible name: trimmed, non-empty and printable, so a package list never shows blank rows. */
    bool Title(const FString& Value, FString* Error)
    {
        const FString Trimmed = Value.TrimStartAndEnd();
        if (Trimmed.IsEmpty() || Trimmed.Len() > AkUGCRpgPackLimits::MaxTitleCharacters)
        {
            return Fail(Error, FString::Printf(TEXT("Map title must be 1..%d characters."),
                AkUGCRpgPackLimits::MaxTitleCharacters));
        }
        if (Trimmed.Contains(TEXT("\n")) || Trimmed.Contains(TEXT("\t")))
        {
            return Fail(Error, TEXT("Map title cannot contain control characters."));
        }
        return true;
    }

    bool Author(const FString& Value, FString* Error)
    {
        if (Value.Len() > AkUGCRpgPackLimits::MaxAuthorCharacters)
        {
            return Fail(Error, FString::Printf(TEXT("Author must be at most %d characters."),
                AkUGCRpgPackLimits::MaxAuthorCharacters));
        }
        if (Value.Contains(TEXT("\n")) || Value.Contains(TEXT("\t")))
        {
            return Fail(Error, TEXT("Author cannot contain control characters."));
        }
        return true;
    }

    /** Manifest identity checks shared by Pack and Deserialize. */
    bool ValidateManifest(const FAkUGCRpgPackageManifest& Manifest, FString* Error)
    {
        if (!Manifest.PackageId.IsValid()) { return Fail(Error, TEXT("Map package id is not a valid GUID.")); }
        if (!Title(Manifest.Title, Error)) { return false; }
        if (!Author(Manifest.Author, Error)) { return false; }
        if (Manifest.Version < 1 || Manifest.Version > AkUGCRpgPackLimits::MaxVersion)
        {
            return Fail(Error, FString::Printf(TEXT("Map version must be 1..%d."), AkUGCRpgPackLimits::MaxVersion));
        }
        if (Manifest.FormatVersion != AkUGCRpgPackLimits::FormatVersion)
        {
            return Fail(Error, FString::Printf(TEXT("Unsupported map package format version %d."), Manifest.FormatVersion));
        }
        if (Manifest.ContentHash.Len() != 64)
        {
            return Fail(Error, TEXT("Map package content hash must be 64 hex characters."));
        }
        if (Manifest.SoundAssets.Num() > AkUGCRpgPackLimits::MaxSoundAssets)
        {
            return Fail(Error, FString::Printf(TEXT("Map package names more than %d sound assets."),
                AkUGCRpgPackLimits::MaxSoundAssets));
        }
        return true;
    }

    /** Sorted, de-duplicated content paths of every cue the map can play. */
    TArray<FString> CollectSoundAssets(const FAkUGCRpgDocument& Document)
    {
        TArray<FString> Assets;
        for (const FAkUGCRpgSoundDefinition& Sound : Document.Sounds) { Assets.AddUnique(Sound.AssetPath); }
        Algo::Sort(Assets, [](const FString& A, const FString& B) { return A < B; });
        return Assets;
    }

    TSharedRef<FJsonObject> WriteManifest(const FAkUGCRpgPackageManifest& Manifest)
    {
        const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
        Object->SetStringField(TEXT("packageId"), Manifest.PackageId.ToString(EGuidFormats::DigitsWithHyphens).ToLower());
        Object->SetStringField(TEXT("title"), Manifest.Title);
        // Empty identity and default values stay out of the file, so an obvious package reads like its author wrote it.
        if (!Manifest.Author.IsEmpty()) { Object->SetStringField(TEXT("author"), Manifest.Author); }
        if (Manifest.Version != 1) { Object->SetNumberField(TEXT("version"), Manifest.Version); }
        Object->SetStringField(TEXT("contentHash"), Manifest.ContentHash.ToLower());
        if (!Manifest.SoundAssets.IsEmpty())
        {
            TArray<TSharedPtr<FJsonValue>> Values;
            for (const FString& Asset : Manifest.SoundAssets) { Values.Add(MakeShared<FJsonValueString>(Asset)); }
            Object->SetArrayField(TEXT("soundAssets"), Values);
        }
        return Object;
    }

    bool ReadManifest(const TSharedPtr<FJsonObject>& Object, FAkUGCRpgPackageManifest& Out, FString* Error)
    {
        const TCHAR* Context = TEXT("the map manifest");
        if (!Fields(Object, {TEXT("packageId"), TEXT("title"), TEXT("author"), TEXT("version"), TEXT("contentHash"),
            TEXT("soundAssets")}, Error, Context)) { return false; }
        if (!Guid(Object, TEXT("packageId"), Out.PackageId, Error, Context)) { return false; }
        if (!String(Object, TEXT("title"), Out.Title, AkUGCRpgPackLimits::MaxTitleCharacters, true, Error, Context)) { return false; }
        if (!String(Object, TEXT("author"), Out.Author, AkUGCRpgPackLimits::MaxAuthorCharacters, false, Error, Context)) { return false; }
        if (!Integer(Object, TEXT("version"), Out.Version, 1, AkUGCRpgPackLimits::MaxVersion, false, Error, Context)) { return false; }
        if (!String(Object, TEXT("contentHash"), Out.ContentHash, 64, true, Error, Context)) { return false; }
        if (Object->HasField(TEXT("soundAssets"))
            && !StringArray(Object, TEXT("soundAssets"), Out.SoundAssets, AkUGCRpgPackLimits::MaxSoundAssets, 512, Error, Context))
        {
            return false;
        }
        Out.FormatVersion = AkUGCRpgPackLimits::FormatVersion;
        Out.ContentHash.ToLowerInline();
        return ValidateManifest(Out, Error);
    }

    /** Nested document object of a parsed package, as canonical document JSON text. */
    bool ReadDocumentText(const TSharedPtr<FJsonObject>& Root, FString& OutJson, FString* Error)
    {
        const TSharedPtr<FJsonObject>* Document = nullptr;
        if (!Root->TryGetObjectField(TEXT("document"), Document) || !Document || !Document->IsValid())
        {
            return Fail(Error, TEXT("Field 'document' in the map package must be an object."));
        }
        FString Text;
        if (!FJsonSerializer::Serialize(Document->ToSharedRef(), TJsonWriterFactory<>::Create(&Text)))
        {
            return Fail(Error, TEXT("RPG map document serialization failed."));
        }
        // Re-serialize through the document codec so the stored text is canonical, not whatever key order arrived.
        FAkUGCRpgDocument Parsed;
        FString Canonical;
        if (!FAkUGCRpgDocumentCodec::FromJson(Text, Parsed, Error)) { return false; }
        if (!FAkUGCRpgDocumentCodec::ToJson(Parsed, Canonical, Error)) { return false; }
        OutJson = MoveTemp(Canonical);
        return true;
    }

    TSharedRef<FJsonObject> WriteDocument(const FString& DocumentJson, FString* Error)
    {
        TSharedPtr<FJsonObject> Parsed;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(DocumentJson), Parsed) || !Parsed.IsValid())
        {
            Fail(Error, TEXT("RPG map document is not a JSON object."));
            return MakeShared<FJsonObject>();
        }
        return Parsed.ToSharedRef();
    }
}

bool FAkUGCRpgPackageCodec::Pack(const FAkUGCRpgDocument& Document, const FAkUGCRpgPackageManifest& Identity,
    FAkUGCRpgPackage& OutPackage, FString* Error)
{
    using namespace AkUGCRpgPackagePrivate;
    FString Json;
    if (!FAkUGCRpgDocumentCodec::ToJson(Document, Json, Error)) { return false; }
    FAkUGCRpgPackage Package;
    Package.Manifest = Identity;
    Package.Manifest.FormatVersion = AkUGCRpgPackLimits::FormatVersion;
    Package.Manifest.ContentHash = FAkUGCLogicPackHasher::Sha256Hex(Json);
    Package.Manifest.SoundAssets = CollectSoundAssets(Document);
    Package.DocumentJson = MoveTemp(Json);
    if (!ValidateManifest(Package.Manifest, Error)) { return false; }
    if (!Verify(Package, Error)) { return false; }
    OutPackage = MoveTemp(Package);
    if (Error) { Error->Reset(); }
    return true;
}

bool FAkUGCRpgPackageCodec::Serialize(const FAkUGCRpgPackage& Package, FString& OutJson, FString* Error)
{
    using namespace AkUGCRpgPackagePrivate;
    if (!ValidateManifest(Package.Manifest, Error)) { return false; }
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("format"), AkUGCRpgPackLimits::Format);
    Root->SetNumberField(TEXT("formatVersion"), Package.Manifest.FormatVersion);
    Root->SetObjectField(TEXT("manifest"), WriteManifest(Package.Manifest));
    Root->SetObjectField(TEXT("document"), WriteDocument(Package.DocumentJson, Error));
    if (Error && !Error->IsEmpty()) { return false; }
    FString Candidate;
    if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Candidate)))
    {
        return Fail(Error, TEXT("RPG map package serialization failed."));
    }
    if (!AkUGCInputBudget::ValidateJson(Candidate, AkUGCRpgPackLimits::MaxPackageBytes, TEXT("RPG map package"), Error))
    {
        return false;
    }
    OutJson = MoveTemp(Candidate);
    if (Error) { Error->Reset(); }
    return true;
}

bool FAkUGCRpgPackageCodec::Deserialize(const FString& Json, FAkUGCRpgPackage& OutPackage, FString* Error)
{
    using namespace AkUGCRpgPackagePrivate;
    if (!AkUGCInputBudget::ValidateJson(Json, AkUGCRpgPackLimits::MaxPackageBytes, TEXT("RPG map package"), Error))
    {
        return false;
    }
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
    {
        return Fail(Error, TEXT("RPG map package root must be an object."));
    }
    const TCHAR* Context = TEXT("the map package");
    if (!Fields(Root, {TEXT("format"), TEXT("formatVersion"), TEXT("manifest"), TEXT("document")}, Error, Context))
    {
        return false;
    }
    FString Format;
    if (!String(Root, TEXT("format"), Format, 32, true, Error, Context)) { return false; }
    if (!Format.Equals(AkUGCRpgPackLimits::Format, ESearchCase::CaseSensitive))
    {
        return Fail(Error, FString::Printf(TEXT("Not an RPG map package (format '%s')."), *Format));
    }
    int32 DeclaredFormat = AkUGCRpgPackLimits::FormatVersion;
    if (!Integer(Root, TEXT("formatVersion"), DeclaredFormat, 1, 1000, true, Error, Context)) { return false; }
    if (DeclaredFormat != AkUGCRpgPackLimits::FormatVersion)
    {
        return Fail(Error, FString::Printf(TEXT("Unsupported map package format version %d."), DeclaredFormat));
    }
    const TSharedPtr<FJsonObject>* ManifestObject = nullptr;
    if (!Root->TryGetObjectField(TEXT("manifest"), ManifestObject) || !ManifestObject || !ManifestObject->IsValid())
    {
        return Fail(Error, TEXT("Field 'manifest' in the map package must be an object."));
    }
    FAkUGCRpgPackage Package;
    if (!ReadManifest(ManifestObject->ToSharedRef(), Package.Manifest, Error)) { return false; }
    if (!ReadDocumentText(Root, Package.DocumentJson, Error)) { return false; }
    if (!Verify(Package, Error)) { return false; }
    OutPackage = MoveTemp(Package);
    if (Error) { Error->Reset(); }
    return true;
}

FString FAkUGCRpgPackageCodec::ComputeContentHash(const FString& DocumentJson, FString* Error)
{
    FAkUGCRpgDocument Document;
    FString Canonical;
    if (!FAkUGCRpgDocumentCodec::FromJson(DocumentJson, Document, Error)) { return FString(); }
    if (!FAkUGCRpgDocumentCodec::ToJson(Document, Canonical, Error)) { return FString(); }
    return FAkUGCLogicPackHasher::Sha256Hex(Canonical);
}

bool FAkUGCRpgPackageCodec::Verify(const FAkUGCRpgPackage& Package, FString* Error)
{
    const FString Hash = ComputeContentHash(Package.DocumentJson, Error);
    if (Hash.IsEmpty()) { return false; }
    if (!Hash.Equals(Package.Manifest.ContentHash, ESearchCase::IgnoreCase))
    {
        return AkUGCRpgPackagePrivate::Fail(Error, TEXT("Map package content hash does not match its document."));
    }
    return true;
}

FString FAkUGCRpgPackLibrary::InstallDirectory()
{
    return FPaths::ProjectSavedDir() / TEXT("Rpg/Packs");
}

bool FAkUGCRpgPackLibrary::PackagePath(const FGuid& PackageId, FString& OutPath, FString* Error)
{
    if (!PackageId.IsValid())
    {
        return AkUGCRpgPackagePrivate::Fail(Error, TEXT("Map package id is not a valid GUID."));
    }
    // The file name is derived from the id only, so an install can never escape the pack directory.
    OutPath = InstallDirectory() / (PackageId.ToString(EGuidFormats::Digits).ToLower() + TEXT(".rpkg"));
    return true;
}

bool FAkUGCRpgPackLibrary::Install(const FAkUGCRpgPackage& Package, FString& OutPath, FString* Error)
{
    using namespace AkUGCRpgPackagePrivate;
    FString Path;
    if (!PackagePath(Package.Manifest.PackageId, Path, Error)) { return false; }
    FString Json;
    if (!FAkUGCRpgPackageCodec::Serialize(Package, Json, Error)) { return false; }
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
    if (!FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        return Fail(Error, TEXT("Failed to write the RPG map package."));
    }
    FAkUGCRpgPackage Readback;
    if (!ReadFile(Path, Readback, Error)) { return false; }
    if (Readback.Manifest.PackageId != Package.Manifest.PackageId)
    {
        return Fail(Error, TEXT("Installed map package read back with a different id."));
    }
    OutPath = Path;
    if (Error) { Error->Reset(); }
    return true;
}

bool FAkUGCRpgPackLibrary::ReadFile(const FString& Path, FAkUGCRpgPackage& OutPackage, FString* Error)
{
    using namespace AkUGCRpgPackagePrivate;
    FString Json;
    if (!AkUGCInputBudget::LoadTextFile(Path, AkUGCRpgPackLimits::MaxPackageBytes, TEXT("RPG map package"), Json, Error))
    {
        return false;
    }
    return FAkUGCRpgPackageCodec::Deserialize(Json, OutPackage, Error);
}

bool FAkUGCRpgPackLibrary::ListInstalled(TArray<FAkUGCRpgPackEntry>& OutEntries, TArray<FString>* OutWarnings)
{
    using namespace AkUGCRpgPackagePrivate;
    OutEntries.Reset();
    if (OutWarnings) { OutWarnings->Reset(); }
    const FString Directory = InstallDirectory();
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *(Directory / TEXT("*.rpkg")), true, false);
    Algo::Sort(Files);
    for (const FString& File : Files)
    {
        FAkUGCRpgPackEntry Entry;
        Entry.Path = Directory / File;
        FAkUGCRpgPackage Package;
        FString Error;
        if (ReadFile(Entry.Path, Package, &Error))
        {
            Entry.Manifest = Package.Manifest;
            OutEntries.Add(Entry);
            continue;
        }
        // A corrupt or outdated file stays on disk so the author can inspect it, but it is never listed or run.
        if (OutWarnings) { OutWarnings->Add(Error.IsEmpty() ? FString::Printf(TEXT("%s is unreadable."), *File) : Error); }
    }
    OutEntries.Sort([](const FAkUGCRpgPackEntry& A, const FAkUGCRpgPackEntry& B)
    {
        if (A.Manifest.Title != B.Manifest.Title) { return A.Manifest.Title < B.Manifest.Title; }
        return A.Manifest.PackageId.ToString() < B.Manifest.PackageId.ToString();
    });
    return true;
}

bool FAkUGCRpgPackLibrary::Uninstall(const FGuid& PackageId, FString* Error)
{
    using namespace AkUGCRpgPackagePrivate;
    FString Path;
    if (!PackagePath(PackageId, Path, Error)) { return false; }
    if (!IFileManager::Get().FileExists(*Path))
    {
        return Fail(Error, TEXT("That map package is not installed."));
    }
    if (!IFileManager::Get().Delete(*Path, false, true, true))
    {
        return Fail(Error, TEXT("Failed to delete the installed map package."));
    }
    if (Error) { Error->Reset(); }
    return true;
}
