#include "Rpg/AkUGCRpgPlayerController.h"
#include "Rpg/AkUGCRpgHUD.h"
#include "Rpg/AkUGCRpgLobbyPanel.h"
#include "Rpg/AkUGCRpgNetSubsystem.h"
#include "Rpg/AkUGCRpgScreenSelect.h"
#include "Rpg/AkUGCRpgWorldSubsystem.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void AAkUGCRpgPlayerController::SetupInputComponent()
{
    // Reuse camera update but not tower building / room / start bindings.
    APlayerController::SetupInputComponent();
    if (!InputComponent) { return; }
    // War3 输入层：相机（边缘推屏/缩放/平移）继续用塔防那套，这里换的是"鼠标说什么"。
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AAkUGCRpgPlayerController::OrderAtCursor);
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AAkUGCRpgPlayerController::BeginSelect);
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AAkUGCRpgPlayerController::EndSelect);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AAkUGCRpgPlayerController::BeginPan);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Released, this, &AAkUGCRpgPlayerController::EndPan);
    InputComponent->BindKey(EKeys::A, IE_Pressed, this, &AAkUGCRpgPlayerController::ArmAttackMove);
    InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AAkUGCRpgPlayerController::ZoomIn);
    InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AAkUGCRpgPlayerController::ZoomOut);
    InputComponent->BindKey(EKeys::PageUp, IE_Pressed, this, &AAkUGCRpgPlayerController::PitchUp);
    // 滚转：L 开关，逗号/句号微调。没有任何玩法作用，只是把拾取域与 HUD 的对齐做成看得见的。
    InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AAkUGCRpgPlayerController::ToggleRoll);
    InputComponent->BindKey(EKeys::Comma, IE_Pressed, this, &AAkUGCRpgPlayerController::RollLeft);
    InputComponent->BindKey(EKeys::Period, IE_Pressed, this, &AAkUGCRpgPlayerController::RollRight);
    InputComponent->BindKey(EKeys::PageDown, IE_Pressed, this, &AAkUGCRpgPlayerController::PitchDown);
    InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AAkUGCRpgPlayerController::FocusHero);
    InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AAkUGCRpgPlayerController::FocusHero);
    InputComponent->BindKey(EKeys::I, IE_Pressed, this, &AAkUGCRpgPlayerController::InteractNearest);
    // F 是"打最近"，因为空格在 War3 里是"镜头回英雄"。
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AAkUGCRpgPlayerController::AttackNearest);
    InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AAkUGCRpgPlayerController::RpgRestart);
    // 指令卡用字母，数字留给编队（War3 的排布）：QWER 技能，ZXCVBN 物品。
    InputComponent->BindKey(EKeys::Q, IE_Pressed, this, &AAkUGCRpgPlayerController::CastSlot1);
    InputComponent->BindKey(EKeys::W, IE_Pressed, this, &AAkUGCRpgPlayerController::CastSlot2);
    InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AAkUGCRpgPlayerController::CastSlot3);
    InputComponent->BindKey(EKeys::Z, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot1);
    InputComponent->BindKey(EKeys::X, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot2);
    InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot3);
    InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot4);
    InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot5);
    InputComponent->BindKey(EKeys::N, IE_Pressed, this, &AAkUGCRpgPlayerController::UseSlot6);
    // 数字：Ctrl+数字存编队，数字呼出（War3 的两条快捷键）。
    InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AAkUGCRpgPlayerController::Group1);
    InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AAkUGCRpgPlayerController::Group2);
    InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AAkUGCRpgPlayerController::Group3);
    InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AAkUGCRpgPlayerController::Group4);
    InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AAkUGCRpgPlayerController::Group5);
    InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AAkUGCRpgPlayerController::Group6);
    InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AAkUGCRpgPlayerController::Group7);
    InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AAkUGCRpgPlayerController::Group8);
    InputComponent->BindKey(EKeys::Nine, IE_Pressed, this, &AAkUGCRpgPlayerController::Group9);
    InputComponent->BindKey(EKeys::Zero, IE_Pressed, this, &AAkUGCRpgPlayerController::Group10);
    InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AAkUGCRpgPlayerController::ToggleQuestLog);
    InputComponent->BindKey(EKeys::F10, IE_Pressed, this, &AAkUGCRpgPlayerController::ToggleDebugView);
    // F8 is the room key: war3 opened its lobby with a hotkey, not with a console command.
    InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &AAkUGCRpgPlayerController::ToggleLobbyPanel);
    // R is the reconnect key: the HUD says "press R", so R has to be bound to the same path the probe uses.
    InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AAkUGCRpgPlayerController::RequestRejoin);
    // T cycles which side a spectator is following; the panel is the only place it matters.
    InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AAkUGCRpgPlayerController::CycleSpectatorFollow);
    InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AAkUGCRpgPlayerController::CycleSpectatorMode);
}

UAkUGCRpgNetSubsystem* AAkUGCRpgPlayerController::Room() const
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    return (Net && Net->IsActive()) ? Net : nullptr;
}

bool AAkUGCRpgPlayerController::RouteCommand(EAkUGCRpgNetCommandType Type, FName Actor, FName Key, FName Target,
    const FVector& Location, int32 Slot, bool bAttackMove, const TArray<FName>& ExtraUnits)
{
    UAkUGCRpgNetSubsystem* Net = Room();
    const bool bRouted = Net && Net->SubmitLocalInput(Type, Actor, Key, Target, Location, Slot, bAttackMove,
        ExtraUnits);
    // Whether a command reached the room or fell through to a local execution is the difference between "both peers
    // see this" and "only this machine does", and it used to be invisible. One line makes it answerable.
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] route %d actor='%s' target='%s' routed=%d%s"), static_cast<int32>(Type),
        *Actor.ToString(), *Target.ToString(), bRouted ? 1 : 0, bRouted ? TEXT("") : TEXT(" (local fallback)"));
    return bRouted;
}

void AAkUGCRpgPlayerController::BeginPlay()
{
    Super::BeginPlay();
    // `-RpgCamera=<distance>`: the same framing the RpgCamera exec offers, but usable from a launch line, which is how
    // a screenshot run gets an exact close-up without driving the wheel.
    FString CameraArg;
    if (FParse::Value(FCommandLine::Get(), TEXT("RpgCamera="), CameraArg))
    {
        RpgCamera(FCString::Atof(*CameraArg));
    }
    // Only the machine that was launched to join opens a connection, and only from its own local seat.
    if (GetNetMode() != NM_Client || !IsLocalController()) { return; }
    if (UAkUGCRpgNetSubsystem::RequestedRole() != EAkUGCRpgRoomRole::Guest) { return; }
    ServerRpgJoin(RequestedSlotName());
}

namespace
{
    /** Console spelling of the panel switch: `1`/`on` shows, `0`/`off` hides, anything else toggles. */
    bool ParsePanelSwitch(const FString& Value, bool bCurrent)
    {
        if (Value.Equals(TEXT("1"), ESearchCase::IgnoreCase) || Value.Equals(TEXT("on"), ESearchCase::IgnoreCase)
            || Value.Equals(TEXT("show"), ESearchCase::IgnoreCase))
        {
            return true;
        }
        if (Value.Equals(TEXT("0"), ESearchCase::IgnoreCase) || Value.Equals(TEXT("off"), ESearchCase::IgnoreCase)
            || Value.Equals(TEXT("hide"), ESearchCase::IgnoreCase))
        {
            return false;
        }
        return !bCurrent;
    }
}

void AAkUGCRpgPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    // The panel is a widget on the viewport, so it has to go before the controller that feeds it does. The explicit
    // resets cover the paths where ShowLobbyPanel returns early (no viewport, not the local controller): a widget left
    // holding this controller would keep it - and through it the world - alive after teardown.
    ShowLobbyPanel(false);
    if (LobbyWidget.IsValid())
    {
        if (UWorld* World = GetWorld())
        {
            if (UGameViewportClient* Viewport = World->GetGameViewport())
            {
                Viewport->RemoveViewportWidgetContent(LobbyWidget.ToSharedRef());
            }
        }
    }
    LobbyWidget.Reset();
    LobbyPanel.Reset();
    // Leaving frees the seat: the relay turns a departed peer into an idling slot instead of a frozen match.
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        Net->HostDrop(this);
    }
    Super::EndPlay(EndPlayReason);
}

void AAkUGCRpgPlayerController::ShowLobbyPanel(bool bShow)
{
    if (!IsLocalController()) { return; }
    UWorld* World = GetWorld();
    UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
    auto* Net = World ? World->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Viewport)
    {
        // A dedicated server, a headless test run or a closed viewport: no panel exists to show, and saying so
        // once per request is enough.
        if (bShow)
        {
            UE_LOG(LogTemp, Warning, TEXT("[AkUGCRpgLobby] no game viewport: the lobby panel stays closed"));
        }
        return;
    }
    if (bShow)
    {
        if (!LobbyWidget.IsValid())
        {
            if (!LobbyPanel.IsValid())
            {
                LobbyPanel = SNew(SAkUGCRpgLobbyPanel)
                    .Owner(this)
                    .OnCloseRequested(FSimpleDelegate::CreateUObject(this, &AAkUGCRpgPlayerController::HideLobbyPanel));
            }
            LobbyWidget = LobbyPanel;
            Viewport->AddViewportWidgetContent(LobbyWidget.ToSharedRef(), 20);
        }
        // The room is clicked with the mouse but the world keeps ticking underneath it, exactly like war3's lobby.
        bShowMouseCursor = true;
        FInputModeGameAndUI Mode;
        Mode.SetWidgetToFocus(LobbyWidget);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
        if (UAkUGCRpgNetSubsystem::LobbyProbeRequested())
        {
            // Panel visibility is its own evidence: no snapshot follows the click that closes it.
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=%s panel=1"),
                Net && Net->IsHosting() ? TEXT("host") : TEXT("guest"));
        }
        return;
    }
    if (LobbyWidget.IsValid())
    {
        Viewport->RemoveViewportWidgetContent(LobbyWidget.ToSharedRef());
        LobbyWidget.Reset();
    }
    LobbyPanel.Reset();
    bShowMouseCursor = false;
    SetInputMode(FInputModeGameOnly());
    if (UAkUGCRpgNetSubsystem::LobbyProbeRequested())
    {
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=%s panel=0"),
            Net && Net->IsHosting() ? TEXT("host") : TEXT("guest"));
    }
}

void AAkUGCRpgPlayerController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    // 编队与选中跟着对局走：死掉的单位不能还挂在编队计数里。半秒一次，足够 HUD 用。
    SelectionPruneCooldown -= DeltaSeconds;
    if (SelectionPruneCooldown <= 0.0)
    {
        SelectionPruneCooldown = 0.5;
        if (auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr)
        {
            Selection.PruneGroups(Rpg->GetSnapshot());
        }
    }
    // 拖选框跟着光标长：松手时用的是这个矩形，HUD 画的也是它。
    if (bSelecting)
    {
        float MouseX = 0.0f, MouseY = 0.0f;
        if (GetMousePosition(MouseX, MouseY))
        {
            SelectionEnd = FVector2D(MouseX, MouseY);
        }
    }
    // 中键拖拽 = 抓住地面平移（War3 的手感）：焦点跟着鼠标反方向走，方向取相机的水平朝向。
    if (bPanning)
    {
        float MouseX = 0.0f, MouseY = 0.0f;
        if (GetMousePosition(MouseX, MouseY))
        {
            const FVector2D Now(MouseX, MouseY);
            const FVector2D Delta = Now - LastPanMouse;
            LastPanMouse = Now;
            // 横向拖拽 = 连续调滚转、纵向 = 平移；按住 Shift 则两轴都平移（把被滚转占掉的横向平移还回来）。
            const EAkUGCRpgMiddleDrag Mode = FAkUGCRpgMiddleDrag::ModeFor(
                IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
            // 灵敏度按视距缩放：拉远时一个像素值更多，拉近时更细腻（不会"点一下就飞出去"）。
            const double Sensitivity = FAkUGCRpgMiddleDrag::SensitivityFor(GetOverviewDistance());
            const double Roll = GetOverviewRoll();
            // 拖拽给出的是"角度增量"，与键盘步进共用 AdjustCameraRoll 的限幅与开关语义。
            const double Rolled = FAkUGCRpgCameraRoll::Adjusted(Roll,
                FAkUGCRpgMiddleDrag::RollDegrees(Mode, Delta.X, Sensitivity), bCameraRollDragging);
            if (!FMath::IsNearlyEqual(Rolled, Roll))
            {
                AdjustCameraRoll(static_cast<float>(Rolled - Roll));
            }
            const float Yaw = PlayerCameraManager ? PlayerCameraManager->GetCameraRotation().Yaw : 0.0f;
            const FRotationMatrix YawMatrix(FRotator(0.0f, Yaw, 0.0f));
            const FVector Right = YawMatrix.GetUnitAxis(EAxis::Y);
            const FVector Forward = YawMatrix.GetUnitAxis(EAxis::X);
            // 平移与滚转共用同一个灵敏度：同一段手势在任意视距下都移动同样比例的视野。
            const double PanX = Mode == EAkUGCRpgMiddleDrag::Pan
                ? -FAkUGCRpgMiddleDrag::PanUnits(Delta.X, Sensitivity) : 0.0;
            const double PanY = FAkUGCRpgMiddleDrag::PanUnits(Delta.Y, Sensitivity);
            SetOverviewFocus(GetOverviewFocus() + Right * PanX + Forward * PanY);
        }
    }
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Net || !Rpg || !Net->GetLink().IsSpectating())
    {
        return;
    }
    // A spectator cannot act, so the camera is the only thing it owns: follow the side the HUD is showing, and let
    // the base controller smooth the result like it does for every other camera move.
    EAkUGCRpgSpectatorFollow Follow = EAkUGCRpgSpectatorFollow::All;
    if (const AAkUGCRpgHUD* Hud = Cast<AAkUGCRpgHUD>(GetHUD()))
    {
        Follow = Hud->GetSpectatorFollow();
    }
    SpectatorCamera.SetFollow(Follow);
    // Distance falloff is measured from what the viewer is looking at, so the nearest fight wins ties.
    SpectatorCamera.SetFocusAnchor(GetOverviewFocus());
    SetOverviewFocus(SpectatorCamera.Tick(DeltaSeconds, Rpg->GetSnapshot(), Rpg->GetDocument()));
    SpectatorSeconds += DeltaSeconds;
    if (UAkUGCRpgNetSubsystem::LobbyProbeRequested() && !bSpectatorModeCycled && SpectatorSeconds > 2.0)
    {
        // The probe shows both camera modes: centroid first (what the panel defaults to), then the single unit.
        bSpectatorModeCycled = true;
        SpectatorCamera.CycleMode();
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest SPECTATE mode switched to %s"),
            FAkUGCRpgSpectatorCamera::ModeName(SpectatorCamera.GetMode()));
    }
    if (UAkUGCRpgNetSubsystem::LobbyProbeRequested() && bSpectatorModeCycled && !bSpectatorBoostDemoed
        && SpectatorSeconds > 3.0)
    {
        // The probe demonstrates the temporal half too: an event lifts one unit's weight, and it fades on its own.
        bSpectatorBoostDemoed = true;
        const FName Focus = SpectatorCamera.GetFocusUnit();
        if (!Focus.IsNone())
        {
            SpectatorCamera.NoteEvent(Focus, 5.0);
            UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest SPECTATE boost=%.2f unit=%s"),
                SpectatorCamera.GetBoost(Focus), *Focus.ToString());
        }
    }
    SpectatorLogCooldown -= DeltaSeconds;
    if (UAkUGCRpgNetSubsystem::LobbyProbeRequested() && SpectatorLogCooldown <= 0.0)
    {
        SpectatorLogCooldown = 1.0;
        const FVector Focus = SpectatorCamera.GetFocus();
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobbyProbe] role=guest SPECTATE camera=(%.1f,%.1f,%.1f) "
            "target=(%.1f,%.1f,%.1f) units=%d follow=%s blend=%.2f mode=%s unit=%s score=%.1f events=%d boosted=%d "
            "netframe=%d buffered=%d gap=%d"),
            Focus.X, Focus.Y, Focus.Z, SpectatorCamera.GetTarget().X, SpectatorCamera.GetTarget().Y,
            SpectatorCamera.GetTarget().Z, SpectatorCamera.GetTargetUnits(),
            FAkUGCRpgSpectatorPanel::FollowName(SpectatorCamera.GetFollow()), SpectatorCamera.GetBlend(),
            FAkUGCRpgSpectatorCamera::ModeName(SpectatorCamera.GetMode()),
            *SpectatorCamera.GetFocusUnit().ToString(), SpectatorCamera.GetFocusScore(),
            SpectatorCamera.GetEventsIngested(), SpectatorCamera.GetBoostedUnits(),
            Net->GetCommittedFrame(), Net->GetBufferedFrameCount(), Net->HasFrameGap() ? 1 : 0);
    }
}

