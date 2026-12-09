#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "AkUGCRpgWorldSubsystem.generated.h"

class AActor;
class USkeletalMeshComponent;

/** World adapter: mechanics are owned by the loaded ECA document, not this adapter. */
UCLASS()
class AKUGCASSETRUNTIME_API UAkUGCRpgWorldSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    virtual bool IsTickable() const override;

    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool LoadProjectJson(const FString& Json, FString& Error);
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool LoadExample(FString& Error);
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool StartProject(FString& Error);
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    void CloseProject();
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool Interact(FName SourceId, FName TargetId, FString& Error);
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool Attack(FName SourceId, FName TargetId, FString& Error);
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool MoveUnit(FName EntityId, const FVector& Location, FString& Error);
    /** Casts the friendly caster's ability in Slot (0-based); TargetId None lets the runtime pick a target. */
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool CastAbilitySlot(FName CasterId, int32 Slot, FName TargetId, FString& Error);
    /** Uses the friendly unit's carried item in Slot (0-based); TargetId None lets the runtime pick a target. */
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool UseItemSlot(FName UnitId, int32 Slot, FName TargetId, FString& Error);
    AActor* FindGroundItemVisual(FName GroundItemId) const;
    /** Player-facing Chinese text for a runtime error. Runtime errors stay English for tests and logs;
     * unknown ones become a generic Chinese notice and the original is logged. */
    static FString PlayerFacing(const FString& RuntimeError);
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    double GetEffectiveAttackDamage(FName UnitId) const { return Runtime.EffectiveAttackDamage(UnitId); }
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool MovePlayerTo(const FVector& Location, FString& Error);
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FAkUGCRpgSnapshot GetSnapshot() const;
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    bool HasProject() const { return bLoaded; }
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FName GetPlayerEntityId() const;
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FName GetEntityForActor(AActor* Actor) const;
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FString GetLastStatus() const { return LastStatus; }
    const FAkUGCRpgDocument& GetDocument() const { return Runtime.GetDocument(); }
    AActor* FindVisual(FName Id) const;
protected:
    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
private:
    void RebuildVisuals();
    /** Creates actors for snapshot units that lack one (including runtime-created units) and removes stale ones. */
    void UpdateVisuals();
    AActor* SpawnVisual(const FAkUGCRpgUnitState& Unit);
    void ClearVisuals();
    bool RequirePlayable(FString& Error) const;
    bool ValidateCommandPair(FName SourceId, FName TargetId, double Range, FString& Error) const;
    FAkUGCRpgRuntime Runtime;
    TMap<FName,TWeakObjectPtr<AActor>> Visuals;
    TMap<FName,TWeakObjectPtr<AActor>> GroundVisuals;
    TArray<TWeakObjectPtr<AActor>> Environment;
    TMap<FName,double> AttackReadyTime;
    TMap<FName,FVector> PreviousLocations;
    FVector PlayerMoveTarget = FVector::ZeroVector;
    bool bMoving = false;
    bool bLoaded = false;
    FString LastStatus;
};
