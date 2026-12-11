#pragma once
#include "Game/AkUGCPlayerController.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgSelection.h"
#include "Rpg/AkUGCRpgSpectator.h"
#include "AkUGCRpgPlayerController.generated.h"

class UAkUGCRpgNetSubsystem;
class SWidget;

UCLASS()
class AKUGCPLATFORM_API AAkUGCRpgPlayerController : public AAkUGCPlayerController
{
    GENERATED_BODY()
public:
    virtual void SetupInputComponent() override;
    /** War3 操作层：左键选择、右键下令、WASD/QE 是技能与指令，相机只吃边缘滚屏、滚轮与中键拖拽。 */
    virtual bool AllowsRawCameraInput() const override { return false; }
    /** 拖选框期间不滚屏：光标顶到屏幕边缘是为了框住远处单位，不是为了让画面跟着跑。 */
    virtual bool IsCameraPanSuspended() const override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;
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
    /** Exec: RpgNet host|join opens a lockstep room on this machine; RpgNet off returns to standalone. */
    UFUNCTION(Exec)
    void RpgNet(const FString& Mode);
    /**
     * Exec: RpgLobby <op> [args] drives the war3 style lobby - open | show | map <n|title> | slot <n> |
     * team <n> | ready [0|1] | close <n> | reopen <n> | shuffle | say <text> | start | leave.
     * The host runs it directly; a guest's verb is forwarded as an intent, and only the host's answer is law.
     */
    UFUNCTION(Exec)
    void RpgLobby(const FString& Args);
    /**
     * Exec: `RpgCamera <distance>` parks the overview camera at that distance (clamped to 500–9000).
     *
     * A developer affordance: the wheel is fine interactively but useless from a script, and "take one close-up" needs
     * an exact framing instead of twenty scroll steps.
     */
    UFUNCTION(Exec)
    void RpgCamera(float Distance);
    /** Exec: RpgLobbyUI [1|0] shows or hides the lobby panel; no argument toggles it. */
    UFUNCTION(Exec)
    void RpgLobbyUI(const FString& Args);
    /** Exec / R key: ask the host to put this machine back in the seat it was kicked from. */
    UFUNCTION(Exec)
    void RpgRejoin(const FString& Args);
    /** The one path both the R key and the probe take, so the acceptance run exercises the player's entry. */
    void RequestRejoin();
    /** Asks the host for a state pack instead of a replay (see ServerRpgStateRequest). */
    void RequestStateResync();
    /** 当前选择（单位 id）、拖拽中的选框、以及"攻击移动已就绪"——都只是输入层状态，不参与模拟。 */
    FName GetSelectedEntity() const { return Selection.GetPrimary(); }
    const FAkUGCRpgSelection& GetSelection() const { return Selection; }
    FBox2D GetSelectionBox() const { return bSelecting ? FBox2D(SelectionStart, SelectionEnd) : FBox2D(ForceInit); }
    bool IsAttackingMove() const { return bAttackMoveArmed; }
    /** T: cycle the side a spectator follows. */
    void CycleSpectatorFollow();
    /** M: cycle the spectator camera between the side's centroid and a single unit. */
    void CycleSpectatorMode();
    /** One line for the HUD: what the spectator camera is currently looking at. */
    FString DescribeSpectatorCamera() const { return SpectatorCamera.Describe(); }
    /** Opens or closes the room panel. Clicks inside it come back through SubmitLobbyOp. */
    void ShowLobbyPanel(bool bShow);
    bool IsLobbyPanelVisible() const { return LobbyWidget.IsValid(); }
    /** Same as ShowLobbyPanel(false), bound to the panel's own close button. */
    void HideLobbyPanel() { ShowLobbyPanel(false); }
    void ToggleLobbyPanel() { ShowLobbyPanel(!IsLobbyPanelVisible()); }
    /** One lobby verb from the panel, routed exactly like the exec form: host applies, guest asks. */
    void SubmitLobbyOp(const FString& Op, const FString& Arg);

