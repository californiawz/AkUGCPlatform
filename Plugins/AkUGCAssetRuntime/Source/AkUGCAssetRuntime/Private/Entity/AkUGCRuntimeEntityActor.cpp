#include "Entity/AkUGCRuntimeEntityActor.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "Engine/StaticMesh.h"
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
        { Path = TEXT("/Game/Art/Materials/M_StoneGround.M_StoneGround"); }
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
    PrimaryActorTick.bCanEverTick = false;
    bReplicates = true;
    SetReplicateMovement(true);

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    SetRootComponent(SceneRoot);

    VisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualMesh"));
    VisualMesh->SetupAttachment(SceneRoot);
    VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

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
#if !UE_SERVER
    if (UMaterialInterface* Material = ResolvePrefabMaterial(PrefabId))
    {
        VisualMesh->SetMaterial(0, Material);
    }
#endif
#if WITH_EDITORONLY_DATA
    if (EditorSprite)
    {
        EditorSprite->SetVisibility(Mesh == nullptr);
    }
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
    if (GetNetMode() == NM_Client) { OnRep_PrefabId(); }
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
