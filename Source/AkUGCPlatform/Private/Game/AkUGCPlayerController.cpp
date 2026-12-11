#include "Game/AkUGCPlayerController.h"
#include "Rpg/AkUGCRpgScreenSelect.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Release/AkUGCRuntimeObservation.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Game/AkUGCGameMode.h"
#include "InputCoreTypes.h"
#include "Game/AkUGCGameState.h"
#include "Game/AkUGCGreyValleyLayout.h"
#include "Game/AkUGCOrcCitadelLayout.h"
#include "Game/AkUGCRoom.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Release/AkUGCPlayerRegistryState.h"

namespace
{
    // 手动俯仰可接近水平和垂直；默认机位仍使用原来的距离-俯角映射。
    constexpr float AkOverviewMinDistance = 2400.0f;
    constexpr float AkOverviewMaxDistance = 13000.0f;
    constexpr float AkOverviewFlatPitch = -15.0f;
    constexpr float AkOverviewSteepPitch = -88.0f;
    constexpr float AkOverviewBounds = 12000.0f;
    constexpr float AkOverviewPanSpeed = 2600.0f;
    constexpr float AkOverviewEdgeScrollSpeed = 3900.0f;
    constexpr float AkOverviewEdgeScrollPixels = 32.0f;
    constexpr float AkOverviewEdgeScrollLeftTopPixels = 52.0f;
    constexpr float AkOverviewPanBoost = 2.4f;
    constexpr float AkOverviewRotateSpeed = 95.0f;
    constexpr float AkOverviewPitchSpeed = 48.0f;
    /** 开关打开时的默认滚转角度，以及允许微调的上下限。 */
    constexpr float AkOverviewDefaultRoll = 15.0f;
    constexpr float AkOverviewMaxRoll = 45.0f;
    constexpr float AkOverviewFocusSmoothing = 9.0f;
    constexpr float AkOverviewZoomSmoothing = 8.0f;
    constexpr float AkOverviewYawSmoothing = 11.0f;

    /** 拉近看局部时角度更平，拉远看全局时更俯视，避免远处穿帮和近处眩晕。 */
    float AkOverviewPitchForDistance(float Distance)
    {
        const float Alpha = FMath::Clamp(
            (Distance - AkOverviewMinDistance) / (AkOverviewMaxDistance - AkOverviewMinDistance), 0.0f, 1.0f);
        return FMath::Lerp(-34.0f, -78.0f, Alpha);
    }
}

AAkUGCPlayerController::AAkUGCPlayerController()
{
    // Keep the explicit overview camera when a replicated Pawn is acknowledged.
    bAutoManageActiveCameraTarget = false;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    RegistryState = new FAkUGCPlayerRegistryState();
    RuntimeObservation = new FAkUGCRuntimeObservation();
}

AAkUGCPlayerController::~AAkUGCPlayerController()
{
    delete RegistryState;
    RegistryState = nullptr;
    delete RuntimeObservation;
    RuntimeObservation = nullptr;
}

void AAkUGCPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (InputComponent)
    {
        InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AAkUGCPlayerController::StartOrReady);
        InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AAkUGCPlayerController::ReturnOrLeave);
        InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &AAkUGCPlayerController::StartRoom);
        InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AAkUGCPlayerController::HostRoom);
        InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &AAkUGCPlayerController::NextWork);
        InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &AAkUGCPlayerController::PlaySelectedWork);

        // War3 风格俯视相机：鼠标始终显示；滚轮缩放，左键拖拽平移，右键上下拖拽俯仰。
        // 鼠标推到屏幕边缘、WASD 或方向键也可持续移动；Q/E 旋转，R/F 为俯仰备用键。
        InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AAkUGCPlayerController::ZoomOverviewIn);
        InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AAkUGCPlayerController::ZoomOverviewOut);
        InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AAkUGCPlayerController::BeginOverviewDrag);
        InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AAkUGCPlayerController::EndOverviewDrag);
        InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AAkUGCPlayerController::BeginPitchDrag);
        InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &AAkUGCPlayerController::EndPitchDrag);
        InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AAkUGCPlayerController::PitchOverviewUp);
        InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AAkUGCPlayerController::PitchOverviewDown);
        InputComponent->BindKey(EKeys::Home, IE_Pressed, this, &AAkUGCPlayerController::ResetOverview);
        // 灰谷隘口准备阶段：1-6 在 A-F 塔位建塔（100 金）或拆塔（全额返还）。
        InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot1);
        InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot2);
        InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot3);
        InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot4);
        InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot5);
        InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot6);
        // 兽族城堡有 8 个塔位，7/8 号键用于第 7、8 座。
        InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot7);
        InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AAkUGCPlayerController::ToggleBuildSlot8);
    }
}

void AAkUGCPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (RuntimeObservation)
    {
        FString Base;
        FString Token;
        FParse::Value(FCommandLine::Get(), TEXT("RegistryBase="), Base);
        FParse::Value(FCommandLine::Get(), TEXT("RegistryToken="), Token);
        if (Token.IsEmpty())
        {
            Token = FPlatformMisc::GetEnvironmentVariable(TEXT("AKUGC_PLAYER_REGISTRY_TOKEN"));
        }
        if (!Base.IsEmpty() && !Token.IsEmpty())
        {
            RuntimeObservation->Configure(Base, Token);
        }
    }
    if (IsLocalController() && GetWorld()->GetNetMode() != NM_DedicatedServer)
    {
        bShowMouseCursor = true;
        bEnableClickEvents = true;
        bEnableMouseOverEvents = true;
        FInputModeGameAndUI InputMode;
        InputMode.SetHideCursorDuringCapture(false);
        InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(InputMode);

        FActorSpawnParameters SpawnParameters;
        SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(
            ACameraActor::StaticClass(), FTransform::Identity, SpawnParameters);
        if (Camera)
        {
            OverviewCamera = Camera;
            // 运行时每帧改写位置，必须可移动。
            if (USceneComponent* RootScene = Camera->GetRootComponent())
            {
                RootScene->SetMobility(EComponentMobility::Movable);
            }
            if (UCameraComponent* CameraComponent = Camera->GetCameraComponent())
            {
                CameraComponent->SetMobility(EComponentMobility::Movable);
                CameraComponent->SetFieldOfView(75.0f);
                // 自适应当前 PIE / 游戏窗口宽高比，禁止固定画幅产生左右黑边。
                CameraComponent->SetConstraintAspectRatio(false);
                CameraComponent->bOverrideAspectRatioAxisConstraint = true;
                CameraComponent->SetAspectRatioAxisConstraint(EAspectRatioAxisConstraint::AspectRatio_MaintainYFOV);
            }
            // 初始机位与原来写死的 (-4000,0,4600) / pitch -55 等价：
            // 焦点 (-780,0,0)、距离 5600、yaw 0；之后由玩家自由平移缩放。
            ApplyDefaultOverview();
            SnapOverviewCamera();
            SetViewTarget(Camera);
            UE_LOG(LogTemp, Log, TEXT("[AkUGCamera] Overview camera ready Focus=%s Distance=%.0f Yaw=%.0f Location=%s"),
                *OverviewFocus.ToString(), OverviewDistance, OverviewYaw, *Camera->GetActorLocation().ToString());
        }
    }
}

void AAkUGCPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AAkUGCPlayerController, RoomMemberId);
}

void AAkUGCPlayerController::HostRoom()
{
#if !UE_SERVER && !UE_CLIENT
    if (IsLocalController() && GetNetMode() == NM_Standalone)
    {
        UGameplayStatics::OpenLevel(this, TEXT("/Game/Maps/Phase0"), true, TEXT("listen?room=1"));
    }
#endif
}

void AAkUGCPlayerController::JoinRoom(const FString& Endpoint)
{
    FString Canonical;
    if (IsLocalController() && GetNetMode() == NM_Standalone && FAkUGCRoomRoster::ValidateEndpoint(Endpoint, Canonical))
    {
        ClientTravel(Canonical, TRAVEL_Absolute);
    }
}