    // --- Lockstep transport. The protocol itself lives in AkUGCCore; these calls only carry it over the wire.
    /**
     * Guest -> host: take a seat in the room. RequestedSlot names the seat this client wants back after a drop;
     * empty means "any free seat". The host reclaims a released seat instead of seating the guest elsewhere,
     * because a player's inventory and hero live on the slot the relay gave up.
     */
    UFUNCTION(Server, Reliable)
    void ServerRpgJoin(const FString& RequestedSlot);
    /** Guest -> host: the intent this guest stamped for a given frame. */
    UFUNCTION(Server, Reliable)
    void ServerRpgCommand(const FString& CommandJson);
    /** Guest -> host: the state hash of a frame it just applied, so the host can catch a divergence. */
    UFUNCTION(Server, Reliable)
    void ServerRpgHash(int32 Frame, const FString& Hash);
    /** Host -> guest: your seat, the room's seat order everyone must apply commands in, the map document and its hash. */
    UFUNCTION(Client, Reliable)
    void ClientRpgJoined(int32 Slot, const FString& PlayerId, const TArray<FString>& RoomPlayers,
        const FString& DocumentJson, const FString& MapHash);
    /** Host -> guest: a committed frame with one command per slot. */
    UFUNCTION(Client, Reliable)
    void ClientRpgFrame(const FString& FrameJson);
    /** Guest -> host: "I am missing frames From..To, please send them again" (the hole is the guest's knowledge). */
    UFUNCTION(Server, Reliable)
    void ServerRpgFrameRequest(int32 From, int32 To);
    /**
     * Guest -> host: "put me back in the seat I was kicked from". The ticket is what makes the claim meaningful -
     * the seat name is self-reported, so the host checks it against the ticket it issued when it seated this player.
     */
    UFUNCTION(Server, Reliable)
    void ServerRpgRejoin(const FString& RequestedSlot, const FString& Ticket);
    /** Host -> guest: the rejoin ticket for this seat, sent when the seat is handed out. */
    UFUNCTION(Client, Reliable)
    void ClientRpgTicket(int32 Seat, const FString& Ticket);
    /** Host -> guest: the rejoin was refused, with the reason the player gets to read. */
    UFUNCTION(Client, Reliable)
    void ClientRpgRejoinFailed(const FString& Reason);
    /** Host -> guest: the rejoin header (who, which map, how many frames are coming). */
    UFUNCTION(Client, Reliable)
    void ClientRpgRejoin(int32 Slot, const FString& PlayerId, const TArray<FString>& RoomPlayers,
        const FString& DocumentJson, const FString& MapHash, int32 TotalFrames);
    /** Host -> guest: one slice of the replay, so a long rejoin has visible progress instead of one big payload. */
    UFUNCTION(Client, Reliable)
    void ClientRpgRejoinChunk(int32 Index, int32 ChunkCount, const TArray<FString>& Frames);
    /**
     * Guest -> host: "send me the state of the frame you are on instead of the replay".
     *
     * A replay needs the host to still hold the whole command log; a state pack is one message and works at any point
     * in the match. Same ticket as a rejoin, because it hands out the whole world.
     */
    UFUNCTION(Server, Reliable)
    void ServerRpgStateRequest(const FString& RequestedSlot, const FString& Ticket);
    /** Host -> guest: one state pack; the guest adopts it and continues from the frame it describes. */
    UFUNCTION(Client, Reliable)
    void ClientRpgStateSnapshot(const FString& PackJson);

