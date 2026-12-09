#pragma once
#include "GameFramework/HUD.h"
#include "AkUGCRpgHUD.generated.h"

UCLASS()
class AKUGCPLATFORM_API AAkUGCRpgHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
};