void AAkUGCPlayerController::LeaveRoom()
{
    if (IsLocalController() && GetNetMode() != NM_Standalone)
    {
        UGameplayStatics::OpenLevel(this, TEXT("/Game/Maps/Phase0"), true, TEXT("local=1"));
    }
}

void AAkUGCPlayerController::ReadyRoom()
{
    if (!IsLocalController()) { return; }
    const AAkUGCGameState* State = GetWorld()->GetGameState<AAkUGCGameState>();
    if (!State) { return; }
    for (const auto& Member : State->GetRoomMembers())
    {
        if (Member.MemberId == RoomMemberId) { ServerSetRoomReady(!Member.bReady); break; }
    }
}

void AAkUGCPlayerController::StartRoom() { if (IsLocalController()) { ServerStartRoom(); } }
void AAkUGCPlayerController::ReturnRoom() { if (IsLocalController()) { ServerReturnRoom(); } }

void AAkUGCPlayerController::ServerSetRoomReady_Implementation(bool bReady)
{
    if (AAkUGCGameMode* Mode = GetWorld()->GetAuthGameMode<AAkUGCGameMode>()) { Mode->SetMemberReady(this, bReady); }
}
void AAkUGCPlayerController::ServerStartRoom_Implementation()
{
    if (AAkUGCGameMode* Mode = GetWorld()->GetAuthGameMode<AAkUGCGameMode>()) { Mode->StartRoomMatch(this); }
}
void AAkUGCPlayerController::ServerReturnRoom_Implementation()
{
    if (AAkUGCGameMode* Mode = GetWorld()->GetAuthGameMode<AAkUGCGameMode>()) { Mode->ReturnRoomToPreparation(this); }
}

void AAkUGCPlayerController::StartOrReady()
{
    if (RoomMemberId > 0) { ReadyRoom(); } else { StartSolo(); }
}
void AAkUGCPlayerController::ReturnOrLeave()
{
    if (RoomMemberId > 0)
    {
        const auto* State = GetWorld()->GetGameState<AAkUGCGameState>();
        const bool bHost = State && State->GetRoomMembers().ContainsByPredicate([&](const FAkUGCRoomMember& Member)
        { return Member.MemberId == RoomMemberId && Member.bHost; });
        if (bHost && State->GetMatchFlow() == EAkUGCMatchFlow::Settlement) { ReturnRoom(); } else { LeaveRoom(); }
    }
    else { ReturnSolo(); }
}

void AAkUGCPlayerController::StartSolo()
{
    if (!IsLocalController() || !HasAuthority()) { return; }
    AAkUGCGameMode* Mode = GetWorld()->GetAuthGameMode<AAkUGCGameMode>();
    FString Error;
    if (Mode && Mode->StartSoloMatch(&Error))
    {
        FGuid ReleaseId;
        if (RuntimeObservation
            && FGuid::Parse(SelectedWorkId, ReleaseId)
            && ReleaseId.IsValid())
        {
            RuntimeObservation->OpenSession(ReleaseId);
        }
    }
    else if (!Error.IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("Start solo rejected: %s"), *Error);
    }
}

void AAkUGCPlayerController::ReturnSolo()
{
    if (!IsLocalController() || !HasAuthority()) { return; }
    AAkUGCGameMode* Mode = GetWorld()->GetAuthGameMode<AAkUGCGameMode>();
    FString Error;
    if (Mode && !Mode->ReturnToPreparation(&Error)) { UE_LOG(LogTemp, Warning, TEXT("Return solo rejected: %s"), *Error); }
}