void AAkUGCRpgPlayerController::RpgLobbyUI(const FString& Args)
{
    ShowLobbyPanel(ParsePanelSwitch(Args.TrimStartAndEnd(), IsLobbyPanelVisible()));
}

void AAkUGCRpgPlayerController::SubmitLobbyOp(const FString& Op, const FString& Arg)
{
    if (Op.IsEmpty()) { return; }
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net || !(Net->IsActive() || Net->GetActiveLobby().IsOpen() || Net->GetActiveLobby().IsClosed()))
    {
        // A guest in the lobby phase has no relay yet - the room only exists from frame 0 - so the guard has to
        // accept "I hold a lobby snapshot" as a reason to have something to talk to.
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] %s: no room on this machine"), *Op);
        return;
    }
    if (!HasAuthority())
    {
        // A guest owns no lobby: it can only ask, and the answer comes back as a fresh snapshot.
        ServerRpgLobbyIntent(Op, Arg);
        return;
    }
    if (!Net->IsHosting())
    {
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] %s: this machine is not hosting (RpgLobby open first)"), *Op);
        return;
    }
    FString Message;
    const bool bApplied = Net->HostLobbyIntent(Op, Arg, Net->GetLocalLobbyName(), Message);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] %s: %s"), *Op, bApplied ? *Message : *FString::Printf(TEXT("refused: %s"), *Message));
    if (bApplied && Op.Equals(TEXT("start"), ESearchCase::IgnoreCase))
    {
        // Frame 0 replaces the room: the host keeps the snapshot in the log, not on the screen.
        ShowLobbyPanel(false);
    }
}

void AAkUGCRpgPlayerController::RpgNet(const FString& Mode)
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net) { return; }
    FString Error;
    if (Mode.Equals(TEXT("host"), ESearchCase::IgnoreCase))
    {
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] host: %s"), Net->StartHost(Error) ? TEXT("ok") : *Error);
    }
    else if (Mode.Equals(TEXT("join"), ESearchCase::IgnoreCase))
    {
        // A local join has no host to ask, so there is nothing to verify the map against: both hashes are empty.
        const bool bJoined = Net->StartGuest(Net->GetLocalPlayerSlot(), TArray<FName>(), FString(), FString(), Error);
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] join: %s"), bJoined ? TEXT("ok") : *Error);
    }
    else
    {
        Net->StopRoom(TEXT("stopped from the console"));
    }
}

void AAkUGCRpgPlayerController::RpgLobby(const FString& Args)
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net) { return; }
    // The verb is one word, everything after it is the argument, so `say` keeps its spacing intact.
    const FString Trimmed = Args.TrimStartAndEnd();
    TArray<FString> Tokens;
    Trimmed.ParseIntoArrayWS(Tokens);
    const FString Op = Tokens.Num() > 0 ? Tokens[0] : FString(TEXT("show"));
    FString Arg;
    int32 Split = INDEX_NONE;
    if (Trimmed.FindChar(TEXT(' '), Split))
    {
        Arg = Trimmed.Mid(Split + 1).TrimStartAndEnd();
    }
    if (Op.Equals(TEXT("open"), ESearchCase::IgnoreCase))
    {
        FString Error;
        const bool bOpened = Net->OpenLobby(Error);
        UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] open: %s"), bOpened ? *Net->DescribeLobby() : *Error);
        if (bOpened)
        {
            // Opening a room and then having to type another command to see it would be a step war3 never had.
            ShowLobbyPanel(true);
        }
        return;
    }
    if (Op.Equals(TEXT("show"), ESearchCase::IgnoreCase))
    {
        ShowLobbyPanel(true);
        return;
    }
    SubmitLobbyOp(Op, Arg);
}

FString AAkUGCRpgPlayerController::RequestedSlotName()
{
    FString Value;
    if (!FParse::Value(FCommandLine::Get(), TEXT("RpgPlayer="), Value)) { return FString(); }
    return Value;
}

void AAkUGCRpgPlayerController::ServerRpgJoin_Implementation(const FString& RequestedSlot)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        Net->HostAccept(this, RequestedSlot);
    }
}

void AAkUGCRpgPlayerController::ServerRpgCommand_Implementation(const FString& CommandJson)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr) { Net->HostSubmit(this, CommandJson); }
}

void AAkUGCRpgPlayerController::ServerRpgHash_Implementation(int32 Frame, const FString& Hash)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr) { Net->HostReportHash(this, Frame, Hash); }
}

void AAkUGCRpgPlayerController::ClientRpgJoined_Implementation(int32 Slot, const FString& PlayerId,
    const TArray<FString>& RoomPlayers, const FString& DocumentJson, const FString& MapHash)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        TArray<FName> Players;
        Players.Reserve(RoomPlayers.Num());
        for (const FString& RoomPlayer : RoomPlayers)
        {
            Players.Add(FName(*RoomPlayer));
        }
        Net->GuestJoined(Slot, FName(*PlayerId), Players, DocumentJson, MapHash);
    }
}

void AAkUGCRpgPlayerController::ServerRpgFrameRequest_Implementation(int32 From, int32 To)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        FString Message;
        Net->HostResendFrames(this, From, To, Message);
    }
}

