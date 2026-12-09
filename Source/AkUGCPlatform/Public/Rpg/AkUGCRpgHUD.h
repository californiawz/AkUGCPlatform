#pragma once
#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "AkUGCRpgHUD.generated.h"

/** One clickable button of the authored dialog panel; rebuilt every DrawHUD so hit tests use the drawn layout. */
struct FAkUGCRpgDialogHit
{
    FName DialogId;
    FName ButtonId;
    FBox2D Rect = FBox2D(ForceInit);
    bool bEnabled = true;
};

UCLASS()
class AKUGCPLATFORM_API AAkUGCRpgHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;

    /** Dialog drawn last frame, or NAME_None when no authored dialog is visible. Clicks are modal while set. */
    FName GetDrawnDialogId() const { return DrawnDialogId; }
    /** Button under a screen position of the drawn dialog, or nullptr when the click misses every button. */
    const FAkUGCRpgDialogHit* HitDialogButton(const FVector2D& Screen) const;
    /** F9 toggles the quest log; the dialog panel is never hidden because the document owns its visibility. */
    void ToggleQuestLog() { bShowQuestLog = !bShowQuestLog; }
    bool IsQuestLogVisible() const { return bShowQuestLog; }

private:
    TArray<FAkUGCRpgDialogHit> DialogHits;
    FName DrawnDialogId = NAME_None;
    bool bShowQuestLog = true;
};
