#include "Entity/AkUGCRuntimeEntityActor.h"

#include "Animation/AnimSequence.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Prefab/AkUGCOfficialPrefabCatalog.h"
#include "Prefab/AkUGCPrefabRegistry.h"
#include "Scene/AkUGCSceneRuntime.h"

#if WITH_EDITORONLY_DATA
#include "Components/BillboardComponent.h"
#include "Engine/Texture2D.h"
#include "UObject/ConstructorHelpers.h"
#endif

namespace
{
#if !UE_SERVER
    // Stylised art materials resolved by official Prefab type. Paths must stay in
    // sync with Content/Art/Materials; a missing asset silently keeps the engine
    // default material so the visual layer never fails the scene.
    UMaterialInterface* ResolvePrefabMaterial(FName PrefabId)
    {
        const TCHAR* Path = nullptr;
        if (PrefabId == TEXT("official.environment.ground"))
        { Path = TEXT("/Game/WoWAuthorized/Materials/M_WoWNightElfGround.M_WoWNightElfGround"); }
        else if (PrefabId == TEXT("official.environment.wall") || PrefabId == TEXT("official.gameplay.base")
            || PrefabId == TEXT("official.gameplay.goal") || PrefabId == TEXT("official.tower.basic"))
        { Path = TEXT("/Game/Art/Materials/M_StoneWall.M_StoneWall"); }
        else if (PrefabId == TEXT("official.unit.basic_enemy") || PrefabId == TEXT("official.gameplay.enemy_spawn"))
        { Path = TEXT("/Game/Art/Materials/M_EmissiveFire.M_EmissiveFire"); }
        // Path nodes sit at ground level; keeping the default material avoids
        // z-fighting with the ground plane.
        if (!Path) { return nullptr; }

        static TMap<FString, TWeakObjectPtr<UMaterialInterface>> Cache;
        const FString Key(Path);
        if (const TWeakObjectPtr<UMaterialInterface>* Cached = Cache.Find(Key))
        { if (UMaterialInterface* Material = Cached->Get()) { return Material; } }
        UMaterialInterface* Loaded = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, Path));
        Cache.Add(Key, Loaded);
        return Loaded;
    }
#endif
}

AAkUGCRuntimeEntityActor::AAkUGCRuntimeEntityActor()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    bReplicates = true;
    SetReplicateMovement(true);

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    SetRootComponent(SceneRoot);

    VisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualMesh"));
    VisualMesh->SetupAttachment(SceneRoot);
    VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    AnimatedUnit = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("AnimatedUnit"));
    AnimatedUnit->SetupAttachment(SceneRoot);
    AnimatedUnit->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    AnimatedUnit->SetVisibility(false);
    AnimatedUnit->SetAbsolute(false, true, false);

    UnitBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("UnitBody"));
    UnitBody->SetupAttachment(SceneRoot);
    UnitBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    UnitBody->SetVisibility(false);
    // 绝对旋转：单位始终竖直站立，不受出生锚点 / 路径节点朝向影响。
    UnitBody->SetAbsolute(false, true, false);

    UnitHead = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("UnitHead"));
    UnitHead->SetupAttachment(SceneRoot);
    UnitHead->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    UnitHead->SetVisibility(false);
    UnitHead->SetAbsolute(false, true, false);

#if WITH_EDITORONLY_DATA
    EditorSprite = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("EditorSprite"));
    if (EditorSprite && !IsRunningCommandlet())
    {
        static ConstructorHelpers::FObjectFinderOptional<UTexture2D> SpriteTexture(
            TEXT("/Engine/EditorResources/S_TargetPoint"));
        EditorSprite->Sprite = SpriteTexture.Get();
        EditorSprite->SetRelativeScale3D_Direct(FVector(0.5));
        EditorSprite->bIsScreenSizeScaled = true;
        EditorSprite->SetupAttachment(SceneRoot);
    }
#endif
}

