#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgPackage.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgPackageTestsPrivate
{
    /** Example world plus two cues so the asset list has something to sort and de-duplicate. */
    FAkUGCRpgDocument MapDoc()
    {
        FAkUGCRpgDocument Document = FAkUGCRpgDocumentCodec::CreateExample();
        Document.DisplayName = TEXT("Package Test Map");
        FAkUGCRpgSoundDefinition Swing;
        Swing.Id = TEXT("swing");
        Swing.AssetPath = TEXT("/Game/Audio/Swing");
        FAkUGCRpgSoundDefinition Hit;
        Hit.Id = TEXT("hit");
        Hit.AssetPath = TEXT("/Game/Audio/Hit");
        FAkUGCRpgSoundDefinition HitAgain;
        HitAgain.Id = TEXT("hit_big");
        HitAgain.AssetPath = TEXT("/Game/Audio/Hit");
        Document.Sounds = {Swing, Hit, HitAgain};
        return Document;
    }

    FAkUGCRpgPackageManifest Identity()
    {
        FAkUGCRpgPackageManifest Manifest;
        Manifest.PackageId = FGuid(0x11223344, 0x55667788, 0x99AABBCC, 0xDDEEFF00);
        Manifest.Title = TEXT("塔防测试地图");
        Manifest.Author = TEXT("AGE");
        Manifest.Version = 3;
        return Manifest;
    }

    FAkUGCRpgPackage PackedMap()
    {
        FAkUGCRpgPackage Package;
        FAkUGCRpgPackageCodec::Pack(MapDoc(), Identity(), Package, nullptr);
        return Package;
    }

    /** Replaces the first occurrence of Needle, so a tampered package stays a valid container. */
    FString ReplaceOnce(const FString& Text, const FString& Needle, const FString& With)
    {
        FString Result = Text;
        Result.ReplaceInline(*Needle, *With, ESearchCase::CaseSensitive);
        return Result;
    }

    /** Rewrites a serialized container structurally, so tests never depend on the writer's whitespace. */
    FString Mutate(const FString& Json, TFunctionRef<void(TSharedRef<FJsonObject>)> Change)
    {
        TSharedPtr<FJsonObject> Root;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()) { return Json; }
        Change(Root.ToSharedRef());
        FString Out;
        FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Out));
        return Out;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPackageFormatTest, "AkUGC.Core.Rpg.PackageFormat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPackageFormatTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgPackageTestsPrivate;

    const FAkUGCRpgPackage Package = PackedMap();
    TestEqual(TEXT("document is stored"), Package.DocumentJson.IsEmpty(), false);
    TestEqual(TEXT("format version is stamped"), Package.Manifest.FormatVersion, AkUGCRpgPackLimits::FormatVersion);
    TestEqual(TEXT("content hash is sha256 hex"), Package.Manifest.ContentHash.Len(), 64);
    TestEqual(TEXT("sound assets are de-duplicated and sorted"), FString::Join(Package.Manifest.SoundAssets, TEXT("|")),
        FString(TEXT("/Game/Audio/Hit|/Game/Audio/Swing")));
    TestTrue(TEXT("packed package verifies"), FAkUGCRpgPackageCodec::Verify(Package, nullptr));

    FString Json;
    TestTrue(TEXT("serialize succeeds"), FAkUGCRpgPackageCodec::Serialize(Package, Json, nullptr));
    TestTrue(TEXT("container names its format"), Json.Contains(TEXT("\"akugc.rpg.map\"")));
    FString Again;
    TestTrue(TEXT("serialize is deterministic"), FAkUGCRpgPackageCodec::Serialize(Package, Again, nullptr));
    TestEqual(TEXT("identical bytes"), Again, Json);

    FAkUGCRpgPackage Read;
    FString Error;
    TestTrue(TEXT("deserialize succeeds"), FAkUGCRpgPackageCodec::Deserialize(Json, Read, &Error));
    TestEqual(TEXT("no error"), Error, FString());
    TestEqual(TEXT("title survives"), Read.Manifest.Title, Package.Manifest.Title);
    TestEqual(TEXT("author survives"), Read.Manifest.Author, FString(TEXT("AGE")));
    TestEqual(TEXT("version survives"), Read.Manifest.Version, 3);
    TestEqual(TEXT("id survives"), Read.Manifest.PackageId.ToString(), Package.Manifest.PackageId.ToString());
    TestEqual(TEXT("hash survives"), Read.Manifest.ContentHash, Package.Manifest.ContentHash);
    TestEqual(TEXT("document text is canonical"), Read.DocumentJson, Package.DocumentJson);
    TestTrue(TEXT("repacking the read package yields the same bytes"),
        FAkUGCRpgPackageCodec::Serialize(Read, Again, nullptr) && Again == Json);

    // The hash covers the document only, so editing a manifest label never invalidates a shipped map.
    FAkUGCRpgPackage Renamed = Package;
    Renamed.Manifest.Title = TEXT("改名后的地图");
    TestTrue(TEXT("manifest edits keep the hash valid"), FAkUGCRpgPackageCodec::Verify(Renamed, nullptr));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPackageValidationTest, "AkUGC.Core.Rpg.PackageValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPackageValidationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgPackageTestsPrivate;

    FString Json;
    FAkUGCRpgPackage Package = PackedMap();
    TestTrue(TEXT("baseline serializes"), FAkUGCRpgPackageCodec::Serialize(Package, Json, nullptr));

    FAkUGCRpgPackage Out;
    FString Error;

    // Identity problems are caught before anything reaches the disk.
    FAkUGCRpgPackageManifest Bad = Identity();
    Bad.PackageId = FGuid();
    TestFalse(TEXT("missing id is rejected"), FAkUGCRpgPackageCodec::Pack(MapDoc(), Bad, Out, &Error));
    TestTrue(TEXT("error mentions the id"), Error.Contains(TEXT("GUID")));

    Bad = Identity();
    Bad.Title = TEXT("   ");
    TestFalse(TEXT("blank title is rejected"), FAkUGCRpgPackageCodec::Pack(MapDoc(), Bad, Out, &Error));

    Bad = Identity();
    Bad.Title = FString::ChrN(AkUGCRpgPackLimits::MaxTitleCharacters + 1, TEXT('a'));
    TestFalse(TEXT("long title is rejected"), FAkUGCRpgPackageCodec::Pack(MapDoc(), Bad, Out, &Error));

    Bad = Identity();
    Bad.Author = FString::ChrN(AkUGCRpgPackLimits::MaxAuthorCharacters + 1, TEXT('b'));
    TestFalse(TEXT("long author is rejected"), FAkUGCRpgPackageCodec::Pack(MapDoc(), Bad, Out, &Error));

    Bad = Identity();
    Bad.Version = 0;
    TestFalse(TEXT("version zero is rejected"), FAkUGCRpgPackageCodec::Pack(MapDoc(), Bad, Out, &Error));

    Bad = Identity();
    Bad.Version = AkUGCRpgPackLimits::MaxVersion + 1;
    TestFalse(TEXT("huge version is rejected"), FAkUGCRpgPackageCodec::Pack(MapDoc(), Bad, Out, &Error));

    // Container problems.
    TestFalse(TEXT("non-JSON is rejected"), FAkUGCRpgPackageCodec::Deserialize(TEXT("not json"), Out, &Error));
    TestFalse(TEXT("foreign format is rejected"),
        FAkUGCRpgPackageCodec::Deserialize(ReplaceOnce(Json, TEXT("akugc.rpg.map"), TEXT("akugc.other.map")), Out, &Error));
    TestFalse(TEXT("future format version is rejected"),
        FAkUGCRpgPackageCodec::Deserialize(Mutate(Json, [](TSharedRef<FJsonObject> Root)
        {
            Root->SetNumberField(TEXT("formatVersion"), AkUGCRpgPackLimits::FormatVersion + 1);
        }), Out, &Error));
    TestFalse(TEXT("missing document is rejected"),
        FAkUGCRpgPackageCodec::Deserialize(Mutate(Json, [](TSharedRef<FJsonObject> Root)
        {
            Root->RemoveField(TEXT("document"));
        }), Out, &Error));
    TestFalse(TEXT("empty title in a file is rejected"),
        FAkUGCRpgPackageCodec::Deserialize(Mutate(Json, [](TSharedRef<FJsonObject> Root)
        {
            const TSharedPtr<FJsonObject>* Manifest = nullptr;
            if (Root->TryGetObjectField(TEXT("manifest"), Manifest) && Manifest) { (*Manifest)->SetStringField(TEXT("title"), TEXT("")); }
        }), Out, &Error));
    TestFalse(TEXT("unknown manifest field is rejected"),
        FAkUGCRpgPackageCodec::Deserialize(Mutate(Json, [](TSharedRef<FJsonObject> Root)
        {
            const TSharedPtr<FJsonObject>* Manifest = nullptr;
            if (Root->TryGetObjectField(TEXT("manifest"), Manifest) && Manifest) { (*Manifest)->SetStringField(TEXT("dlc"), TEXT("x")); }
        }), Out, &Error));

    // A tampered document breaks the published hash; this is the only integrity gate.
    FAkUGCRpgPackage Tampered = Package;
    Tampered.DocumentJson = ReplaceOnce(Tampered.DocumentJson, TEXT("Package Test Map"), TEXT("Cheated Map"));
    TestFalse(TEXT("tampered document fails verification"), FAkUGCRpgPackageCodec::Verify(Tampered, &Error));
    TestTrue(TEXT("error mentions the hash"), Error.Contains(TEXT("hash")));
    Error.Reset();
    FString TamperedJson;
    TestTrue(TEXT("tampered package still serializes"), FAkUGCRpgPackageCodec::Serialize(Tampered, TamperedJson, nullptr));
    TestFalse(TEXT("tampered file is rejected on load"), FAkUGCRpgPackageCodec::Deserialize(TamperedJson, Out, &Error));

    // A document that is simply invalid never becomes a package.
    FAkUGCRpgDocument Broken = MapDoc();
    Broken.Units.Reset();
    FAkUGCRpgPackage Unused;
    TestFalse(TEXT("invalid document is rejected"), FAkUGCRpgPackageCodec::Pack(Broken, Identity(), Unused, &Error));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPackLibraryTest, "AkUGC.Core.Rpg.PackLibrary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPackLibraryTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgPackageTestsPrivate;

    const FAkUGCRpgPackage Package = PackedMap();
    const FString Directory = FAkUGCRpgPackLibrary::InstallDirectory();
    TestTrue(TEXT("install directory lives under Saved"), Directory.StartsWith(FPaths::ProjectSavedDir()));

    FString Path;
    FString Error;
    TestTrue(TEXT("package path is derived from the id"),
        FAkUGCRpgPackLibrary::PackagePath(Package.Manifest.PackageId, Path, &Error));
    TestTrue(TEXT("path stays inside the install directory"), Path.StartsWith(Directory));
    TestEqual(TEXT("extension is .rpkg"), FPaths::GetExtension(Path), FString(TEXT("rpkg")));

    TestTrue(TEXT("install succeeds"), FAkUGCRpgPackLibrary::Install(Package, Path, &Error));
    TestEqual(TEXT("no install error"), Error, FString());
    TestTrue(TEXT("file exists"), IFileManager::Get().FileExists(*Path));

    TArray<FAkUGCRpgPackEntry> Entries;
    TArray<FString> Warnings;
    TestTrue(TEXT("listing succeeds"), FAkUGCRpgPackLibrary::ListInstalled(Entries, &Warnings));
    const FAkUGCRpgPackEntry* Mine = Entries.FindByPredicate([&Package](const FAkUGCRpgPackEntry& Entry)
    {
        return Entry.Manifest.PackageId == Package.Manifest.PackageId;
    });
    TestNotNull(TEXT("installed package is listed"), Mine);
    if (Mine)
    {
        TestEqual(TEXT("listed title matches"), Mine->Manifest.Title, Package.Manifest.Title);
        TestEqual(TEXT("listed version matches"), Mine->Manifest.Version, Package.Manifest.Version);
        TestEqual(TEXT("listed path matches"), Mine->Path, Path);
    }

    // Reinstalling the same map replaces its file instead of adding a second copy.
    const int32 CountBefore = Entries.Num();
    FAkUGCRpgPackage Updated = Package;
    Updated.Manifest.Version = 4;
    TestTrue(TEXT("reinstall succeeds"), FAkUGCRpgPackLibrary::Install(Updated, Path, &Error));
    Entries.Reset();
    TestTrue(TEXT("relisting succeeds"), FAkUGCRpgPackLibrary::ListInstalled(Entries, &Warnings));
    TestEqual(TEXT("no duplicate entry"), Entries.Num(), CountBefore);
    FAkUGCRpgPackEntry Read;
    FAkUGCRpgPackage Reinstalled;
    TestTrue(TEXT("reinstalled package loads"), FAkUGCRpgPackLibrary::ReadFile(Path, Reinstalled, &Error));
    TestEqual(TEXT("reinstalled version is the new one"), Reinstalled.Manifest.Version, 4);

    // A package whose hash does not match never touches the disk.
    FAkUGCRpgPackage Tampered = Package;
    Tampered.Manifest.Version = 9;
    Tampered.DocumentJson = ReplaceOnce(Tampered.DocumentJson, TEXT("Package Test Map"), TEXT("Cheated Map"));
    FString TamperedPath;
    TestFalse(TEXT("tampered install is rejected"), FAkUGCRpgPackLibrary::Install(Tampered, TamperedPath, &Error));

    // A corrupt file stays on disk but is reported and skipped instead of breaking the whole list.
    const FString CorruptPath = Directory / TEXT("corrupt_package_test.rpkg");
    TestTrue(TEXT("corrupt file is written"), FFileHelper::SaveStringToFile(FString(TEXT("{\"format\":\"junk\"}")), *CorruptPath));
    Entries.Reset();
    Warnings.Reset();
    TestTrue(TEXT("listing survives a corrupt file"), FAkUGCRpgPackLibrary::ListInstalled(Entries, &Warnings));
    TestTrue(TEXT("corrupt file is reported"), Warnings.Num() >= 1);
    TestNull(TEXT("corrupt file is not listed"), Entries.FindByPredicate([](const FAkUGCRpgPackEntry& Entry)
    {
        return Entry.Path.EndsWith(TEXT("corrupt_package_test.rpkg"));
    }));
    IFileManager::Get().Delete(*CorruptPath, false, true, true);

    TestTrue(TEXT("uninstall succeeds"), FAkUGCRpgPackLibrary::Uninstall(Package.Manifest.PackageId, &Error));
    TestFalse(TEXT("file is gone"), IFileManager::Get().FileExists(*Path));
    TestFalse(TEXT("uninstalling twice is rejected"), FAkUGCRpgPackLibrary::Uninstall(Package.Manifest.PackageId, &Error));
    TestFalse(TEXT("invalid id cannot be uninstalled"), FAkUGCRpgPackLibrary::Uninstall(FGuid(), &Error));

    return true;
}
#endif
