#pragma once
#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgSpectator.h"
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

struct FAkUGCRpgDocument;
struct FAkUGCRpgSnapshot;

UCLASS()
class AKUGCPLATFORM_API AAkUGCRpgHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
    /** Drops the per-frame caches (dialog hits, drawn panel id) instead of leaving them to a dying world. */
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    /** Dialog drawn last frame, or NAME_None when no authored dialog is visible. Clicks are modal while set. */
    FName GetDrawnDialogId() const { return DrawnDialogId; }
    /** Button under a screen position of the drawn dialog, or nullptr when the click misses every button. */
    const FAkUGCRpgDialogHit* HitDialogButton(const FVector2D& Screen) const;
    /** F9 toggles the quest log; the dialog panel is never hidden because the document owns its visibility. */
    void ToggleQuestLog() { bShowQuestLog = !bShowQuestLog; }
    bool IsQuestLogVisible() const { return bShowQuestLog; }
    /** F10 toggles the trigger debugger overlay; tracing itself is switched by the RpgDebug exec command. */
    void ToggleDebugView() { bShowDebugView = !bShowDebugView; }
    bool IsDebugViewVisible() const { return bShowDebugView; }
    /** T: cycles which side a spectator follows (All -> Friendly -> Hostile -> Neutral). */
    void CycleSpectatorFollow();
    EAkUGCRpgSpectatorFollow GetSpectatorFollow() const { return SpectatorFollow; }

private:
    /** Left-side trigger debugger overlay: newest traced actions plus the values the next action will see. */
    void DrawDebugOverlay(const FAkUGCRpgSnapshot& Snapshot, const FAkUGCRpgDocument& Document);
    /** "等待主机 / 已断开" banner; reads the net subsystem's link state and nothing else. */
    void DrawLinkHint();
    /** Spectator read-out: frame, per-side counts, and the followed side. */
    void DrawSpectatorPanel();
    /** Which side the spectator is watching; cycled with T. */
    EAkUGCRpgSpectatorFollow SpectatorFollow = EAkUGCRpgSpectatorFollow::All;
    /** Authored HUD layout: anchored text/bar/panel elements from the document, drawn below the modal dialog. */
    void DrawAuthoredUi(const FAkUGCRpgSnapshot& Snapshot, const FAkUGCRpgDocument& Document);
    TArray<FAkUGCRpgDialogHit> DialogHits;
    FName DrawnDialogId = NAME_None;
    bool bShowQuestLog = true;
    bool bShowDebugView = false;
};
