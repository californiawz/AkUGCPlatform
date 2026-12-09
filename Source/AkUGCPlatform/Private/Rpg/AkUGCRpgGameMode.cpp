#include "Rpg/AkUGCRpgGameMode.h"
#include "Rpg/AkUGCRpgNetSubsystem.h"
#include "Rpg/AkUGCRpgPlayerController.h"
#include "Rpg/AkUGCRpgHUD.h"
#include "Rpg/AkUGCRpgWorldSubsystem.h"
#include "Algo/AllOf.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"
#include "Rpg/AkUGCRpgPackage.h"

namespace
{
    /** -RpgNet=host turns the freshly started single-player world into the authority of a lockstep room. */
    void StartRoomIfRequested(UWorld* World)
    {
        if (!World || UAkUGCRpgNetSubsystem::RequestedRole() != EAkUGCRpgRoomRole::Host) { return; }
        auto* Net = World->GetSubsystem<UAkUGCRpgNetSubsystem>();
        FString RoomError;
        if (!Net || !Net->StartHost(RoomError))
        {
            // A room that cannot start must not cost the match: the world it already started stays playable solo.
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpg] Room start failed, playing standalone: %s"), *RoomError);
        }
    }
}

AAkUGCRpgGameMode::AAkUGCRpgGameMode()
{
    PlayerControllerClass = AAkUGCRpgPlayerController::StaticClass();
    HUDClass = AAkUGCRpgHUD::StaticClass();
}

void AAkUGCRpgGameMode::BeginPlay()
{
    Super::BeginPlay();
    auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    if (!Rpg) { return; }
    FString Error, Json, Example = TEXT("VillageRpg");
    FString Requested;
    if (FParse::Value(FCommandLine::Get(), TEXT("RpgExample="), Requested))
    {
        // Plain names only, so the override can never leave Content/Rpg/Examples.
        const bool bPlain = !Requested.IsEmpty() && Requested.Len() <= 64
            && Algo::AllOf(Requested, [](TCHAR C) { return FChar::IsAlnum(C) || C == TEXT('_'); });
        if (bPlain) { Example = Requested; }
        else { UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpg] Ignoring invalid -RpgExample value.")); }
    }
    // An installed map package always wins over the example switch: the command line names what to play.
    FString PackId, PackPath;
    if (FParse::Value(FCommandLine::Get(), TEXT("RpgPack="), PackId))
    {
        FGuid Id;
        if ((FGuid::Parse(PackId, Id) || FGuid::ParseExact(PackId, EGuidFormats::Digits, Id))
            && FAkUGCRpgPackLibrary::PackagePath(Id, PackPath, &Error))
        {
            // ReadFile verifies the content hash, so a tampered or half-copied package never starts.
            FAkUGCRpgPackage Package;
            if (FAkUGCRpgPackLibrary::ReadFile(PackPath, Package, &Error))
            {
                const bool Loaded = Rpg->LoadProjectJson(Package.DocumentJson, Error) && Rpg->StartProject(Error);
                if (!Loaded) { UE_LOG(LogTemp, Error, TEXT("[AkUGCRpg] Map package start failed: %s"), *Error); }
                else { StartRoomIfRequested(GetWorld()); }
                return;
            }
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpg] Map package rejected: %s"), *Error);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpg] Ignoring invalid -RpgPack value."));
        }
        // Fall through to the companion example so a broken package still lands in a playable map.
    }
    const FString Path = FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / (Example + TEXT(".json"));
    const bool Loaded = AkUGCInputBudget::LoadTextFile(Path, 1024*1024, TEXT("RPG example"), Json, &Error)
        && Rpg->LoadProjectJson(Json, Error);
    if (!Loaded || !Rpg->StartProject(Error))
    {
        UE_LOG(LogTemp, Error, TEXT("[AkUGCRpg] Document start failed: %s"), *Error);
        return;
    }
    StartRoomIfRequested(GetWorld());
}
