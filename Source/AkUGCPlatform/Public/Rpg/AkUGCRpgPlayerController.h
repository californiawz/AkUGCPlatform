#pragma once
#include "Game/AkUGCPlayerController.h"
#include "AkUGCRpgPlayerController.generated.h"

UCLASS()
class AKUGCPLATFORM_API AAkUGCRpgPlayerController : public AAkUGCPlayerController
{
    GENERATED_BODY()
public:
    virtual void SetupInputComponent() override;
    UFUNCTION(Exec)
    void RpgInteract(const FString& TargetId);
    UFUNCTION(Exec)
    void RpgAttack(const FString& TargetId);
    UFUNCTION(Exec)
    void RpgMove(float X, float Y);
    UFUNCTION(Exec)
    void RpgRestart();
    /** Exec: RpgCast <slot 1..4>. */
    UFUNCTION(Exec)
    void RpgCast(int32 Slot);
    /** Exec: RpgUseItem <slot 1..6>. */
    UFUNCTION(Exec)
    void RpgUseItem(int32 Slot);
    /** Exec: RpgClickDialog <dialogId> <buttonId>; drives the panel like a mouse click, for automation. */
    UFUNCTION(Exec)
    void RpgClickDialog(const FString& DialogId, const FString& ButtonId);
    /** Exec: RpgDebug <1|0> switches trigger tracing on or off (F10 shows the overlay). */
    UFUNCTION(Exec)
    void RpgDebug(int32 Enabled);
    /** Exec: RpgDebugClear drops the recorded trace without changing the tracing switch. */
    UFUNCTION(Exec)
    void RpgDebugClear();
private:
    void UseSlot1() { RpgUseItem(1); }
    void UseSlot2() { RpgUseItem(2); }
    void UseSlot3() { RpgUseItem(3); }
    void UseSlot4() { RpgUseItem(4); }
    void UseSlot5() { RpgUseItem(5); }
    void UseSlot6() { RpgUseItem(6); }
    FName UnitUnderCursor() const;
    void CastSlot1() { RpgCast(1); }
    void CastSlot2() { RpgCast(2); }
    void CastSlot3() { RpgCast(3); }
    void CastSlot4() { RpgCast(4); }
    void ClickWorld();
    void ToggleQuestLog();
    void ToggleDebugView();
    void InteractNearest();
    void AttackNearest();
};
