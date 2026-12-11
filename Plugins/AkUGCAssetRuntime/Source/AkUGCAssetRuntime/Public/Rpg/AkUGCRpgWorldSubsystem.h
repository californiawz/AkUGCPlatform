#pragma once

#include "CoreMinimal.h"
#include "Rpg/AkUGCRpgAnimationSet.h"
#include "Subsystems/WorldSubsystem.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgInterp.h"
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
    /** Player pressed one button of the visible authored dialog; clicks never move the hero. */
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    bool ClickDialogButton(FName DialogId, FName ButtonId, FString& Error);
    /** Dialog body with {variable} placeholders resolved for display; empty for unknown dialogs. */
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FString DialogMessage(FName DialogId) const { return Runtime.DialogMessage(DialogId); }
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FAkUGCRpgSnapshot GetSnapshot() const;
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    bool HasProject() const { return bLoaded; }
    /** The live simulation, for adapters that own the clock themselves (lockstep rooms). */
    FAkUGCRpgRuntime& GetRuntimeMutable() { return Runtime; }
    /** True once a room owns the clock: this adapter then only renders what the room committed. */
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    bool IsExternalClock() const { return bExternalClock; }
    /** Hands the clock to a room (true) or takes it back (false); visuals are driven by RefreshPresentation. */
    void SetExternalClock(bool bEnabled) { bExternalClock = bEnabled; }
    /**
     * A lockstep guest simulates the host's document on its own machine; this lets it load and start a world that
     * the plain client path refuses (there is no authority here, the room is the authority).
     */
    void SetClientSimulation(bool bEnabled);
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    bool IsClientSimulation() const { return bClientSimulation; }
    /**
     * Records where every unit is at a committed frame, so the guest can draw between frames instead of stepping.
     * The simulation is untouched: only the actor transforms read from this.
     */
    void PushInterpolationSample(int32 Frame, double TimeSeconds);
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    bool IsInterpolating() const { return Interpolator.IsRunning(); }
    int32 GetInterpolatedFrames() const { return Interpolator.GetBufferedFrames(); }
    int32 GetInterpolatedSamples() const { return Interpolator.GetLinearSamples(); }
    int32 GetSnappedSamples() const { return Interpolator.GetSnappedSamples(); }
    int32 GetTeleportSamples() const { return Interpolator.GetTeleportSamples(); }
    double GetInterpolationLag() const { return Interpolator.GetLagSeconds(); }
    /** The lag actually in use right now; it moves with the transport when adaptation is on. */
    double GetInterpolationDelay() const { return Interpolator.GetDelaySeconds(); }
    double GetInterpolationJitter() const { return Interpolator.GetArrivalJitter(); }
    double GetInterpolationTargetDelay() const { return Interpolator.GetTargetDelay(); }
    bool IsInterpolationAdaptive() const { return Interpolator.IsAdaptive(); }
    /** Idle / Running / Gapped / Stalled, as an int for logs and probes. */
    int32 GetInterpolationState() const { return static_cast<int32>(Interpolator.GetState()); }
    /** Frames lost in transit since the room started (holes in the committed stream). */
    int32 GetInterpolationGaps() const { return Interpolator.GetGapCount(); }
    /** Times the stream went quiet long enough to freeze the picture. */
    int32 GetInterpolationStalls() const { return Interpolator.GetStallCount(); }
    double GetSecondsSinceFrame() const { return Interpolator.GetSecondsSinceArrival(); }
    /** Re-renders the current snapshot without advancing time; external clock drivers call this each tick. */
    void RefreshPresentation() { UpdateVisuals(); PlayPendingSounds(); }
    /** Trigger debugger switch: while on, every executed action is appended to the snapshot's DebugTrace. */
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    void SetDebugTraceEnabled(bool bEnabled) { Runtime.SetDebugTraceEnabled(bEnabled); }
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    bool IsDebugTraceEnabled() const { return Runtime.IsDebugTraceEnabled(); }
    UFUNCTION(BlueprintCallable, Category="UGC|RPG")
    void ClearDebugTrace() { Runtime.ClearDebugTrace(); }
    /** Oldest to newest, newest last; bounded by AkUGCRpgLimits::MaxDebugTraceSteps. */
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    TArray<FAkUGCRpgDebugStep> GetDebugTrace() const { return Runtime.GetSnapshot().DebugTrace; }
    /** "trigger #action Type (depth N)" title for debugger lists and the in-game overlay. */
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FString DescribeDebugStep(const FAkUGCRpgDebugStep& Step) const { return Runtime.DescribeDebugStep(Step); }
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FName GetPlayerEntityId() const;
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FName GetEntityForActor(AActor* Actor) const;
    UFUNCTION(BlueprintPure, Category="UGC|RPG")
    FString GetLastStatus() const { return LastStatus; }
    /** 输入层写的一句提示（选择、攻击移动等），HUD 直接画出来。 */
    void SetStatus(const FString& Text) { LastStatus = Text; }
    const FAkUGCRpgDocument& GetDocument() const { return Runtime.GetDocument(); }
    AActor* FindVisual(FName Id) const;