void AAkUGCPlayerController::SnapOverviewCamera()
{
    CurrentOverviewFocus = OverviewFocus;
    CurrentOverviewDistance = OverviewDistance;
    CurrentOverviewYaw = OverviewYaw;
    OverviewPitch = GetOverviewPitchForDistance();
    CurrentOverviewPitch = OverviewPitch;
    if (!OverviewCamera)
    {
        return;
    }
    // 吸附就是"立刻到位"：滚转也跟着目标值直接落位，不做插值。
    CurrentOverviewRoll = OverviewRoll;
    const FRotator Rotation(CurrentOverviewPitch, CurrentOverviewYaw, CurrentOverviewRoll);
    OverviewCamera->SetActorLocationAndRotation(
        CurrentOverviewFocus - Rotation.Vector() * CurrentOverviewDistance, Rotation);
}

float AAkUGCPlayerController::GetOverviewMaxDistance() const
{
    return AkUGCorcCitadel::IsOrcCitadelMap(GetWorld()) ? 36000.0f : AkOverviewMaxDistance;
}

float AAkUGCPlayerController::GetOverviewBounds() const
{
    return AkUGCorcCitadel::IsOrcCitadelMap(GetWorld()) ? 15000.0f : AkOverviewBounds;
}

float AAkUGCPlayerController::GetOverviewPitchForDistance() const
{
    if (!AkUGCorcCitadel::IsOrcCitadelMap(GetWorld())) { return AkOverviewPitchForDistance(OverviewDistance); }
    const float Alpha = FMath::Clamp((OverviewDistance - AkOverviewMinDistance) / (GetOverviewMaxDistance() - AkOverviewMinDistance), 0.0f, 1.0f);
    return FMath::Lerp(-45.0f, -78.0f, Alpha);
}

void AAkUGCPlayerController::FocusOverviewOn(const FVector& WorldLocation)
{
    const float Bounds = GetOverviewBounds();
    OverviewFocus = FVector(
        FMath::Clamp(WorldLocation.X, -Bounds, Bounds),
        FMath::Clamp(WorldLocation.Y, -Bounds, Bounds),
        0.0f);
}

void AAkUGCPlayerController::ZoomOverview(float Steps)
{
    OverviewDistance = FMath::Clamp(
        OverviewDistance * FMath::Pow(0.88f, Steps), AkOverviewMinDistance, GetOverviewMaxDistance());
    UE_LOG(LogTemp, Verbose, TEXT("[AkUGCamera] Zoom target Distance=%.0f"), OverviewDistance);
}

void AAkUGCPlayerController::PitchOverview(float Degrees)
{
    OverviewPitch = FMath::Clamp(OverviewPitch + Degrees, AkOverviewSteepPitch, AkOverviewFlatPitch);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCamera] Pitch target=%.1f"), OverviewPitch);
}

void AAkUGCPlayerController::BeginOverviewDrag()
{
    bRightDragActive = true;
    RightDragAccumulated = FVector2D::ZeroVector;
    float MouseX = 0.0f;
    float MouseY = 0.0f;
    bDragMousePositionValid = GetMousePosition(MouseX, MouseY);
    LastDragMousePosition = FVector2D(MouseX, MouseY);
}

void AAkUGCPlayerController::EndOverviewDrag()
{
    bRightDragActive = false;
    bDragMousePositionValid = false;
    RightDragAccumulated = FVector2D::ZeroVector;
}

void AAkUGCPlayerController::BeginPitchDrag()
{
    bPitchDragActive = true;
    float MouseX = 0.0f;
    float MouseY = 0.0f;
    bPitchMousePositionValid = GetMousePosition(MouseX, MouseY);
    LastPitchMousePosition = FVector2D(MouseX, MouseY);
}

void AAkUGCPlayerController::EndPitchDrag()
{
    bPitchDragActive = false;
    bPitchMousePositionValid = false;
}