void AAkUGCRuntimeEntityActor::SetVisualMesh(UStaticMesh* Mesh)
{
    VisualMesh->SetStaticMesh(Mesh);
    // 保留占位网格引用用于Prefab解析；有角色造型时隐藏，不再叠发光球。
    VisualMesh->SetVisibility(Mesh != nullptr);
    SetActorTickEnabled(false);
    if (PrefabId == TEXT("official.unit.basic_enemy") && Mesh != nullptr)
    {
        ApplyUnitVisual();
    }
    else
    {
        AnimatedUnit->SetVisibility(false);
        AnimatedUnit->Stop();
        UnitBody->SetVisibility(false);
        UnitHead->SetVisibility(false);
    }
#if !UE_SERVER
    if (UMaterialInterface* Material = ResolvePrefabMaterial(PrefabId))
    {
        VisualMesh->SetMaterial(0, Material);
    }
    const bool bOrcCitadel = GetWorld()
        && UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName()).EndsWith(TEXT("TD_OrcCitadel"));
    if (bOrcCitadel && Mesh)
    {
        // 城堡与赤土地面已作为静态场景保存；逻辑锚点保留但不叠白模。
        if (PrefabId == TEXT("official.gameplay.base") || PrefabId == TEXT("official.gameplay.goal")
            || PrefabId == TEXT("official.gameplay.path_node") || PrefabId == TEXT("official.gameplay.enemy_spawn")
            || PrefabId == TEXT("official.environment.ground"))
        {
            VisualMesh->SetVisibility(false);
        }
        else if (PrefabId == TEXT("official.tower.basic"))
        {
            UStaticMesh* OrcTower = LoadObject<UStaticMesh>(nullptr,
                TEXT("/Game/WoWAuthorized/OrcCitadel/SM_WoW_OrcTower.SM_WoW_OrcTower"));
            if (OrcTower)
            {
                VisualMesh->SetStaticMesh(OrcTower);
                VisualMesh->EmptyOverrideMaterials();
                VisualMesh->SetRelativeScale3D(FVector(0.36));
                VisualMesh->SetVisibility(true);
            }
        }
    }
#endif
#if WITH_EDITORONLY_DATA
    if (EditorSprite)
    {
        EditorSprite->SetVisibility(Mesh == nullptr);
    }
#endif
}

void AAkUGCRuntimeEntityActor::ApplyUnitVisual()
{
#if !UE_SERVER
    // 优先使用已授权 WoW 客户端导出的 Gnoll 骨骼角色与内嵌动作；若资产不可用，
    // 再回退到既有 Fab 角色，最后使用程序化占位单位，保证基础玩法始终可运行。
    static USkeletalMesh* WoWUnitMesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/WoWAuthorized/Creatures/Gnoll/SK_WoW_Gnoll.SK_WoW_Gnoll"));
    static UAnimSequence* WoWUnitAnimation = LoadObject<UAnimSequence>(nullptr,
        TEXT("/Game/WoWAuthorized/Creatures/Gnoll/A_WoW_Gnoll_Run_V0.A_WoW_Gnoll_Run_V0"));
    static USkeletalMesh* FabUnitMesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/MedievalAssassinGirl/SK_MedievalAssassinGirl.SK_MedievalAssassinGirl"));
    static UAnimSequence* FabUnitAnimation = LoadObject<UAnimSequence>(nullptr,
        TEXT("/Game/Fab/MedievalAssassinGirl/SK_MedievalAssassinGirl_Anim.SK_MedievalAssassinGirl_Anim"));
    USkeletalMesh* UnitMesh = WoWUnitMesh ? WoWUnitMesh : FabUnitMesh;
    UAnimSequence* UnitAnimation = WoWUnitMesh ? WoWUnitAnimation : FabUnitAnimation;
    if (UnitMesh)
    {
        if (VisualMesh)
        {
            VisualMesh->SetVisibility(false);
        }
        LastUnitVisualLocation = GetActorLocation();
        SetActorTickEnabled(true);
        AnimatedUnit->SetSkeletalMesh(UnitMesh);
        if (WoWUnitMesh)
        {
            UE_LOG(LogTemp, Display, TEXT("WoW authorized Gnoll visual active: Mesh=%s Animation=%s"),
                *WoWUnitMesh->GetPathName(), UnitAnimation ? *UnitAnimation->GetPathName() : TEXT("None"));
        }
        AnimatedUnit->SetRelativeLocation(FVector::ZeroVector);
        AnimatedUnit->SetRelativeRotation(FRotator::ZeroRotator);
        // Gnoll 已将米制 GLB 正确烘焙为厘米制，运行时只做轻微可读性放大。
        AnimatedUnit->SetRelativeScale3D(WoWUnitMesh ? FVector(1.08) : FVector(1.35));
        AnimatedUnit->SetVisibility(true);
        if (UnitAnimation && UnitAnimation->GetSkeleton() == UnitMesh->GetSkeleton())
        {
            AnimatedUnit->SetAnimationMode(EAnimationMode::AnimationSingleNode);
            AnimatedUnit->SetAnimation(UnitAnimation);
            AnimatedUnit->Play(true);
        }
        UnitBody->SetVisibility(false);
        UnitHead->SetVisibility(false);
        return;
    }

    AnimatedUnit->SetVisibility(false);
    AnimatedUnit->Stop();
    static UStaticMesh* UnitBodyMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static UStaticMesh* UnitHeadMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (VisualMesh)
    {
        VisualMesh->SetRelativeLocation(FVector(0.0, 0.0, 150.0));
        VisualMesh->SetRelativeScale3D(FVector(0.2));
    }
    static UMaterialInterface* UnitBodyMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_UnitBody.M_UnitBody"));
    static UMaterialInterface* UnitHeadGlowMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Art/Materials/M_UnitHeadGlow.M_UnitHeadGlow"));
    UnitBody->SetStaticMesh(UnitBodyMesh);
    UnitBody->SetRelativeLocation(FVector(0.0, 0.0, 130.0));
    UnitBody->SetRelativeRotation(FRotator::ZeroRotator);
    UnitBody->SetRelativeScale3D(FVector(0.72, 0.72, 2.6));
    UnitHead->SetStaticMesh(UnitHeadMesh);
    UnitHead->SetRelativeLocation(FVector(0.0, 0.0, 285.0));
    UnitHead->SetRelativeScale3D(FVector(0.62));
    if (UnitBodyMaterial) { UnitBody->SetMaterial(0, UnitBodyMaterial); }
    if (UnitHeadGlowMaterial) { UnitHead->SetMaterial(0, UnitHeadGlowMaterial); }
    UnitBody->SetVisibility(true);
    UnitHead->SetVisibility(true);
#endif
}