void AAkUGCRpgPlayerController::ClientRpgTicket_Implementation(int32 Seat, const FString& Ticket)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        Net->GuestTicket(Seat, Ticket);
    }
}

void AAkUGCRpgPlayerController::ClientRpgRejoinFailed_Implementation(const FString& Reason)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        Net->GuestRejoinFailed(Reason);
    }
}

void AAkUGCRpgPlayerController::CycleSpectatorFollow()
{
    if (AAkUGCRpgHUD* Hud = Cast<AAkUGCRpgHUD>(GetHUD()))
    {
        Hud->CycleSpectatorFollow();
    }
}

void AAkUGCRpgPlayerController::CycleSpectatorMode()
{
    SpectatorCamera.CycleMode();
}

void AAkUGCRpgPlayerController::RequestRejoin()
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net)
    {
        return;
    }
    // Pressing R is progress the player can see: the link says "rejoining" until a frame or a refusal arrives.
    Net->GetLinkMutable().NoteRejoinRequested(GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0);
    // The seat name is how the host finds the row; the ticket is why it believes the claim.
    const FString SeatName = Net->GetLocalLobbyName().ToString();
    const FString Ticket = Net->GetRejoinTicket();
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] rejoin requested (R) as '%s' ticket=%s"), *SeatName,
        Ticket.IsEmpty() ? TEXT("<none>") : TEXT("<held>"));
    ServerRpgRejoin(SeatName, Ticket);
}

void AAkUGCRpgPlayerController::RpgRejoin(const FString& Args)
{
    RequestRejoin();
}

void AAkUGCRpgPlayerController::RequestStateResync()
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net)
    {
        return;
    }
    const FString SeatName = Net->GetLocalLobbyName().ToString();
    const FString Ticket = Net->GetRejoinTicket();
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgNet] state resync requested as '%s' ticket=%s"), *SeatName,
        Ticket.IsEmpty() ? TEXT("<none>") : TEXT("<held>"));
    ServerRpgStateRequest(SeatName, Ticket);
}

void AAkUGCRpgPlayerController::ServerRpgStateRequest_Implementation(const FString& RequestedSlot,
    const FString& Ticket)
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net)
    {
        return;
    }
    FName SeatName = Net->GetLobbyPlayerName(this);
    if (SeatName.IsNone() && !RequestedSlot.IsEmpty())
    {
        SeatName = FName(*RequestedSlot);
    }
    FString PackJson;
    FString Message;
    const bool bOk = Net->HostExportState(this, SeatName, Ticket, PackJson, Message);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] state request '%s': %s"), *SeatName.ToString(),
        bOk ? *Message : *FString::Printf(TEXT("refused: %s"), *Message));
    if (bOk)
    {
        ClientRpgStateSnapshot(PackJson);
    }
}

void AAkUGCRpgPlayerController::ClientRpgStateSnapshot_Implementation(const FString& PackJson)
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net)
    {
        return;
    }
    FString Message;
    const bool bOk = Net->GuestAdoptState(PackJson, Message);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] state adopt (%d): %s"), bOk ? 1 : 0, *Message);
}

void AAkUGCRpgPlayerController::ServerRpgRejoin_Implementation(const FString& RequestedSlot,
    const FString& Ticket)
{
    auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr;
    if (!Net)
    {
        return;
    }
    // In the lobby the answer is the ordinary join; a rejoin only means something once frames are running.
    if (Net->IsLobbyPhase())
    {
        ServerRpgJoin(RequestedSlot);
        return;
    }
    FName SeatName = Net->GetLobbyPlayerName(this);
    if (SeatName.IsNone() && !RequestedSlot.IsEmpty())
    {
        SeatName = FName(*RequestedSlot);
    }
    FString Message;
    const bool bOk = Net->HostRejoin(this, SeatName, Ticket, Message);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCRpgLobby] rejoin '%s': %s"), *SeatName.ToString(),
        bOk ? *Message : *FString::Printf(TEXT("refused: %s"), *Message));
    if (!bOk)
    {
        // The player pressed R and is waiting: a refusal has to come back as a refusal, not as silence.
        ClientRpgRejoinFailed(Message);
    }
}

void AAkUGCRpgPlayerController::ClientRpgRejoin_Implementation(int32 Slot, const FString& PlayerId,
    const TArray<FString>& RoomPlayers, const FString& DocumentJson, const FString& MapHash, int32 TotalFrames)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        TArray<FName> Players;
        Players.Reserve(RoomPlayers.Num());
        for (const FString& RoomPlayer : RoomPlayers)
        {
            Players.Add(FName(*RoomPlayer));
        }
        Net->GuestRejoin(Slot, FName(*PlayerId), Players, DocumentJson, MapHash, TotalFrames);
    }
}

void AAkUGCRpgPlayerController::ServerRpgRejoinAck_Implementation(int32 Highest, int32 Bitmap)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        FString Message;
        Net->HostRejoinAck(this, Highest, static_cast<uint32>(Bitmap), Message);
    }
}

void AAkUGCRpgPlayerController::ServerRpgSpectate_Implementation()
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        FString Message;
        Net->HostSpectate(this, Message);
    }
}

void AAkUGCRpgPlayerController::ClientRpgRejoinChunk_Implementation(int32 Index, int32 ChunkCount,
    const TArray<FString>& Frames)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        Net->GuestRejoinChunk(Index, ChunkCount, Frames);
    }
}

void AAkUGCRpgPlayerController::ClientRpgFrame_Implementation(const FString& FrameJson)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr) { Net->GuestReceiveFrame(FrameJson); }
}

void AAkUGCRpgPlayerController::ClientRpgDesync_Implementation(const FString& Detail)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr) { Net->GuestDesync(Detail); }
}

void AAkUGCRpgPlayerController::ClientRpgClosed_Implementation(const FString& Reason)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr) { Net->GuestClosed(Reason); }
}

void AAkUGCRpgPlayerController::ServerRpgLobbyIntent_Implementation(const FString& Op, const FString& Arg)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        FString Message;
        Net->HostLobbyIntentFrom(this, Op, Arg, Message);
    }
}

void AAkUGCRpgPlayerController::ClientRpgLobbyState_Implementation(const FString& LobbyJson)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        Net->GuestLobbyState(LobbyJson);
        // The first snapshot is the guest's invitation, and a started snapshot is the eviction: frame 0 replaces the
        // room on every machine, not just on the host that pressed start.
        ShowLobbyPanel(!Net->GetActiveLobby().IsStarted());
        return;
    }
    ShowLobbyPanel(true);
}

void AAkUGCRpgPlayerController::ClientRpgLobbySeat_Implementation(const FString& Name)
{
    if (auto* Net = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgNetSubsystem>() : nullptr)
    {
        Net->GuestLobbySeat(FName(*Name));
    }
}

FName AAkUGCRpgPlayerController::AbilityForSlot(int32 Slot) const
{
    const auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg) { return NAME_None; }
    const FName Hero = Rpg->GetPlayerEntityId();
    const auto* State = Rpg->GetSnapshot().Units.FindByPredicate([&](const auto& U) { return U.Id == Hero; });
    const auto* Def = State ? Rpg->GetDocument().Units.FindByPredicate([&](const auto& D) { return D.Id == State->UnitId; }) : nullptr;
    return (Def && Def->Abilities.IsValidIndex(Slot - 1)) ? Def->Abilities[Slot - 1] : NAME_None;
}

