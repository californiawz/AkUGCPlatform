#pragma once
#include "Widgets/SCompoundWidget.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgCreatorSubsystem.h"
class UAkUGCRpgCreatorSubsystem;
class SVerticalBox;
class SMultiLineEditableTextBox;
class SAkUGCRpgCreatorPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SAkUGCRpgCreatorPanel){}
    SLATE_END_ARGS()
    void Construct(const FArguments&,UAkUGCRpgCreatorSubsystem*);
    virtual void Tick(const FGeometry&,double,float) override;
private:
    void Refresh();
    void Commit(const FAkUGCRpgDocument&);
    void BuildUnits();
    void BuildWorld();
    void BuildTriggers();
    void BuildQuests();
    void BuildTerrain();
    void BuildHeightmap();
    void BuildDialogs();
    /** Sound cues a PlaySound action can name; the panel only stores paths, the runtime resolves them. */
    void BuildSounds();
    /** Trigger debugger section: trace list from an isolated traced run, plus the step cursor and watch list. */
    void BuildDebug();
    /** Authored HUD layout: anchor/offset/size per element plus the bar binding, previewed live in PIE. */
    void BuildUi();
    /** Distribution section: map identity, the exported .rpkg and the packages installed on this machine. */
    void BuildPack();
    /** Applies the panel's identity fields, keeping the author in the loop when validation refuses. */
    void ApplyPackIdentity();
    void RunDebugTrace();
    void Mutate(TFunction<void(FAkUGCRpgDocument&)> Edit);
    TSharedRef<SWidget> Choice(const FString& Label,const TArray<FString>& Options,TFunction<void(int32)> Select);
    TSharedRef<SWidget> Reference(FName Value,const TArray<FName>& Ids,TFunction<void(FName)> Select);
    TSharedRef<SWidget> TextField(const FString& Label,const FString& Value,TFunction<void(FString)> Select);
    TSharedRef<SWidget> NumberField(const FString& Label,double Value,double Minimum,double Maximum,TFunction<void(double)> Select);
    /** Entity choice; when the event has a triggering unit, None is offered as "触发单位". */
    TSharedRef<SWidget> UnitReference(FName Value,bool bTriggering,TFunction<void(FName)> Select);
    TSharedRef<SWidget> OperandEditor(const FAkUGCRpgOperand& Operand,bool bTriggering,TFunction<void(const FAkUGCRpgOperand&)> Set);
    /** Edits the full form, where a plain literal or plain variable is Left with Operator None. */
    TSharedRef<SWidget> ExpressionEditor(const FString& Label,const FAkUGCRpgExpression& Full,bool bTriggering,TFunction<void(const FAkUGCRpgExpression&)> Set);
    /** Left side, comparison and right side; Edit applies a change to the stored condition. */
    TSharedRef<SWidget> ConditionEditor(const FAkUGCRpgCondition& Condition,bool bTriggering,TFunction<void(TFunction<void(FAkUGCRpgCondition&)>)> Edit);
    TSharedRef<SWidget> ElementTools(EAkUGCRpgAuthorElement Kind,FName Id);
    TSharedRef<SWidget> Identity(EAkUGCRpgAuthorElement Kind,FName Id);
    TSharedRef<SWidget> AddButton(EAkUGCRpgAuthorElement Kind,const FString& Label);
    TArray<FName> EventReferences(EAkUGCRpgEventType Type) const;
    void SetEvent(FName Id,EAkUGCRpgEventType Type);
    TWeakObjectPtr<UAkUGCRpgCreatorSubsystem> Subsystem;
    TSharedPtr<SVerticalBox> UnitsBox,WorldBox,TriggersBox,QuestBox,TerrainBox,HeightmapBox,DialogSection;
    TSharedPtr<SVerticalBox> DebugBox,DebugStepList,DebugWatchList;
    TSharedPtr<SVerticalBox> UiBox;
    TSharedPtr<SVerticalBox> PackBox;
    /** Identity fields are cached on the panel so a rebuild never erases what the author typed. */
    FString PackTitle,PackAuthor;
    int32 PackVersion=1;
    FString PackStatus;
    /** Newest traced run, in execution order; the cursor selects which step the panel explains. */
    TArray<FAkUGCRpgDebugStep> DebugSteps;
    int32 DebugCursor=-1;
    FString DebugStatus;
    // Height brush settings live on the panel so the buttons keep their values between rebuilds.
    double BrushCenterX=0.0,BrushCenterY=0.0,BrushRadius=600.0,BrushStrength=120.0;
    int32 BrushSurface=0;
    /** Peak weight of one texture-brush stroke (0..255), like a war3 ground-texture opacity slider. */
    int32 BrushOpacity=200;
    TSharedPtr<class SWidgetSwitcher> SectionSwitcher;
    TSet<FName> ExpandedElements;
    TSet<FName> CollapsedTriggers;
    TSharedPtr<SMultiLineEditableTextBox> JsonBox;
    int64 Revision=-1;
    FString Status;
};
