#include "Game/AkUGCPlayerController.h"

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
#include "Game/AkUGCRoom.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Release/AkUGCPlayerRegistryState.h"

namespace
{
    // 塔防俯视相机的可调范围：距离决定高度，同时驱动俯角。
    constexpr float AkOverviewMinDistance = 2400.0f;
    constexpr float AkOverviewMaxDistance = 13000.0f;
    constexpr float AkOverviewFlatPitch = -34.0f;
    constexpr float AkOverviewSteepPitch = -78.0f;
    constexpr float AkOverviewBounds = 12000.0f;
    constexpr float AkOverviewPanSpeed = 2600.0f;
    constexpr float AkOverviewPanBoost = 2.4f;
    constexpr float AkOverviewRotateSpeed = 95.0f;
    constexpr float AkOverviewFocusSmoothing = 9.0f;
    constexpr float AkOverviewZoomSmoothing = 8.0f;
    constexpr float AkOverviewYawSmoothing = 11.0f;

    /** 拉近看局部时角度更平，拉远看全局时更俯视，避免远处穿帮和近处眩晕。 */
    float AkOverviewPitchForDistance(float Distance)
    {
        const float Alpha = FMath::Clamp(
            (Distance - AkOverviewMinDistance) / (AkOverviewMaxDistance - AkOverviewMinDistance), 0.0f, 1.0f);
        return FMath::Lerp(AkOverviewFlatPitch, AkOverviewSteepPitch, Alpha);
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

        // 俯视相机：滚轮缩放、Home 复位；WASD/方向键平移、Q/E 旋转、右键拖拽都在 Tick 中逐帧读取。
        InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AAkUGCPlayerController::ZoomOverviewIn);
        InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AAkUGCPlayerController::ZoomOverviewOut);
        InputComponent->BindKey(EKeys::Home, IE_Pressed, this, &AAkUGCPlayerController::ResetOverview);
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
            }
            // 初始机位与原来写死的 (-4000,0,4600) / pitch -55 等价：
            // 焦点 (-780,0,0)、距离 5600、yaw 0；之后由玩家自由平移缩放。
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
    if (!OverviewCamera)
    {
        return;
    }
    const FRotator Rotation(AkOverviewPitchForDistance(CurrentOverviewDistance), CurrentOverviewYaw, 0.0f);
    OverviewCamera->SetActorLocationAndRotation(
        CurrentOverviewFocus - Rotation.Vector() * CurrentOverviewDistance, Rotation);
}

void AAkUGCPlayerController::FocusOverviewOn(const FVector& WorldLocation)
{
    OverviewFocus = FVector(
        FMath::Clamp(WorldLocation.X, -AkOverviewBounds, AkOverviewBounds),
        FMath::Clamp(WorldLocation.Y, -AkOverviewBounds, AkOverviewBounds),
        0.0f);
}

void AAkUGCPlayerController::ZoomOverview(float Steps)
{
    OverviewDistance = FMath::Clamp(
        OverviewDistance * FMath::Pow(0.88f, Steps), AkOverviewMinDistance, AkOverviewMaxDistance);
    UE_LOG(LogTemp, Verbose, TEXT("[AkUGCamera] Zoom target Distance=%.0f"), OverviewDistance);
}

void AAkUGCPlayerController::UpdateOverviewCamera(float DeltaSeconds)
{
    if (!OverviewCamera)
    {
        return;
    }

    // 键盘平移（相对相机朝向），Shift 加速；拉远时移动更快，维持屏幕上的移动速度一致。
    FVector2D PanInput = FVector2D::ZeroVector;
    if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) { PanInput.Y += 1.0; }
    if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) { PanInput.Y -= 1.0; }
    if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) { PanInput.X += 1.0; }
    if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) { PanInput.X -= 1.0; }

    const FRotator YawRotation(0.0f, CurrentOverviewYaw, 0.0f);
    const FVector Forward = YawRotation.Vector();
    const FVector Right = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

    if (!PanInput.IsNearlyZero())
    {
        PanInput.Normalize();
        float PanSpeed = AkOverviewPanSpeed * FMath::Max(CurrentOverviewDistance / 5600.0f, 0.35f);
        if (IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift))
        {
            PanSpeed *= AkOverviewPanBoost;
        }
        OverviewFocus += (Forward * PanInput.Y + Right * PanInput.X) * PanSpeed * DeltaSeconds;
    }

    // 按住右键拖拽平移：位移按当前距离换算，拖到哪看到哪。
    if (IsInputKeyDown(EKeys::RightMouseButton))
    {
        float MouseDeltaX = 0.0f;
        float MouseDeltaY = 0.0f;
        GetInputMouseDelta(MouseDeltaX, MouseDeltaY);
        if (!FMath::IsNearlyZero(MouseDeltaX) || !FMath::IsNearlyZero(MouseDeltaY))
        {
            const float DragScale = CurrentOverviewDistance * 0.0018f;
            OverviewFocus += Right * (-MouseDeltaX * DragScale) + Forward * (MouseDeltaY * DragScale);
        }
    }

    // Q/E 绕焦点旋转。
    if (IsInputKeyDown(EKeys::Q)) { OverviewYaw -= AkOverviewRotateSpeed * DeltaSeconds; }
    if (IsInputKeyDown(EKeys::E)) { OverviewYaw += AkOverviewRotateSpeed * DeltaSeconds; }

    const bool bCameraInput = !PanInput.IsNearlyZero()
        || IsInputKeyDown(EKeys::RightMouseButton)
        || IsInputKeyDown(EKeys::Q)
        || IsInputKeyDown(EKeys::E);

    OverviewFocus.X = FMath::Clamp(OverviewFocus.X, -AkOverviewBounds, AkOverviewBounds);
    OverviewFocus.Y = FMath::Clamp(OverviewFocus.Y, -AkOverviewBounds, AkOverviewBounds);
    OverviewFocus.Z = 0.0f;

    CurrentOverviewFocus = FMath::VInterpTo(CurrentOverviewFocus, OverviewFocus, DeltaSeconds, AkOverviewFocusSmoothing);
    CurrentOverviewDistance = FMath::FInterpTo(CurrentOverviewDistance, OverviewDistance, DeltaSeconds, AkOverviewZoomSmoothing);
    CurrentOverviewYaw = FMath::FInterpTo(CurrentOverviewYaw, OverviewYaw, DeltaSeconds, AkOverviewYawSmoothing);

    const FRotator Rotation(AkOverviewPitchForDistance(CurrentOverviewDistance), CurrentOverviewYaw, 0.0f);
    OverviewCamera->SetActorLocationAndRotation(
        CurrentOverviewFocus - Rotation.Vector() * CurrentOverviewDistance, Rotation);
    if (bCameraInput)
    {
        // Verbose：默认不输出，排查相机手感时用来读取真实机位。
        UE_LOG(LogTemp, Verbose, TEXT("[AkUGCamera] Input Focus=%s Distance=%.0f Yaw=%.0f Location=%s"),
            *CurrentOverviewFocus.ToString(), CurrentOverviewDistance, CurrentOverviewYaw,
            *OverviewCamera->GetActorLocation().ToString());
    }
}

void AAkUGCPlayerController::ResetOverview()
{
    OverviewFocus = FVector(-780.0, 0.0, 0.0);
    OverviewDistance = 5600.0f;
    OverviewYaw = 0.0f;
}