void AAkUGCRuntimeEntityActor::SetEntityIdentity(const FGuid& InEntityId, const FName& InPrefabId)
{
    EntityId = InEntityId;
    PrefabId = InPrefabId;
}

void AAkUGCRuntimeEntityActor::BeginPlay()
{
    Super::BeginPlay();
    LastUnitVisualLocation = GetActorLocation();
    if (GetNetMode() == NM_Client) { OnRep_PrefabId(); }
}

void AAkUGCRuntimeEntityActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
#if !UE_SERVER
    // 本地表现跟随实际位移，兼容权威路径移动和客户端复制；不改变逻辑Actor朝向。
    const FVector Location = GetActorLocation();
    const FVector Movement = (Location - LastUnitVisualLocation) * FVector(1.0, 1.0, 0.0);
    LastUnitVisualLocation = Location;
    if (Movement.SizeSquared() > UE_KINDA_SMALL_NUMBER && DeltaSeconds > UE_SMALL_NUMBER)
    {
        const FRotator Facing(0.0, Movement.Rotation().Yaw, 0.0);
        AnimatedUnit->SetWorldRotation(Facing);
        UnitBody->SetWorldRotation(Facing);
        UnitHead->SetWorldRotation(Facing);
        if (AnimatedUnit->IsVisible())
        {
            const float Scale = FMath::Max(AnimatedUnit->GetComponentScale().X, 0.01f);
            const float Speed = Movement.Size() / DeltaSeconds;
            AnimatedUnit->SetPlayRate(FMath::Clamp(Speed / (400.0f * Scale), 0.6f, 3.0f));
        }
    }
#endif
}

void AAkUGCRuntimeEntityActor::OnRep_PrefabId()
{
#if !UE_SERVER
    SetVisualMesh(nullptr);
    if (GetNetMode() == NM_DedicatedServer || PrefabId.IsNone()) { return; }
    static const FAkUGCPrefabRegistry Registry = []()
    {
        FAkUGCPrefabRegistry Result;
        FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Result);
        return Result;
    }();
    const FSoftObjectPath* Path = Registry.ResolveAsset(PrefabId, FAkUGCSceneRuntime::GetCurrentPlatformVariant());
    if (!Path || !Path->IsValid()) { return; }
    UStaticMesh* Mesh = Cast<UStaticMesh>(Path->TryLoad());
    if (Mesh) { SetVisualMesh(Mesh); }
    else { UE_LOG(LogTemp, Warning, TEXT("Failed to resolve replicated official Prefab visual: %s"), *PrefabId.ToString()); }
#endif
}

void AAkUGCRuntimeEntityActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    DOREPLIFETIME(AAkUGCRuntimeEntityActor, EntityId);
    DOREPLIFETIME(AAkUGCRuntimeEntityActor, PrefabId);
}