void AAkUGCPlayerController::UpdateOverviewCamera(float DeltaSeconds)
{
    if (!OverviewCamera)
    {
        return;
    }

    // 键盘平移（相对相机朝向），Shift 加速；拉远时移动更快，维持屏幕上的移动速度一致。
    FVector2D PanInput = FVector2D::ZeroVector;
    // WASD 在 RPG 里属于指令卡（W 是技能、A 是攻击移动），只有塔防把它们当平移键；方向键两边都保留。
    const bool bWasdPan = AllowsRawCameraInput();
    if ((bWasdPan && IsInputKeyDown(EKeys::W)) || IsInputKeyDown(EKeys::Up)) { PanInput.Y += 1.0; }
    if ((bWasdPan && IsInputKeyDown(EKeys::S)) || IsInputKeyDown(EKeys::Down)) { PanInput.Y -= 1.0; }
    if ((bWasdPan && IsInputKeyDown(EKeys::D)) || IsInputKeyDown(EKeys::Right)) { PanInput.X += 1.0; }
    if ((bWasdPan && IsInputKeyDown(EKeys::A)) || IsInputKeyDown(EKeys::Left)) { PanInput.X -= 1.0; }

    // War3 式边缘滚屏：鼠标接触可见游戏视口边缘即持续平移。
    // 拖拽操作期间暂停边缘滚屏，避免两套相机输入互相叠加。
    if (!bRightDragActive && !bPitchDragActive && !IsCameraPanSuspended())
    {
        float MouseX = 0.0f;
        float MouseY = 0.0f;
        int32 ViewX = 0;
        int32 ViewY = 0;
        if (GetMousePosition(MouseX, MouseY))
        {
            GetViewportSize(ViewX, ViewY);
            if (ViewX > 0 && ViewY > 0)
            {
                if (MouseX <= AkOverviewEdgeScrollLeftTopPixels) { PanInput.X -= 1.0; }
                else if (MouseX >= ViewX - AkOverviewEdgeScrollPixels) { PanInput.X += 1.0; }
                if (MouseY <= AkOverviewEdgeScrollLeftTopPixels) { PanInput.Y += 1.0; }
                else if (MouseY >= ViewY - AkOverviewEdgeScrollPixels) { PanInput.Y -= 1.0; }
            }
        }
    }

    const FRotator YawRotation(0.0f, CurrentOverviewYaw, 0.0f);
    const FVector Forward = YawRotation.Vector();
    const FVector Right = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

    if (!PanInput.IsNearlyZero())
    {
        PanInput.Normalize();
        const bool bKeyboardPan = (bWasdPan && (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::A)
            || IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::D)))
            || IsInputKeyDown(EKeys::Up) || IsInputKeyDown(EKeys::Down)
            || IsInputKeyDown(EKeys::Left) || IsInputKeyDown(EKeys::Right);
        float PanSpeed = (bKeyboardPan ? AkOverviewPanSpeed : AkOverviewEdgeScrollSpeed)
            * FMath::Max(CurrentOverviewDistance / 5600.0f, 0.35f);
        if (IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift))
        {
            PanSpeed *= AkOverviewPanBoost;
        }
        OverviewFocus += (Forward * PanInput.Y + Right * PanInput.X) * PanSpeed * DeltaSeconds;
    }

    // War3 风格：鼠标保持可见，左键拖拽抓住地图平移。
    // 使用绝对光标位置差，而不是捕获模式下可能丢失的 MouseDelta，保证滑动可靠。
    if (AllowsRawCameraInput() && (bRightDragActive || IsInputKeyDown(EKeys::LeftMouseButton)))
    {
        float MouseX = 0.0f;
        float MouseY = 0.0f;
        if (GetMousePosition(MouseX, MouseY))
        {
            const FVector2D CurrentMouse(MouseX, MouseY);
            if (!bDragMousePositionValid)
            {
                LastDragMousePosition = CurrentMouse;
                bDragMousePositionValid = true;
            }
            else
            {
                const FVector2D MouseDelta = CurrentMouse - LastDragMousePosition;
                LastDragMousePosition = CurrentMouse;
                if (!MouseDelta.IsNearlyZero())
                {
                    RightDragAccumulated += MouseDelta;
                    const float DragScale = CurrentOverviewDistance * 0.0018f;
                    OverviewFocus += Right * (-MouseDelta.X * DragScale) + Forward * (MouseDelta.Y * DragScale);
                }
            }
        }
    }

    // 屏幕 Y 向下为正：右键向上拖更俯视，向下拖更接近水平；鼠标保持可见。
    if (AllowsRawCameraInput() && (bPitchDragActive || IsInputKeyDown(EKeys::RightMouseButton)))
    {
        float MouseX = 0.0f;
        float MouseY = 0.0f;
        if (GetMousePosition(MouseX, MouseY))
        {
            const FVector2D CurrentMouse(MouseX, MouseY);
            if (!bPitchMousePositionValid)
            {
                LastPitchMousePosition = CurrentMouse;
                bPitchMousePositionValid = true;
            }
            else
            {
                const float DeltaY = CurrentMouse.Y - LastPitchMousePosition.Y;
                LastPitchMousePosition = CurrentMouse;
                if (!FMath::IsNearlyZero(DeltaY))
                {
                    OverviewPitch = FMath::Clamp(
                        OverviewPitch + DeltaY * 0.16f, AkOverviewSteepPitch, AkOverviewFlatPitch);
                }
            }
        }
    }

    // Q/E 绕焦点旋转；R/F 仍作为离散俯仰备用键。
    if (AllowsRawCameraInput())
    {
        if (IsInputKeyDown(EKeys::Q)) { OverviewYaw -= AkOverviewRotateSpeed * DeltaSeconds; }
        if (IsInputKeyDown(EKeys::E)) { OverviewYaw += AkOverviewRotateSpeed * DeltaSeconds; }
    }
    OverviewPitch = FMath::Clamp(OverviewPitch, AkOverviewSteepPitch, AkOverviewFlatPitch);

    const bool bCameraInput = !PanInput.IsNearlyZero()
        || bRightDragActive
        || bPitchDragActive
        || IsInputKeyDown(EKeys::LeftMouseButton)
        || IsInputKeyDown(EKeys::RightMouseButton)
        || IsInputKeyDown(EKeys::Q)
        || IsInputKeyDown(EKeys::E);

    const float Bounds = GetOverviewBounds();
    OverviewFocus.X = FMath::Clamp(OverviewFocus.X, -Bounds, Bounds);
    OverviewFocus.Y = FMath::Clamp(OverviewFocus.Y, -Bounds, Bounds);
    OverviewFocus.Z = 0.0f;

    CurrentOverviewFocus = FMath::VInterpTo(CurrentOverviewFocus, OverviewFocus, DeltaSeconds, AkOverviewFocusSmoothing);
    CurrentOverviewDistance = FMath::FInterpTo(CurrentOverviewDistance, OverviewDistance, DeltaSeconds, AkOverviewZoomSmoothing);
    CurrentOverviewYaw = FMath::FInterpTo(CurrentOverviewYaw, OverviewYaw, DeltaSeconds, AkOverviewYawSmoothing);
    CurrentOverviewPitch = FMath::FInterpTo(CurrentOverviewPitch, OverviewPitch, DeltaSeconds, AkOverviewYawSmoothing);

    // 滚转是插值出来的：开关一拨，画面是转过去的，不是跳过去的。
    CurrentOverviewRoll = FMath::FInterpTo(CurrentOverviewRoll, OverviewRoll, DeltaSeconds, AkOverviewYawSmoothing);
    const FRotator Rotation(CurrentOverviewPitch, CurrentOverviewYaw, CurrentOverviewRoll);
    OverviewCamera->SetActorLocationAndRotation(
        CurrentOverviewFocus - Rotation.Vector() * CurrentOverviewDistance, Rotation);
    if (bCameraInput)
    {
        // Verbose：默认不输出，排查相机手感时用来读取真实机位。
        UE_LOG(LogTemp, Verbose, TEXT("[AkUGCamera] Input Focus=%s Distance=%.0f Pitch=%.1f Yaw=%.1f Location=%s"),
            *CurrentOverviewFocus.ToString(), CurrentOverviewDistance, CurrentOverviewPitch, CurrentOverviewYaw,
            *OverviewCamera->GetActorLocation().ToString());
    }
}

