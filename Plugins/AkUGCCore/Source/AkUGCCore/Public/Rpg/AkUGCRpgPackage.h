#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "AkUGCRpgPackage.generated.h"

/** Distribution limits of one authored map package; every field is author-supplied or file-supplied. */
namespace AkUGCRpgPackLimits
{
    /** Container format marker; Deserialize rejects anything else so a stray JSON file is never installed. */
    inline constexpr const TCHAR* Format = TEXT("akugc.rpg.map");
    /** Container revision. Bumping it invalidates every older package instead of guessing. */
    inline constexpr int32 FormatVersion = 1;
    inline constexpr int32 MaxTitleCharacters = 64;
    inline constexpr int32 MaxAuthorCharacters = 64;
    inline constexpr int32 MaxVersion = 1000000;
    inline constexpr int32 MaxSoundAssets = 32;
    /** A package is a document plus a small manifest, so the document budget plus headroom is enough. */
    inline constexpr int64 MaxPackageBytes = 2 * 1024 * 1024;
}

/**
 * Public identity of one distributed map (war3's "map" as a shareable unit).
 *
 * The ID is stable across versions of the same map so an install replaces the older copy instead of
 * piling up duplicates; Version is the author's own counter and only ever moves forward.
 */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgPackageManifest
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    FGuid PackageId;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    FString Title;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    FString Author;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    int32 Version = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    int32 FormatVersion = AkUGCRpgPackLimits::FormatVersion;
    /** SHA-256 of the canonical document JSON; the only integrity anchor of the package. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    FString ContentHash;
    /** Content paths the map plays, sorted and de-duplicated so a distributor knows what to ship. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    TArray<FString> SoundAssets;
};

/** One shareable map: identity plus the authored document that runs it. */
struct AKUGCCORE_API FAkUGCRpgPackage
{
    FAkUGCRpgPackageManifest Manifest;
    /** Canonical document JSON text; always produced by FAkUGCRpgDocumentCodec::ToJson. */
    FString DocumentJson;
};

/** Installed package as listed by the library, without loading the whole document. */
USTRUCT(BlueprintType)
struct AKUGCCORE_API FAkUGCRpgPackEntry
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    FAkUGCRpgPackageManifest Manifest;
    /** Where the .rpkg sits on this machine, so a caller can hand it to another player as a file. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UGC|RPG Pack")
    FString Path;
};

/**
 * RPG map package codec.
 *
 * The container is JSON: a fixed header, the manifest, and the document as a nested object. Integrity is
 * anchored on the canonical document JSON, so key order, whitespace or manifest edits can never change the
 * hash the author published, while any document edit breaks verification.
 */
class AKUGCCORE_API FAkUGCRpgPackageCodec
{
public:
    /** Builds a package from the document and an author-supplied identity; fills the hash, assets and format. */
    static bool Pack(const FAkUGCRpgDocument& Document, const FAkUGCRpgPackageManifest& Identity,
        FAkUGCRpgPackage& OutPackage, FString* Error = nullptr);

    /** Writes the container. Two calls on the same package produce identical bytes. */
    static bool Serialize(const FAkUGCRpgPackage& Package, FString& OutJson, FString* Error = nullptr);

    /** Reads and fully verifies a container; a package that fails here is never installed or run. */
    static bool Deserialize(const FString& Json, FAkUGCRpgPackage& OutPackage, FString* Error = nullptr);

    /** SHA-256 hex of the canonical form of DocumentJson, i.e. of the parsed document re-serialized. */
    static FString ComputeContentHash(const FString& DocumentJson, FString* Error = nullptr);

    /** Re-checks the manifest hash against the document; every load path must call this. */
    static bool Verify(const FAkUGCRpgPackage& Package, FString* Error = nullptr);
};

/**
 * Local package library: the maps a player or author has installed.
 *
 * Files live in Saved/Rpg/Packs so installing never touches Content, which is read-only in a shipped build.
 * Every entry is verified on read; a corrupt file is reported and skipped, never executed.
 */
class AKUGCCORE_API FAkUGCRpgPackLibrary
{
public:
    static FString InstallDirectory();

    /** Absolute path of the file this package owns; installing the same ID overwrites it. */
    static bool PackagePath(const FGuid& PackageId, FString& OutPath, FString* Error = nullptr);

    /** Serializes, writes, then reads back and verifies; a failed write leaves no half-installed map. */
    static bool Install(const FAkUGCRpgPackage& Package, FString& OutPath, FString* Error = nullptr);

    static bool ReadFile(const FString& Path, FAkUGCRpgPackage& OutPackage, FString* Error = nullptr);

    /** Verified installed packages sorted by title then id, so the list order never depends on the file system. */
    static bool ListInstalled(TArray<FAkUGCRpgPackEntry>& OutEntries, TArray<FString>* OutWarnings = nullptr);

    static bool Uninstall(const FGuid& PackageId, FString* Error = nullptr);
};