void AAkUGCRpgPlayerController::ToggleQuestLog()
{
    if (auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD())) { Hud->ToggleQuestLog(); }
}

void AAkUGCRpgPlayerController::ToggleDebugView()
{
    if (auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD())) { Hud->ToggleDebugView(); }
}

void AAkUGCRpgPlayerController::RpgDebug(int32 Enabled)
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        Rpg->SetDebugTraceEnabled(Enabled != 0);
        UE_LOG(LogTemp, Log, TEXT("RPG trigger debugger tracing %s."), Rpg->IsDebugTraceEnabled() ? TEXT("on") : TEXT("off"));
    }
}

void AAkUGCRpgPlayerController::RpgDebugClear()
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>()) { Rpg->ClearDebugTrace(); }
}

void AAkUGCRpgPlayerController::RpgClickDialog(const FString& DialogId, const FString& ButtonId)
{
    if (UAkUGCRpgNetSubsystem* Net = Room())
    {
        // A dialog press is an intent like any other: the room decides which frame it happens on.
        Net->SubmitLocalInput(EAkUGCRpgNetCommandType::DialogButton, Net->GetLocalPlayerSlot(),
            FName(*DialogId), FName(*ButtonId), FVector::ZeroVector, 0);
        return;
    }
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        FString Error;
        Rpg->ClickDialogButton(FName(*DialogId), FName(*ButtonId), Error);
    }
}

FName AAkUGCRpgPlayerController::UnitUnderCursor() const
{
    // A unit under the cursor becomes the explicit target; otherwise the runtime picks one.
    const auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    FHitResult Hit;
    return Rpg && GetHitResultUnderCursor(ECC_Visibility, true, Hit) ? Rpg->GetEntityForActor(Hit.GetActor()) : NAME_None;
}

void AAkUGCRpgPlayerController::RpgCast(int32 Slot)
{
    auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    if (!Rpg) { return; }
    if (Room())
    {
        // The wire carries an ability id, not a button index: every peer resolves the slot off the same document.
        const FName Ability = AbilityForSlot(Slot);
        if (Ability.IsNone()) { UE_LOG(LogTemp, Warning, TEXT("RPG cast slot %d has no ability."), Slot); return; }
        RouteCommand(EAkUGCRpgNetCommandType::CastAbility, Rpg->GetPlayerEntityId(), Ability, UnitUnderCursor(),
            FVector::ZeroVector, 0);
        return;
    }
    FString Error;
    Rpg->CastAbilitySlot(Rpg->GetPlayerEntityId(), Slot - 1, UnitUnderCursor(), Error);
}

void AAkUGCRpgPlayerController::RpgUseItem(int32 Slot)
{
    auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    if (!Rpg) { return; }
    if (RouteCommand(EAkUGCRpgNetCommandType::UseItem, Rpg->GetPlayerEntityId(), NAME_None, UnitUnderCursor(),
        FVector::ZeroVector, Slot - 1))
    {
        return;
    }
    FString Error;
    Rpg->UseItemSlot(Rpg->GetPlayerEntityId(), Slot - 1, UnitUnderCursor(), Error);
}

bool AAkUGCRpgPlayerController::IsCameraPanSuspended() const
{
    // Only a real drag counts: a plain click must not freeze the camera for a frame.
    return bSelecting && FVector2D::Distance(SelectionStart, SelectionEnd) > 6.0f;
}

void AAkUGCRpgPlayerController::HintMessage(const FString& Text)
{
    if (auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr)
    {
        Rpg->SetStatus(Text);
    }
}

void AAkUGCRpgPlayerController::ZoomIn() { ZoomOverviewBy(1.0f); }
void AAkUGCRpgPlayerController::ZoomOut() { ZoomOverviewBy(-1.0f); }
void AAkUGCRpgPlayerController::PitchUp() { PitchOverviewBy(8.0f); }
void AAkUGCRpgPlayerController::PitchDown() { PitchOverviewBy(-8.0f); }

void AAkUGCRpgPlayerController::BeginPan()
{
    float MouseX = 0.0f, MouseY = 0.0f;
    bPanning = GetMousePosition(MouseX, MouseY);
    LastPanMouse = FVector2D(MouseX, MouseY);
}

void AAkUGCRpgPlayerController::EndPan()
{
    bPanning = false;
}

void AAkUGCRpgPlayerController::FocusHero()
{
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        return;
    }
    const FName Hero = Rpg->GetPlayerEntityId();
    const FAkUGCRpgSnapshot Snapshot = Rpg->GetSnapshot();
    const FAkUGCRpgUnitState* Unit = Snapshot.Units.FindByPredicate([Hero](const FAkUGCRpgUnitState& U)
    {
        return U.Id == Hero;
    });
    if (!Unit)
    {
        return;
    }
    Selection.SelectSingle(Hero);
    ReportSelection(TEXT("镜头回到"));
    FocusOverviewOn(Unit->Location);
}

void AAkUGCRpgPlayerController::ArmAttackMove()
{
    bAttackMoveArmed = true;
    HintMessage(TEXT("攻击移动：左键或右键点向目标区域"));
}

void AAkUGCRpgPlayerController::BeginSelect()
{
    // 可见的对话框是模态的：左键只属于它的按钮，永远不属于世界。
    const auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD());
    if (Hud && !Hud->GetDrawnDialogId().IsNone())
    {
        // 面板可见时左键就是"点按钮"：复用旧的对话框命中路径，不进入选择。
        ClickWorld();
        return;
    }
    float MouseX = 0.0f, MouseY = 0.0f;
    if (!GetMousePosition(MouseX, MouseY))
    {
        return;
    }
    bSelecting = true;
    SelectionStart = FVector2D(MouseX, MouseY);
    SelectionEnd = SelectionStart;
}