void AAkUGCPlayerController::SetOverviewDistance(float Distance)
{
    // The same band the wheel respects, so a command cannot park the camera inside the terrain or in orbit.
    const float MaxDistance = GetOverviewMaxDistance();
    OverviewDistance = FMath::Clamp(Distance, 300.0f, MaxDistance);
    UE_LOG(LogTemp, Log, TEXT("[AkUGCamera] Distance target=%.0f"), OverviewDistance);
}

void AAkUGCPlayerController::ToggleCameraRoll()
{
    // 滚转没有任何玩法作用，只是一个"让你看得见拾取域与 HUD 对齐"的开关，所以默认关、可以随时归零。
    OverviewRoll = static_cast<float>(FAkUGCRpgCameraRoll::Toggled(OverviewRoll, bCameraRollEnabled));
    UE_LOG(LogTemp, Log, TEXT("[AkUGCamera] Roll %s (%.1f)"), bCameraRollEnabled ? TEXT("on") : TEXT("off"),
        OverviewRoll);
}

void AAkUGCPlayerController::AdjustCameraRoll(float Degrees)
{
    OverviewRoll = static_cast<float>(FAkUGCRpgCameraRoll::Adjusted(OverviewRoll, Degrees, bCameraRollEnabled));
    UE_LOG(LogTemp, Log, TEXT("[AkUGCamera] Roll target=%.1f"), OverviewRoll);
}

