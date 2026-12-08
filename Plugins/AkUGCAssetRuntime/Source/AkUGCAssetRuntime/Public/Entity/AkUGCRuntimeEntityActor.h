#pragma once

#include "GameFramework/Actor.h"
#include "AkUGCRuntimeEntityActor.generated.h"

class UBillboardComponent;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS(NotPlaceable)
class AKUGCASSETRUNTIME_API AAkUGCRuntimeEntityActor : public AActor
{
    GENERATED_BODY()

public:
    AAkUGCRuntimeEntityActor();

    void SetVisualMesh(UStaticMesh* Mesh);

    // 稳定复制标识：权威端设置后随 Actor 复制到客户端，用于跨端关联实体。
    void SetEntityIdentity(const FGuid& InEntityId, const FName& InPrefabId);

    UFUNCTION(BlueprintPure, Category = "UGC|Runtime")
    FGuid GetEntityId() const { return EntityId; }

    UFUNCTION(BlueprintPure, Category = "UGC|Runtime")
    FName GetPrefabId() const { return PrefabId; }

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC")
    TObjectPtr<UStaticMeshComponent> VisualMesh;

    // 优先显示带骨骼动画的授权 WoW Gnoll；缺失时依次回退到 Fab 角色和程序化占位造型。
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC")
    TObjectPtr<USkeletalMeshComponent> AnimatedUnit;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC")
    TObjectPtr<UStaticMeshComponent> UnitBody;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UGC")
    TObjectPtr<UStaticMeshComponent> UnitHead;

#if WITH_EDITORONLY_DATA
    UPROPERTY(Transient)
    TObjectPtr<UBillboardComponent> EditorSprite;
#endif

private:
    friend class FAkUGCReplicatedPrefabVisualTest;

    // 应用官方敌兵的可辨认单位造型（躯干 + 头部），仅本地表现层使用。
    void ApplyUnitVisual();
    FVector LastUnitVisualLocation = FVector::ZeroVector;

    UFUNCTION()
    void OnRep_PrefabId();

    // 稳定复制标识（仅权威端写入，复制到所有客户端）。
    UPROPERTY(Replicated, meta = (AllowPrivateAccess = "true"))
    FGuid EntityId;

    UPROPERTY(ReplicatedUsing = OnRep_PrefabId, meta = (AllowPrivateAccess = "true"))
    FName PrefabId;
};