    /** Guest -> host: which chunks it holds, highest first. Bit i of Bitmap means (Highest - i) is held. */
    UFUNCTION(Server, Reliable)
    void ServerRpgRejoinAck(int32 Highest, int32 Bitmap);
    /** Guest -> host: "I can no longer play this match, don't wait for me" (its seat becomes a spectator seat). */
    UFUNCTION(Server, Reliable)
    void ServerRpgSpectate();
    /** Host -> guest: the match has already diverged; stop pretending the two worlds still agree. */
    UFUNCTION(Client, Reliable)
    void ClientRpgDesync(const FString& Detail);
    /** Host -> guest: the room is gone. */
    UFUNCTION(Client, Reliable)
    void ClientRpgClosed(const FString& Reason);
    /** Guest -> host: one lobby verb, forwarded verbatim; the host decides whether it is allowed. */
    UFUNCTION(Server, Reliable)
    void ServerRpgLobbyIntent(const FString& Op, const FString& Arg);
    /** Host -> guest: the seat name this connection holds, so the guest can find its own row in the snapshot. */
    UFUNCTION(Client, Reliable)
    void ClientRpgLobbySeat(const FString& Name);
    /** Host -> guest: the whole lobby, roster and map list included, so a guest renders the host's truth. */
    UFUNCTION(Client, Reliable)
    void ClientRpgLobbyState(const FString& LobbyJson);
private:
    /** The Slate room panel, created on first show and dropped when it closes. */
    TSharedPtr<class SAkUGCRpgLobbyPanel> LobbyPanel;
    /** Exactly the widget that was handed to the viewport, so removal is guaranteed to match the add. */
    TSharedPtr<SWidget> LobbyWidget;
    /** Spectator camera: where to look when following a side, with the switch blend. */
    FAkUGCRpgSpectatorCamera SpectatorCamera;
    double SpectatorLogCooldown = 0.0;
    /** Spectating seconds accumulated, and whether the probe already demonstrated focus mode. */
    double SpectatorSeconds = 0.0;
    bool bSpectatorModeCycled = false;
    bool bSpectatorBoostDemoed = false;
    void UseSlot1() { RpgUseItem(1); }
    void UseSlot2() { RpgUseItem(2); }
    void UseSlot3() { RpgUseItem(3); }
    void UseSlot4() { RpgUseItem(4); }
    void UseSlot5() { RpgUseItem(5); }
    void UseSlot6() { RpgUseItem(6); }
    FName UnitUnderCursor() const;
    /** -RpgPlayer=player_2 asks the host for that authored seat; empty means any free one. */
    static FString RequestedSlotName();
    /** Ability id behind a quick-cast slot, resolved off the authored document so every peer agrees. */
    FName AbilityForSlot(int32 Slot) const;
    /** The room, but only while it is actually running: standalone play keeps calling the runtime directly. */
    UAkUGCRpgNetSubsystem* Room() const;
    bool RouteCommand(EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
        const FVector& Location, int32 Slot, bool bAttackMove = false, const TArray<FName>& ExtraUnits = TArray<FName>());
    /**
     * Runs an order straight against the local runtime, for when there is no room to route it through.
     *
     * Single player has no relay, and routing without a relay is a no-op: without this, right-clicking in a solo game
     * did nothing at all. Returns false (and fills OutError) when the runtime refused the order.
     */
    bool ExecuteLocalOrder(EAkUGCRpgNetCommandType Type, FName Actor, FName Target, const FVector& Location,
        bool bAttackMove, const TArray<FName>& Units, FString& OutError);
    /** 本次下令的目标单位集合：选中的存活己方单位；为空时退回英雄。 */
    TArray<FName> CollectOrderUnits(FName& OutPrimary) const;
    void CastSlot1() { RpgCast(1); }
    void CastSlot2() { RpgCast(2); }
    void CastSlot3() { RpgCast(3); }
    void CastSlot4() { RpgCast(4); }
    void ClickWorld();
    /**
     * War3 的输入分层（塔防那套相机与左键语义原样保留在 AAkUGCPlayerController 里，本控制器换掉的是"鼠标说什么"
     * 这一层）：
     *  - 右键 = 智能指令：点地面移动、点敌人攻击、点可交互对象交谈/拾取；
     *  - 左键 = 选择（点选单位，拖拽框选）；对话框可见时左键只点按钮；
     *  - A + 点地面 = 攻击移动；空格 / F1 = 把镜头拉回英雄；
     *  - 滚轮缩放、中键拖拽平移+俯仰、边缘推屏沿用塔防相机。
     */
    void OrderAtCursor();
    /** 左键按下：开始选择（记录起点，之后拖出选框）。 */
    void BeginSelect();
    /** 左键松开：没有拖动就点选，拖动过就按框选处理。 */
    void EndSelect();
    /** A：下一次左/右键按"攻击移动"解释，直到点出一次。 */
    void ArmAttackMove();
    /** 空格 / F1：镜头回到英雄。 */
    void FocusHero();
    void BeginPan();
    void EndPan();
    /** 滚轮缩放与 PageUp/PageDown 俯仰：都转发给塔防相机，键位归 RPG 自己。 */
    void ZoomIn();
    void ZoomOut();
    /** L 开关滚转、逗号/句号微调：让第 86/87 轮的滚转对齐在真人试玩里能被看见。 */
    void ToggleRoll() { ToggleCameraRoll(); }
    void RollLeft() { AdjustCameraRoll(-5.0f); }
    void RollRight() { AdjustCameraRoll(5.0f); }
    void PitchUp();
    void PitchDown();
    void ToggleQuestLog();
    void ToggleDebugView();
    void InteractNearest();
    void AttackNearest();
    /** 选择状态与拖拽状态（只在本地控制器上有意义，不参与模拟）。 */
    FName SelectedEntity;
    bool bSelecting = false;
    FVector2D SelectionStart = FVector2D::ZeroVector;
    FVector2D SelectionEnd = FVector2D::ZeroVector;
    bool bAttackMoveArmed = false;
    /** 中键拖拽：按下位置与上一次位置；横向调滚转、纵向平移。 */
    bool bPanning = false;
    /** 拖拽期间滚转是否已被打开（`FAkUGCRpgCameraRoll::Dragged` 的开关出参）。 */
    bool bCameraRollDragging = false;
    FVector2D LastPanMouse = FVector2D::ZeroVector;
    void HintMessage(const FString& Text);
    /** Ctrl+数字存编队、数字呼出编队——War3 的两条快捷键。 */
    void GroupSlot(int32 Slot);
    void Group1() { GroupSlot(0); }
    void Group2() { GroupSlot(1); }
    void Group3() { GroupSlot(2); }
    void Group4() { GroupSlot(3); }
    void Group5() { GroupSlot(4); }
    void Group6() { GroupSlot(5); }
    void Group7() { GroupSlot(6); }
    void Group8() { GroupSlot(7); }
    void Group9() { GroupSlot(8); }
    void Group10() { GroupSlot(9); }
    /** 双击同一单位：选中同类型的全部存活单位。 */
    void SelectSameType(FName UnitId);
    /** 选择/编队变化后给玩家一句提示。 */
    void ReportSelection(const FString& Prefix);
    FAkUGCRpgSelection Selection;
    /** 编队/选中的清理节流：每半秒把死掉的单位剔出去。 */
    double SelectionPruneCooldown = 0.0;
    /** 上一次点选与它的时间，用来认双击（War3 的"选同类"入口）。 */
    FName LastClickedEntity;
    double LastClickSeconds = -1.0;
};
