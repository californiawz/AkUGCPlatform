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

    // 相机实际状态（插值后的当前值）
    FVector CurrentOverviewFocus = FVector(-780.0, 0.0, 0.0);
    float CurrentOverviewDistance = 5600.0f;
    float CurrentOverviewYaw = 0.0f;

    void UpdateOverviewCamera(float DeltaSeconds);
    void ZoomOverview(float Steps);
    void ZoomOverviewIn() { ZoomOverview(1.0f); }
    void ZoomOverviewOut() { ZoomOverview(-1.0f); }
    void ResetOverview();
};
