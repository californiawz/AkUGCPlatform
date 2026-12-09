#pragma once
#include "GameFramework/GameModeBase.h"
#include "AkUGCRpgGameMode.generated.h"

UCLASS()
class AKUGCPLATFORM_API AAkUGCRpgGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AAkUGCRpgGameMode();
    virtual void BeginPlay() override;
};
