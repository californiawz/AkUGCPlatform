#pragma once

#include "GameFramework/PlayerController.h"
#include "AkUGCPlayerController.generated.h"

struct FAkUGCPlayerRegistryState;
class FAkUGCRuntimeObservation;

UCLASS()
class AKUGCPLATFORM_API AAkUGCPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    AAkUGCPlayerController();
    virtual ~AAkUGCPlayerController() override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupInputComponent() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void SetRoomMemberId(int32 Id) { if (HasAuthority()) { RoomMemberId = Id; } }
    int32 GetRoomMemberId() const { return RoomMemberId; }

    /** RTS/塔防俯视相机：把观察焦点平移到世界坐标（z 会被投影到地面）。 */
    UFUNCTION(BlueprintCallable, Category = "AkUGC|Camera")
    void FocusOverviewOn(const FVector& WorldLocation);
    /** 立即把相机吸附到当前目标值，跳过平滑插值。 */
    UFUNCTION(BlueprintCallable, Category = "AkUGC|Camera")
    void SnapOverviewCamera();
    /** 滚轮缩放：塔防用滚轮绑定，RPG 用同一入口，但键位各自绑自己的。 */
    void ZoomOverviewBy(float Steps) { ZoomOverview(Steps); }
    /** 俯仰：RPG 用中键纵向拖拽改俯仰。 */
    void PitchOverviewBy(float Degrees) { PitchOverview(Degrees); }

    UFUNCTION(Exec)
    void HostRoom();
    UFUNCTION(Exec)
    void JoinRoom(const FString& Endpoint);
    UFUNCTION(Exec)
    void LeaveRoom();
    UFUNCTION(Exec)
    void ReadyRoom();
    UFUNCTION(Exec)
    void StartRoom();
    UFUNCTION(Exec)
    void ReturnRoom();

    UFUNCTION(Server, Reliable)
    void ServerSetRoomReady(bool bReady);
    UFUNCTION(Server, Reliable)
    void ServerStartRoom();
    UFUNCTION(Server, Reliable)
    void ServerReturnRoom();

    UFUNCTION(Exec)
    void StartSolo();

    UFUNCTION(Exec)
    void ReturnSolo();

    /** 灰谷隘口准备阶段控制台命令：BuildTower 1..6 建造/拆除对应塔位（与数字键相同）。 */
    UFUNCTION(Exec)
    void BuildTower(int32 SlotNumber);

    UFUNCTION(Exec)
    void ListWorks();
    UFUNCTION(Exec)
    void ImportWork(const FString& SharePath, const FString& IndependentlyTrustedPublicKey);
    UFUNCTION(Exec)
    void FetchRegistryWork(const FString& RegistryBaseUrl,
        const FString& BearerToken, const FString& ReleaseId,
        const FString& IndependentlyTrustedPublicKey);
    UFUNCTION(Exec)
    void FetchRegistryProjectWork(const FString& RegistryBaseUrl,
        const FString& BearerToken, const FString& ProjectId,
        const FString& IndependentlyTrustedPublicKey);
    UFUNCTION(Exec)
    void CancelRegistryWork();
    UFUNCTION(Exec)
    void ExportWork(const FString& ReleaseId, const FString& Destination);
    UFUNCTION(Exec)
    void DeleteWork(const FString& ReleaseId);
    UFUNCTION(Exec)
    void PlayWork(const FString& ReleaseId);
    void NextWork();
    void PlaySelectedWork();
    FString GetWorkLibraryStatus() const { return WorkLibraryStatus; }
    bool HasPendingRegistryWork() const;
    FString GetRegistryFailureCode() const;
    static FString WorkLibraryDirectory();
    /** A spectator drives the camera through this; nothing else may fight the player's own camera input for it. */
    void SetOverviewFocus(const FVector& InFocus) { OverviewFocus = InFocus; }
    /**
     * 相机是否接受"原始按键"输入：左键拖拽平移、右键拖拽俯仰、WASD/QE/R/F 键位。
     *
     * 塔防要这一套（它没有选择与下令，鼠标左键空着）；RPG 的 War3 操作层里左键是选择、右键是下令、WASD/QE 是
     * 指令卡，同一批按键不能同时驱动相机，所以那个控制器把这个开关关掉，只留边缘滚屏、滚轮缩放与中键拖拽。
     */
    virtual bool AllowsRawCameraInput() const { return true; }
    /**
     * 相机是否应当暂停"边缘滚屏"。
     *
     * RPG 在按住左键拖选框时用得上：光标被推到屏幕边缘去框住远处单位时，画面如果同时跟着滚动，框选范围会一直漂。
     * 塔防没有框选，保持不暂停。
     */
    virtual bool IsCameraPanSuspended() const { return false; }
    FVector GetOverviewFocus() const { return OverviewFocus; }
    /** 当前视距（相机到焦点的距离）；点选半径按它缩放。 */
    float GetOverviewDistance() const { return CurrentOverviewDistance; }
    /** 直接设定视距（会被本关上下限夹住）；给开发用的取景命令和截图脚本一个入口。 */
    void SetOverviewDistance(float Distance);
    /** 当前俯仰（负值向下看）；点选半径还要按它修正屏幕纵向压缩。 */
    float GetOverviewPitch() const { return CurrentOverviewPitch; }
    /** 当前滚转（度）；HUD 与拾取椭圆都按它对齐。 */
    float GetOverviewRoll() const { return CurrentOverviewRoll; }
    /** 相机滚转：L 切换开关（0 ↔ 默认角度），逗号/句号微调。设计上只给 RPG 用，塔防保持 0。 */
    virtual void ToggleCameraRoll();
    void AdjustCameraRoll(float Degrees);
    bool IsCameraRollEnabled() const { return bCameraRollEnabled; }

