#pragma once
#include "EditorSubsystem.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgPackage.h"
#include "AkUGCRpgCreatorSubsystem.generated.h"

UENUM(BlueprintType)
enum class EAkUGCRpgAuthorElement : uint8
{
    Unit, Item, Entity, Region, Variable, Trigger, Ability, Buff, Quest, Terrain, Doodad, Dialog, Player, Sound, Ui
};

/** Authoring state is separate from RPG runtime state. */
UCLASS()
class AKUGCEDITOR_API UAkUGCRpgCreatorSubsystem : public UEditorSubsystem
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool NewExample(FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    void OpenPanel();
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool ApplyDocumentJson(const FString& Json,FString& Error);
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    FString ExportDocumentJson() const;
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SaveProject(const FString& Path,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool LoadProject(const FString& Path,FString& Error);
    // ---- Distribution: ship the edited map as one verifiable .rpkg file ----
    /** Identity of the map being edited; the ID is created once and then kept so re-exports stay one map. */
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    FString GetPackageId() const;
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    FString GetPackageTitle() const;
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    FString GetPackageAuthor() const;
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    int32 GetPackageVersion() const;
    /** Author-supplied identity. Version must never move backwards for a published map. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetPackageIdentity(const FString& Title,const FString& Author,int32 Version,FString& Error);
    /** Serialized .rpkg content of the edited map, without touching the disk; empty when the map is invalid. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    FString ExportPackageJson();
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SavePackage(const FString& Path,FString& OutPath,FString& Error);
    /** Installs the edited map into Saved/Rpg/Packs so this machine can play it. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool InstallPackage(FString& OutPath,FString& Error);
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    TArray<FAkUGCRpgPackEntry> ListInstalledPackages();
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    FString DescribeInstalledPackages();
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool UninstallPackage(const FString& PackageId,FString& Error);
    /** Saves and loads the map identity next to the project path, so a map keeps its ID between sessions. */
    static FString IdentityPath(const FString& ProjectPath);
    /** Fills defaults from the document; never overwrites an identity the author already set. */
    void EnsurePackageIdentity();
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool Undo();
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool Redo();
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    bool HasProject() const {return bOpen;}
    UFUNCTION(BlueprintPure,Category="UGC|RPG Creator")
    int64 GetRevision() const {return Revision;}
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    FString TestExampleMechanisms() const;
    /** Trigger debugger: runs the example scenario in an isolated traced runtime and returns the steps.
     * Never touches the edited document, the undo stack or PIE; Summary receives the same counts as
     * TestExampleMechanisms so the panel can show both the trace and the outcome.
     */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool DebugExampleRun(TArray<FAkUGCRpgDebugStep>& OutTrace,FString& Summary,FString& Error) const;
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool AddElement(EAkUGCRpgAuthorElement Kind,FName& OutId,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool DuplicateElement(EAkUGCRpgAuthorElement Kind,FName Id,FName& OutId,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool DeleteElement(EAkUGCRpgAuthorElement Kind,FName Id,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool RenameIdentifier(FName Id,FName NewId,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool MoveTrigger(FName Id,int32 Offset,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetTriggerEvent(FName Id,EAkUGCRpgEventType Event,FName Key,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool AddCondition(FName TriggerId,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool DeleteCondition(FName TriggerId,int32 Index,FString& Error);
    /** Appends a trigger-local variable with a globally unique id; locals only exist while that trigger runs. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool AddLocalVariable(FName TriggerId,FName& OutId,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool AddAction(FName TriggerId,EAkUGCRpgActionType Type,FString& Error);
    /** Inserts before Index (Num appends). If/Repeat/ForEach also insert their End, keeping blocks balanced. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool InsertAction(FName TriggerId,int32 Index,EAkUGCRpgActionType Type,FString& Error);
    /** Deleting a block opener unwraps it: its Else/End markers go, its body actions stay. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool DeleteAction(FName TriggerId,int32 Index,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool MoveAction(FName TriggerId,int32 Index,int32 Offset,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetActionType(FName TriggerId,int32 Index,EAkUGCRpgActionType Type,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetEntityLocation(FName Id,const FVector& Location,FString& Error);
    /** Adds a lobby slot (war3 player slot): next colour, next team, first slot human and the rest computer. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool AddPlayer(FName& OutId,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetPlayerTeam(FName Id,int32 Team,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetPlayerControl(FName Id,EAkUGCRpgPlayerControl Control,FString& Error);
    /** Adds a sound cue (war3 PlaySound) whose asset path the author then points at a content asset. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool AddSound(FName& OutId,FString& Error);
    /** Sets the content asset path of a sound cue; empty is rejected so a cue always resolves to something. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetSoundAsset(FName Id,const FString& AssetPath,FString& Error);
    /** Adds one authored HUD element (war3 custom UI), anchored bottom-left with the default rect. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool AddUiElement(FName& OutId,FString& Error);
    /** Sets the caption/body text; {variable} placeholders must name an existing variable and are checked on apply. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetUiText(FName Id,const FString& Text,FString& Error);
    /** Binds a bar element to a scalar variable and its full-bar value; clears both when the variable is None. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetUiValueVariable(FName Id,FName Variable,double MaxValue,FString& Error);
    /** Sides one unit instance with a player slot; None returns it to its definition faction. */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetEntityOwner(FName EntityId,FName Owner,FString& Error);
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool SetRegionBounds(FName Id,const FVector& Center,const FVector& Extent,FString& Error);
    /** Creates a unit instance or a region already positioned at WorldLocation, snapped to the 50cm map grid.
     * TemplateId selects the unit definition for an entity and is ignored for a region. Create and position are
     * one undo step, because a drop is one author action, not two.
     */
    UFUNCTION(BlueprintCallable,Category="UGC|RPG Creator")
    bool PlaceElement(EAkUGCRpgAuthorElement Kind,FName TemplateId,const FVector& WorldLocation,FName& OutId,FString& Error);
    bool ApplyDocument(const FAkUGCRpgDocument& Candidate,FString& Error);
    const FAkUGCRpgDocument& GetDocument() const {return Document;}
    bool CanUndo() const {return !UndoHistory.IsEmpty();}
    bool CanRedo() const {return !RedoHistory.IsEmpty();}
    static FString DefaultPath();
private:
    FAkUGCRpgDocument Document;
    TArray<FAkUGCRpgDocument> UndoHistory,RedoHistory;
    int64 Revision=0;
    bool bOpen=false;
    /** Distribution identity of the edited map; PackageId survives saves through IdentityPath. */
    FAkUGCRpgPackageManifest PackIdentity;
    FString ProjectPath;
    bool LoadIdentity(const FString& Path);
    bool SaveIdentity(const FString& Path);
    bool BuildPackage(FAkUGCRpgPackage& OutPackage,FString& Error);
};