void AAkUGCRpgPlayerController::EndSelect()
{
    if (!bSelecting)
    {
        return;
    }
    bSelecting = false;
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        return;
    }
    const bool bDragged = FVector2D::Distance(SelectionStart, SelectionEnd) > 6.0f;
    const FName Hero = Rpg->GetPlayerEntityId();
    const FAkUGCRpgSnapshot Snapshot = Rpg->GetSnapshot();
    if (!bDragged)
    {
        // 点选：光标下"看得见"的单位；被墙挡住的单位不参与，点到空地选回英雄（War3 里也是这样退回去的）。
        FName UnderCursor = NAME_None;
        {
            const FAkUGCRpgDocument& Document = Rpg->GetDocument();
            const FVector Focus = GetOverviewFocus();
            int32 ViewX = 0, ViewY = 0;
            GetViewportSize(ViewX, ViewY);
            float MouseX = 0.0f, MouseY = 0.0f;
            TArray<FAkUGCRpgSelectCandidate> Candidates;
            if (GetMousePosition(MouseX, MouseY))
            {
                for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
                {
                    if (!Unit.bAlive) { continue; }
                    FVector2D Screen;
                    if (!ProjectWorldLocationToScreen(Unit.Location, Screen, false)
                        || Screen.X < 0.0 || Screen.Y < 0.0
                        || Screen.X > static_cast<double>(ViewX) || Screen.Y > static_cast<double>(ViewY))
                    {
                        continue;
                    }
                    FAkUGCRpgSelectCandidate Candidate;
                    Candidate.Id = Unit.Id;
                    Candidate.Screen = Screen;
                    Candidate.bOccluded = FAkUGCRpgScreenSelect::IsGroundOccluded(Document,
                        FVector2D(Focus.X, Focus.Y), FVector2D(Unit.Location.X, Unit.Location.Y));
                    Candidates.Add(Candidate);
                }
                // 拉远时单位只占几个像素，80px 会要求"点得像素级准"；按视距比例放大，拉近则收紧。
                // 另外俯仰只拉长"视线方向"（屏幕纵向），横向保持——极平视角下不再顺手抓到旁边的单位。
                double Lateral = AkUGCRpgPickLimits::BasePickRadius;
                double Depth = AkUGCRpgPickLimits::BasePickRadius;
                FAkUGCRpgClickSelect::ResolveEllipseRadii(GetOverviewDistance(), GetOverviewPitch(), Lateral, Depth);
                // 相机如果有 roll（目前只有观战链路会改），拾取椭圆跟着转，否则会"上方能点中、下方点不中"。
                const double Roll = PlayerCameraManager ? PlayerCameraManager->GetCameraRotation().Roll : 0.0;
                UnderCursor = FAkUGCRpgClickSelect::ResolveEllipseRotated(Candidates, FVector2D(MouseX, MouseY),
                    Lateral, Depth, Roll);
            }
        }
        const FName Clicked = UnderCursor.IsNone() ? Hero : UnderCursor;
        const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
        const bool bDoubleClick = Clicked == LastClickedEntity && LastClickSeconds >= 0.0
            && Now - LastClickSeconds <= 0.35;
        LastClickedEntity = Clicked;
        LastClickSeconds = Now;
        if (bDoubleClick && !UnderCursor.IsNone())
        {
            // 双击：同类型的全部存活单位（War3 的"选同类"）。
            SelectSameType(Clicked);
            return;
        }
        Selection.SelectSingle(Clicked);
    }
    else
    {
        // 框选：矩形内的己方单位，按屏幕位置收集，第一个进去的当主选择。
        const FAkUGCRpgDocument& Document = Rpg->GetDocument();
        int32 ViewX = 0, ViewY = 0;
        GetViewportSize(ViewX, ViewY);
        const FVector2D Viewport(ViewX, ViewY);
        TArray<FName> Picked;
        for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
        {
            if (!Unit.bAlive) { continue; }
            const FAkUGCRpgUnitDefinition* Def = Document.Units.FindByPredicate([&Unit](const FAkUGCRpgUnitDefinition& D)
            {
                return D.Id == Unit.UnitId;
            });
            if (!Def || Def->Faction != EAkUGCRpgFaction::Friendly) { continue; }
            FVector2D Screen;
            // 屏幕外的投影点也会返回成功，所以"在框里"必须再叠一次"在屏幕上"；再叠一次遮挡：
            // 被墙/岩石挡住的单位框不进来（玩家看不见它，就不该选中它）。
            if (!ProjectWorldLocationToScreen(Unit.Location, Screen, false)
                || !FAkUGCRpgScreenSelect::IsInsideBox(Screen, SelectionStart, SelectionEnd, Viewport))
            {
                continue;
            }
            const FVector Focus = GetOverviewFocus();
            if (FAkUGCRpgScreenSelect::IsGroundOccluded(Document, FVector2D(Focus.X, Focus.Y),
                FVector2D(Unit.Location.X, Unit.Location.Y)))
            {
                continue;
            }
            Picked.Add(Unit.Id);
        }
        if (Picked.Num() == 0)
        {
            Selection.SelectSingle(Hero);
        }
        else
        {
            Selection.SelectMany(Picked);
        }
    }
    ReportSelection(TEXT("已选择"));
}

void AAkUGCRpgPlayerController::SelectSameType(FName UnitId)
{
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        return;
    }
    Selection.SelectSameType(UnitId, Rpg->GetSnapshot());
}

void AAkUGCRpgPlayerController::ReportSelection(const FString& Prefix)
{
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        return;
    }
    const FAkUGCRpgSnapshot Snapshot = Rpg->GetSnapshot();
    const FAkUGCRpgDocument& Document = Rpg->GetDocument();
    Selection.PruneGroups(Snapshot);
    const FName Primary = Selection.GetPrimary();
    const FAkUGCRpgUnitState* Unit = Snapshot.Units.FindByPredicate([Primary](const FAkUGCRpgUnitState& U)
    {
        return U.Id == Primary;
    });
    const FAkUGCRpgUnitDefinition* Def = Unit
        ? Document.Units.FindByPredicate([Unit](const FAkUGCRpgUnitDefinition& D) { return D.Id == Unit->UnitId; })
        : nullptr;
    if (!Def)
    {
        HintMessage(FString::Printf(TEXT("%s：无"), *Prefix));
        return;
    }
    HintMessage(Selection.Count() > 1
        ? FString::Printf(TEXT("%s：%s 等 %d 个单位（%.0f/%.0f）"), *Prefix, *Def->DisplayName, Selection.Count(),
            Unit->CurrentHealth, Unit->MaximumHealth)
        : FString::Printf(TEXT("%s：%s（%.0f/%.0f）"), *Prefix, *Def->DisplayName, Unit->CurrentHealth,
            Unit->MaximumHealth));
}

void AAkUGCRpgPlayerController::GroupSlot(int32 Slot)
{
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        return;
    }
    const bool bAssign = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
    if (bAssign)
    {
        if (Selection.AssignGroup(Slot))
        {
            HintMessage(FString::Printf(TEXT("编队 %d 已保存（%d 个单位）"), Slot + 1, Selection.GetGroupCount(Slot)));
        }
        return;
    }
    TArray<FName> Missing;
    const int32 Recalled = Selection.RecallGroup(Slot, Rpg->GetSnapshot(), &Missing);
    if (Recalled == 0)
    {
        HintMessage(Missing.Num() > 0
            ? FString::Printf(TEXT("编队 %d 已全部阵亡"), Slot + 1)
            : FString::Printf(TEXT("编队 %d 是空的"), Slot + 1));
        return;
    }
    ReportSelection(FString::Printf(TEXT("编队 %d"), Slot + 1));
}

TArray<FName> AAkUGCRpgPlayerController::CollectOrderUnits(FName& OutPrimary) const
{
    TArray<FName> Units;
    OutPrimary = NAME_None;
    const auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        return Units;
    }
    const FAkUGCRpgSnapshot Snapshot = Rpg->GetSnapshot();
    const FAkUGCRpgDocument& Document = Rpg->GetDocument();
    for (const FName& Selected : Selection.GetUnits())
    {
        const FAkUGCRpgUnitState* Unit = Snapshot.Units.FindByPredicate([Selected](const FAkUGCRpgUnitState& U)
        {
            return U.Id == Selected;
        });
        if (!Unit || !Unit->bAlive) { continue; }
        // 只下给自己人：敌方或中立的单位被选中时不能借选择界面驱动（权威校验在 Core 侧还有一道）。
        const FAkUGCRpgUnitDefinition* Def = Document.Units.FindByPredicate([Unit](const FAkUGCRpgUnitDefinition& D)
        {
            return D.Id == Unit->UnitId;
        });
        if (!Def || Def->Faction != EAkUGCRpgFaction::Friendly) { continue; }
        Units.Add(Selected);
    }
    if (Units.Num() == 0)
    {
        const FName Hero = Rpg->GetPlayerEntityId();
        const FAkUGCRpgUnitState* HeroUnit = Snapshot.Units.FindByPredicate([Hero](const FAkUGCRpgUnitState& U)
        {
            return U.Id == Hero && U.bAlive;
        });
        if (HeroUnit) { Units.Add(Hero); }
    }
    if (Units.Num() > 0) { OutPrimary = Units[0]; }
    return Units;
}