void AAkUGCPlayerController::BuildTower(int32 SlotNumber)
{
    ToggleBuildSlot(SlotNumber - 1);
}

void AAkUGCPlayerController::ToggleBuildSlot(int32 SlotIndex)
{
    if (!IsLocalController() || !HasAuthority() || !AkUGCGreyValley::IsPlayerBuildMap(GetWorld())) { return; }
    AAkUGCGameMode* Mode = GetWorld()->GetAuthGameMode<AAkUGCGameMode>();
    if (!Mode) { return; }
    bool bBuilt = false;
    FString Error;
    const int32 SlotNumber = SlotIndex + 1;
    const bool bOrcCitadel = AkUGCorcCitadel::IsOrcCitadelMap(GetWorld());
    const int32 Cost = bOrcCitadel ? AkUGCorcCitadel::TowerCost : AkUGCGreyValley::TowerCost;
    if (Mode->TogglePlayerBuildSlot(SlotIndex, bBuilt, &Error))
    {
        BuildStatus = bBuilt
            ? FString::Printf(TEXT("SLOT %d: TOWER BUILT (-%d)"), SlotNumber, Cost)
            : FString::Printf(TEXT("SLOT %d: TOWER REMOVED (+%d)"), SlotNumber, Cost);
    }
    else
    {
        BuildStatus = FString::Printf(TEXT("SLOT %d: %s"), SlotNumber, *Error);
    }
    UE_LOG(LogTemp, Log, TEXT("[AkUGCGreyValley] %s"), *BuildStatus);
}

void AAkUGCPlayerController::ResetOverview()
{
    ApplyDefaultOverview();
}

void AAkUGCPlayerController::ApplyDefaultOverview()
{
    // 这两张地图都以原点为中心，默认机位需要拉远并对准中心。
    const bool bGreyValley = AkUGCGreyValley::IsPlayerBuildMap(GetWorld());
    const bool bOrcCitadel = AkUGCorcCitadel::IsOrcCitadelMap(GetWorld());
    const bool bRpgDemo = GetWorld() && UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName()).EndsWith(TEXT("RPG_CreatorDemo"));
    OverviewFocus = bRpgDemo ? FVector(400.0, 0.0, 0.0) : (bGreyValley ? FVector::ZeroVector : FVector(-780.0, 0.0, 0.0));
    // RPG示例采用近景；兽族城堡仍可拉远到整张300米战场。
    OverviewDistance = bRpgDemo ? 2600.0f : (bOrcCitadel ? 14000.0f : (bGreyValley ? 6200.0f : 5600.0f));
    OverviewYaw = 0.0f;
    OverviewPitch = GetOverviewPitchForDistance();
}
