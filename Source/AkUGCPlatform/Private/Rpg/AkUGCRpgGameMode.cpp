#include "Rpg/AkUGCRpgGameMode.h"
#include "Rpg/AkUGCRpgPlayerController.h"
#include "Rpg/AkUGCRpgHUD.h"
#include "Rpg/AkUGCRpgWorldSubsystem.h"
#include "Algo/AllOf.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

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
    const FString Path = FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / (Example + TEXT(".json"));
    const bool Loaded = AkUGCInputBudget::LoadTextFile(Path, 1024*1024, TEXT("RPG example"), Json, &Error)
        && Rpg->LoadProjectJson(Json, Error);
    if (!Loaded || !Rpg->StartProject(Error))
    {
        UE_LOG(LogTemp, Error, TEXT("[AkUGCRpg] Document start failed: %s"), *Error);
    }
}