bool AAkUGCRpgPlayerController::ExecuteLocalOrder(EAkUGCRpgNetCommandType Type, FName Actor, FName Target,
    const FVector& Location, bool bAttackMove, const TArray<FName>& Units, FString& OutError)
{
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        OutError = TEXT("没有正在运行的模拟");
        return false;
    }
    FAkUGCRpgRuntime& Runtime = Rpg->GetRuntimeMutable();
    switch (Type)
    {
    case EAkUGCRpgNetCommandType::OrderMove:
        // Every selected unit, exactly like a room would: the formation and the queue are the runtime's job either way.
        for (const FName& Unit : Units)
        {
            if (Runtime.OrderMove(Unit, Location, &OutError, bAttackMove)) { continue; }
            if (!Runtime.OrderMove(Unit, Location, &OutError, false)) { return false; }
        }
        return true;
    case EAkUGCRpgNetCommandType::Attack:
        for (const FName& Unit : Units)
        {
            // A refused swing (out of range, on cooldown) is reported, not fatal: the others may still land theirs.
            FString Ignored;
            Runtime.Attack(Unit, Target, &Ignored);
        }
        OutError.Reset();
        return true;
    case EAkUGCRpgNetCommandType::Interact:
        return Runtime.Dispatch(EAkUGCRpgEventType::Interact, Target, Actor, &OutError);
    default:
        OutError = TEXT("这个指令还不能在单机上执行");
        return false;
    }
}

void AAkUGCRpgPlayerController::OrderAtCursor()
{
    auto* Rpg = GetWorld() ? GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>() : nullptr;
    if (!Rpg)
    {
        return;
    }
    // 对话框是模态的：右键既不下指令，也不会把面板点掉。
    if (const auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD()); Hud && !Hud->GetDrawnDialogId().IsNone())
    {
        return;
    }
    FHitResult Hit;
    if (!GetHitResultUnderCursor(ECC_Visibility, true, Hit))
    {
        // No collider under the cursor (the ground plane may not block visibility): fall back to the ground plane at
        // Z=0. Right-click-to-move has to work everywhere, not only where something happens to have collision.
        FVector WorldOrigin, WorldDirection;
        if (!DeprojectMousePositionToWorld(WorldOrigin, WorldDirection) || FMath::IsNearlyZero(WorldDirection.Z))
        {
            return;
        }
        const double Distance = -WorldOrigin.Z / WorldDirection.Z;
        if (Distance <= 0.0)
        {
            return;
        }
        Hit.Location = WorldOrigin + WorldDirection * Distance;
        Hit.Location.Z = 0.0;
    }
    // 下令的是整支选中部队（War3 也是这样），没有选中才退回英雄。
    FName Hero = NAME_None;
    TArray<FName> Ordered = CollectOrderUnits(Hero);
    if (Ordered.Num() == 0)
    {
        HintMessage(TEXT("没有可下令的单位"));
        return;
    }
    TArray<FName> ExtraUnits(Ordered);
    ExtraUnits.RemoveAt(0);
    const FName Target = Rpg->GetEntityForActor(Hit.GetActor());
    const FAkUGCRpgSnapshot Snapshot = Rpg->GetSnapshot();
    const FAkUGCRpgUnitState* Unit = Snapshot.Units.FindByPredicate([Target](const FAkUGCRpgUnitState& U)
    {
        return U.Id == Target;
    });
    const FAkUGCRpgUnitDefinition* Def = Unit
        ? Rpg->GetDocument().Units.FindByPredicate([Unit](const FAkUGCRpgUnitDefinition& D)
        {
            return D.Id == Unit->UnitId;
        })
        : nullptr;
    const bool bHostile = Def && Def->Faction == EAkUGCRpgFaction::Hostile;
    const bool bProp = !Target.IsNone() && Rpg->GetDocument().Doodads.ContainsByPredicate(
        [Target](const FAkUGCRpgDoodadDefinition& D) { return D.Id == Target; });
    // 一条规则决定这一下是什么意思，和左键旧路径、网络命令都共用（AkUGC.Core.Rpg.ClickOrder 有用例）。
    const EAkUGCRpgNetCommandType Order = FAkUGCRpgClickOrder::Resolve(!Target.IsNone(), bHostile, bProp);
    const int32 Recipients = Ordered.Num();
    FString Error;
    if (bAttackMoveArmed)
    {
        // A + 点：不管点在哪，都是"走过去、路上见谁打谁"。运行时的 OrderMove 就是攻击移动。
        bAttackMoveArmed = false;
        if (!RouteCommand(EAkUGCRpgNetCommandType::OrderMove, Hero, NAME_None, NAME_None, Hit.Location, 0, true,
            ExtraUnits)
            && !ExecuteLocalOrder(EAkUGCRpgNetCommandType::OrderMove, Hero, NAME_None, Hit.Location, true, Ordered,
                Error))
        {
            HintMessage(FString::Printf(TEXT("攻击移动被拒绝：%s"), *Error));
            return;
        }
        HintMessage(FString::Printf(TEXT("攻击移动：%d 个单位向该区域推进"), Recipients));
        return;
    }
    if (Order == EAkUGCRpgNetCommandType::Attack)
    {
        if (!RouteCommand(Order, Hero, NAME_None, Target, Hit.Location, 0, false, ExtraUnits)
            && !ExecuteLocalOrder(Order, Hero, Target, Hit.Location, false, Ordered, Error))
        {
            HintMessage(FString::Printf(TEXT("攻击被拒绝：%s"), *Error));
            return;
        }
        HintMessage(FString::Printf(TEXT("攻击：%d 个单位 → %s"), Recipients,
            Def ? *Def->DisplayName : *Target.ToString()));
        return;
    }
    if (Order == EAkUGCRpgNetCommandType::Interact)
    {
        // 交互是单人的事：整队去和 NPC 对话没有意义，只让主选择执行。
        if (!RouteCommand(Order, Hero, NAME_None, Target, Hit.Location, 0)
            && !ExecuteLocalOrder(Order, Hero, Target, Hit.Location, false, Ordered, Error))
        {
            HintMessage(FString::Printf(TEXT("交互被拒绝：%s"), *Error));
        }
        return;
    }
    if (!RouteCommand(Order, Hero, NAME_None, NAME_None, Hit.Location, 0, false, ExtraUnits)
        && !ExecuteLocalOrder(Order, Hero, NAME_None, Hit.Location, false, Ordered, Error))
    {
        // Out of map, blocked by terrain, or the unit cannot move: say why instead of doing nothing.
        HintMessage(FString::Printf(TEXT("移动被拒绝：%s"), *Error));
        return;
    }
    if (Recipients > 1)
    {
        HintMessage(FString::Printf(TEXT("移动：%d 个单位"), Recipients));
    }
}