private:
    FAkUGCPlayerRegistryState* RegistryState = nullptr;
    FAkUGCRuntimeObservation* RuntimeObservation = nullptr;
    bool bSessionObservationQueued = false;
    FString SelectedWorkId;
    FString WorkLibraryStatus;
    UPROPERTY(Replicated)
    int32 RoomMemberId = 0;
    void StartOrReady();
    void ReturnOrLeave();
    void RejectMismatchedServerRelease();
    bool bServerReleasePinChecked = false;

    /** 塔防俯视相机；本地控制器在 BeginPlay 创建并作为 view target。 */
    UPROPERTY(Transient)
    TObjectPtr<class ACameraActor> OverviewCamera;

    // 相机目标状态（输入只改目标值，Tick 里平滑逼近，保证手感连续）
    FVector OverviewFocus = FVector(-780.0, 0.0, 0.0);
    float OverviewDistance = 5600.0f;
    float OverviewYaw = 0.0f;
    float OverviewPitch = -55.0f;
    /** 滚转目标与实际值；开关关闭时目标恒为 0，插值会把它平滑地带回去。 */
    float OverviewRoll = 0.0f;
    float CurrentOverviewRoll = 0.0f;
    bool bCameraRollEnabled = false;

    // 相机实际状态（插值后的当前值）
    FVector CurrentOverviewFocus = FVector(-780.0, 0.0, 0.0);
    float CurrentOverviewDistance = 5600.0f;
    float CurrentOverviewYaw = 0.0f;
    float CurrentOverviewPitch = -55.0f;
    bool bRightDragActive = false;
    bool bPitchDragActive = false;
    bool bDragMousePositionValid = false;
    bool bPitchMousePositionValid = false;
    FVector2D LastDragMousePosition = FVector2D::ZeroVector;
    FVector2D LastPitchMousePosition = FVector2D::ZeroVector;
    FVector2D RightDragAccumulated = FVector2D::ZeroVector;

    void UpdateOverviewCamera(float DeltaSeconds);
    void BeginOverviewDrag();
    void EndOverviewDrag();
    void BeginPitchDrag();
    void EndPitchDrag();
    void ZoomOverview(float Steps);
    void ZoomOverviewIn() { ZoomOverview(1.0f); }
    void ZoomOverviewOut() { ZoomOverview(-1.0f); }
    void PitchOverview(float Degrees);
    void PitchOverviewUp() { PitchOverview(8.0f); }
    void PitchOverviewDown() { PitchOverview(-8.0f); }
    void ResetOverview();
    void ApplyDefaultOverview();
    float GetOverviewMaxDistance() const;
    float GetOverviewBounds() const;
    float GetOverviewPitchForDistance() const;

    // 灰谷隘口：准备阶段 1-6 建造/拆除玩家塔。
    FString BuildStatus;
    void ToggleBuildSlot(int32 SlotIndex);
    void ToggleBuildSlot1() { ToggleBuildSlot(0); }
    void ToggleBuildSlot2() { ToggleBuildSlot(1); }
    void ToggleBuildSlot3() { ToggleBuildSlot(2); }
    void ToggleBuildSlot4() { ToggleBuildSlot(3); }
    void ToggleBuildSlot5() { ToggleBuildSlot(4); }
    void ToggleBuildSlot6() { ToggleBuildSlot(5); }
    void ToggleBuildSlot7() { ToggleBuildSlot(6); }
    void ToggleBuildSlot8() { ToggleBuildSlot(7); }

public:
    FString GetBuildStatus() const { return BuildStatus; }
};