protected:
    virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
private:
    void RebuildVisuals();
    /** Spawns authored terrain platforms and doodads into Environment (engine primitives, preset materials). */
    void RebuildGeometry();
    /** Builds one procedural mesh section per heightmap surface kind; empty without a heightmap. */
    void RebuildHeightmapMesh();
    /** Highest authored terrain under a 2D point (heightmap or platform); units stand on it. */
    double GroundHeightAt(const FVector& Location) const;
    /** Spawns one static-mesh part under a prop actor; unregistered parts go with their owner. */
    class UStaticMeshComponent* AddPart(AActor* Owner, const TCHAR* MeshPath, const TCHAR* MaterialPath,
        const FVector& RelativeLocation, const FVector& Scale, const FRotator& Rotation);
    /** Creates actors for snapshot units that lack one (including runtime-created units) and removes stale ones. */
    void UpdateVisuals();
    AActor* SpawnVisual(const FAkUGCRpgUnitState& Unit);
    void ClearVisuals();
    bool RequirePlayable(FString& Error) const;
    bool ValidateCommandPair(FName SourceId, FName TargetId, double Range, FString& Error) const;
    /** Logs the visible dialogs and their button state; makes a PIE session readable from AkUGCPlatform.log. */
    void LogDialogState(const TCHAR* Why) const;
    /** Plays the sound cues the runtime queued since the last tick, then drains them. Paths resolve lazily;
     * a missing asset only logs, because authored audio must never break a running game. */
    void PlayPendingSounds();
    FAkUGCRpgRuntime Runtime;
    /** Guest-side visual smoothing; empty while this machine is not a room's client. */
    FAkUGCRpgVisualInterpolator Interpolator;
    TMap<FName,TWeakObjectPtr<AActor>> Visuals;
    TMap<FName,TWeakObjectPtr<AActor>> GroundVisuals;
    /** Doodad Id -> spawned prop actor, so a destroyed prop can be hidden without rebuilding the scene. */
    TMap<FName,TWeakObjectPtr<AActor>> DoodadVisuals;
    TArray<TWeakObjectPtr<AActor>> Environment;
    /** Heightmap terrain sections, one procedural mesh actor per surface kind. */
    TArray<TWeakObjectPtr<AActor>> TerrainSections;
    TMap<FName,double> AttackReadyTime;
    TMap<FName,FVector> PreviousLocations;
    /**
     * Per-unit vertical correction for units drawn with a document `model`. An imported mesh keeps its own origin, so the
     * ground offset that suits the engine primitives would sink or float it; these keep its feet on the ground.
     */
    TMap<FName,double> VisualMeshOffsets;
    TMap<FName,double> VisualMeshHeights;
    /** Skeletal units keep the clips that match their model, plus the clip currently playing, so the update loop only
     *  swaps when the locomotion state actually changes. */
    TMap<FName, FAkUGCRpgAnimationSet> UnitClips;
    TMap<FName,class UAnimSequence*> PlayingClip;
    FVector PlayerMoveTarget = FVector::ZeroVector;
    bool bMoving = false;
    bool bLoaded = false;
    /** True while a lockstep room owns this world: the client side then loads and starts like the host does. */
    bool bClientSimulation = false;
    /** A lockstep room advances the runtime; this subsystem must not advance it a second time. */
    bool bExternalClock = false;
    FString LastStatus;
};