void AAkUGCRpgPlayerController::ClickWorld()
{
    auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>();
    if (!Rpg) { return; }
    // A visible authored dialog is modal: the click either presses one of its buttons or is swallowed.
    const auto* Hud = Cast<AAkUGCRpgHUD>(GetHUD());
    if (Hud && !Hud->GetDrawnDialogId().IsNone())
    {
        float MouseX = 0.0f, MouseY = 0.0f;
        if (GetMousePosition(MouseX, MouseY))
        {
            const FAkUGCRpgDialogHit* Button = Hud->HitDialogButton(FVector2D(MouseX, MouseY));
            if (Button && Button->bEnabled)
            {
                // Route through the public entry point so a rented room sees the press as a command too.
                RpgClickDialog(Button->DialogId.ToString(), Button->ButtonId.ToString());
            }
        }
        return;
    }
    FHitResult Hit;
    if (!GetHitResultUnderCursor(ECC_Visibility, true, Hit)) { return; }
    FString Error;
    const FName Target = Rpg->GetEntityForActor(Hit.GetActor());
    const auto S = Rpg->GetSnapshot();
    const auto* Unit = S.Units.FindByPredicate([&](const auto& U) { return U.Id == Target; });
    const auto* Def = Unit ? Rpg->GetDocument().Units.FindByPredicate([&](const auto& U) { return U.Id == Unit->UnitId; }) : nullptr;
    const auto* Prop = Def ? nullptr : Rpg->GetDocument().Doodads.FindByPredicate([&](const auto& D) { return D.Id == Target; });
    // In a room the click becomes a command; the classification below is the same on every peer.
    if (Room())
    {
        const FName Hero = Rpg->GetPlayerEntityId();
        const bool bHostile = Def && Def->Faction == EAkUGCRpgFaction::Hostile;
        if (bHostile || Prop)
        {
            RouteCommand(EAkUGCRpgNetCommandType::Attack, Hero, NAME_None, Target, Hit.Location, 0);
        }
        else if (Target.IsNone())
        {
            RouteCommand(EAkUGCRpgNetCommandType::OrderMove, Hero, NAME_None, NAME_None, Hit.Location, 0);
        }
        else
        {
            RouteCommand(EAkUGCRpgNetCommandType::Interact, Hero, NAME_None, Target, Hit.Location, 0);
        }
        return;
    }
    if (Target.IsNone()) { Rpg->MovePlayerTo(Hit.Location, Error); return; }
    if (Def && Def->Faction == EAkUGCRpgFaction::Hostile) { Rpg->Attack(Rpg->GetPlayerEntityId(), Target, Error); }
    else if (Prop) { Rpg->Attack(Rpg->GetPlayerEntityId(), Target, Error); }
    else { Rpg->Interact(Rpg->GetPlayerEntityId(), Target, Error); }
}

void AAkUGCRpgPlayerController::RpgInteract(const FString& TargetId)
{
    if (auto* Rpg0 = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        if (RouteCommand(EAkUGCRpgNetCommandType::Interact, Rpg0->GetPlayerEntityId(), NAME_None,
            FName(*TargetId), FVector::ZeroVector, 0))
        {
            return;
        }
    }
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    { FString Error; Rpg->Interact(Rpg->GetPlayerEntityId(), FName(*TargetId), Error); }
}
void AAkUGCRpgPlayerController::RpgAttack(const FString& TargetId)
{
    if (auto* Rpg0 = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        if (RouteCommand(EAkUGCRpgNetCommandType::Attack, Rpg0->GetPlayerEntityId(), NAME_None,
            FName(*TargetId), FVector::ZeroVector, 0))
        {
            return;
        }
    }
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    { FString Error; Rpg->Attack(Rpg->GetPlayerEntityId(), FName(*TargetId), Error); }
}
void AAkUGCRpgPlayerController::RpgMove(float X, float Y)
{
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        if (RouteCommand(EAkUGCRpgNetCommandType::OrderMove, Rpg->GetPlayerEntityId(), NAME_None, NAME_None,
            FVector(X, Y, 0), 0))
        {
            return;
        }
        FString Error; Rpg->MovePlayerTo(FVector(X, Y, 0), Error);
    }
}
void AAkUGCRpgPlayerController::RpgCamera(float Distance)
{
    const double Clamped = FAkUGCRpgDevCamera::ClampDistance(Distance);
    SetOverviewDistance(static_cast<float>(Clamped));
    HintMessage(FString::Printf(TEXT("视距：%.0f"), Clamped));
}

void AAkUGCRpgPlayerController::RpgRestart()
{
    if (Room())
    {
        // Restarting is a room decision: a peer that reloads the map on its own has already left the match.
        UE_LOG(LogTemp, Warning, TEXT("RPG restart refused: a lockstep room owns the world."));
        return;
    }
    if (auto* Rpg = GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>())
    {
        FString Json, Error;
        if (FAkUGCRpgDocumentCodec::ToJson(Rpg->GetDocument(),Json,&Error) && Rpg->LoadProjectJson(Json,Error))
        { Rpg->StartProject(Error); }
    }
}
void AAkUGCRpgPlayerController::InteractNearest()
{
    auto* Rpg=GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>(); if (!Rpg) { return; }
    const auto S=Rpg->GetSnapshot(); const FName PlayerId=Rpg->GetPlayerEntityId();
    const auto* Hero=S.Units.FindByPredicate([&](const auto& U){return U.Id==PlayerId;}); if(!Hero){return;}
    double Best=600*600; FName Target;
    for(const auto& U:S.Units)
    {
        const auto* D=Rpg->GetDocument().Units.FindByPredicate([&](const auto& Def){return Def.Id==U.UnitId;});
        const double Dist=FVector::DistSquared2D(Hero->Location,U.Location);
        if(U.bAlive&&D&&D->Faction==EAkUGCRpgFaction::Neutral&&Dist<=Best){Best=Dist;Target=U.Id;}
    }
    if(!Target.IsNone()){RpgInteract(Target.ToString());}
}
void AAkUGCRpgPlayerController::AttackNearest()
{
    auto* Rpg=GetWorld()->GetSubsystem<UAkUGCRpgWorldSubsystem>(); if (!Rpg) { return; }
    const auto S=Rpg->GetSnapshot(); const FName PlayerId=Rpg->GetPlayerEntityId();
    const auto* Hero=S.Units.FindByPredicate([&](const auto& U){return U.Id==PlayerId;}); if(!Hero){return;}
    const auto* HeroDef=Rpg->GetDocument().Units.FindByPredicate([&](const auto& D){return D.Id==Hero->UnitId;}); if(!HeroDef){return;}
    double Best=HeroDef->AttackRange*HeroDef->AttackRange; FName Target;
    for(const auto& U:S.Units)
    {
        const auto* D=Rpg->GetDocument().Units.FindByPredicate([&](const auto& Def){return Def.Id==U.UnitId;});
        const double Dist=FVector::DistSquared2D(Hero->Location,U.Location);
        if(U.bAlive&&D&&D->Faction==EAkUGCRpgFaction::Hostile&&Dist<=Best){Best=Dist;Target=U.Id;}
    }
    // Nothing hostile in reach: chop the nearest destructible prop instead (wood/ore gathering).
    if(Target.IsNone())
    {
        for(const auto& Prop:Rpg->GetDocument().Doodads)
        {
            const double Dist=FVector::DistSquared2D(Hero->Location,Prop.Location);
            if(Prop.Health<=0||Dist>Best){continue;}
            const auto* PropState=S.Doodads.FindByPredicate([&](const auto& D){return D.Id==Prop.Id;});
            if(PropState&&PropState->bDestroyed){continue;}
            Best=Dist;Target=Prop.Id;
        }
    }
    if(!Target.IsNone()){RpgAttack(Target.ToString());}
}
