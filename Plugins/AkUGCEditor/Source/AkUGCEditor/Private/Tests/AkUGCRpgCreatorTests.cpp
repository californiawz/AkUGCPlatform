#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "Rpg/AkUGCRpgCreatorSubsystem.h"
#include "HAL/FileManager.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Widgets/SAkUGCRpgMapCanvas.h"
#include "Widgets/SAkUGCRpgMapPalette.h"
#include "InputCoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgCreatorWorkflowTest,"AkUGC.Editor.RpgCreator.AuthorSaveReloadMechanisms",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgCreatorWorkflowTest::RunTest(const FString& Parameters)
{
    auto* Creator=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator subsystem"),Creator)){return false;}
    FString Error;
    if(!Creator->NewExample(Error)){AddError(Error);return false;}
    auto Draft=Creator->GetDocument();
    for(auto& T:Draft.Triggers)
    {
        for(auto& C:T.Conditions){if(C.Variable==TEXT("kills")){C.Value=2;}}
        for(auto& A:T.Actions){if(A.Type==EAkUGCRpgActionType::AddVariable&&A.Key==TEXT("gold")){A.Amount=250;}}
    }
    TestTrue(TEXT("Apply authored mechanics"),Creator->ApplyDocument(Draft,Error));
    TestTrue(TEXT("Undo"),Creator->Undo());TestTrue(TEXT("Redo"),Creator->Redo());
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/EditedRpg.json");
    TestTrue(TEXT("Save"),Creator->SaveProject(File,Error));
    TestTrue(TEXT("Reset"),Creator->NewExample(Error));
    TestTrue(TEXT("Reload"),Creator->LoadProject(File,Error));
    FAkUGCRpgRuntime Runtime;
    TestTrue(TEXT("Load shared runtime"),Runtime.Load(Creator->GetDocument(),&Error));
    TestTrue(TEXT("Start"),Runtime.Start(&Error));
    Runtime.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error);
    Runtime.Damage(TEXT("hero"),TEXT("wolf_1"),90,&Error);
    Runtime.Damage(TEXT("hero"),TEXT("wolf_2"),90,&Error);
    Runtime.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&Error);
    const auto S=Runtime.GetSnapshot();
    TestEqual(TEXT("Edited target completes after two kills"),S.Variables.FindRef(TEXT("quest_state")),3);
    TestEqual(TEXT("Edited reward persisted"),S.Variables.FindRef(TEXT("gold")),250);
    TestEqual(TEXT("Item awarded once"),S.Inventory.FindRef(TEXT("token")),1);
    const FString Before=Creator->ExportDocumentJson();
    TestFalse(TEXT("Invalid author document rejected"),Creator->ApplyDocumentJson(TEXT("{\"schemaVersion\":1,\"unknown\":5}"),Error));
    TestEqual(TEXT("Failed edits preserve document"),Creator->ExportDocumentJson(),Before);
    Creator->NewExample(Error);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorStructureTest,"AkUGC.Editor.RpgCreator.VisualStructureAndReferences",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorStructureTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Id,Copy;C->NewExample(E);
    const FString Before=C->ExportDocumentJson();const int64 Revision=C->GetRevision();
    TestFalse(TEXT("Referenced unit cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Unit,TEXT("gnoll"),E));
    TestEqual(TEXT("Failed deletion preserves revision"),C->GetRevision(),Revision);
    TestEqual(TEXT("Failed deletion preserves data"),C->ExportDocumentJson(),Before);
    TestTrue(TEXT("Rename unit"),C->RenameIdentifier(TEXT("gnoll"),TEXT("enemy_type"),E));
    TestEqual(TEXT("Rename updates instance references"),C->GetDocument().Entities[2].UnitId,FName(TEXT("enemy_type")));
    TestEqual(TEXT("Rename updates death event references"),C->GetDocument().Triggers[1].EventKey,FName(TEXT("enemy_type")));
    TestTrue(TEXT("Rename variable"),C->RenameIdentifier(TEXT("kills"),TEXT("progress"),E));
    TestEqual(TEXT("Rename updates action reference"),C->GetDocument().Triggers[1].Actions[0].Key,FName(TEXT("progress")));
    TestEqual(TEXT("Rename updates condition reference"),C->GetDocument().Triggers[2].Conditions[1].Variable,FName(TEXT("progress")));
    TestFalse(TEXT("Existing identifier rejected"),C->RenameIdentifier(TEXT("progress"),TEXT("gold"),E));
    for(const auto Kind:{EAkUGCRpgAuthorElement::Unit,EAkUGCRpgAuthorElement::Item,EAkUGCRpgAuthorElement::Entity,EAkUGCRpgAuthorElement::Region,EAkUGCRpgAuthorElement::Variable,EAkUGCRpgAuthorElement::Trigger})
    {
        TestTrue(TEXT("Add element"),C->AddElement(Kind,Id,E));
        TestTrue(TEXT("Duplicate element"),C->DuplicateElement(Kind,Id,Copy,E));
        TestTrue(TEXT("Copies have unique IDs"),Id!=Copy);
        TestTrue(TEXT("Delete unused copy"),C->DeleteElement(Kind,Copy,E));
        TestTrue(TEXT("Delete unused element"),C->DeleteElement(Kind,Id,E));
    }
    TestTrue(TEXT("Add trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Id,E));
    TestTrue(TEXT("Set region event"),C->SetTriggerEvent(Id,EAkUGCRpgEventType::RegionEnter,TEXT("forest"),E));
    TestFalse(TEXT("Wrong-kind event reference rejected"),C->SetTriggerEvent(Id,EAkUGCRpgEventType::UnitKilled,TEXT("forest"),E));
    TestTrue(TEXT("Add condition"),C->AddCondition(Id,E));
    TestTrue(TEXT("Add variable action"),C->AddAction(Id,EAkUGCRpgActionType::AddVariable,E));
    TestTrue(TEXT("Add message action"),C->AddAction(Id,EAkUGCRpgActionType::Message,E));
    TestTrue(TEXT("Reorder actions"),C->MoveAction(Id,1,-1,E));
    TestTrue(TEXT("Switch action type with valid default reference"),C->SetActionType(Id,0,EAkUGCRpgActionType::GiveItem,E));
    const auto* T=C->GetDocument().Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    TestTrue(TEXT("Type switch removes stale text and gives item key"),T&&T->Actions[0].Text.IsEmpty()&&T->Actions[0].Key==TEXT("token"));
    TestTrue(TEXT("Move trigger"),C->MoveTrigger(Id,-1,E));
    TestTrue(TEXT("Delete condition"),C->DeleteCondition(Id,0,E));
    TestTrue(TEXT("Delete action"),C->DeleteAction(Id,1,E));
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/Structure.json");
    TestTrue(TEXT("Save structure"),C->SaveProject(File,E));TestTrue(TEXT("Load structure"),C->LoadProject(File,E));
    TestTrue(TEXT("Shared codec validates author output"),FAkUGCRpgDocumentCodec::Validate(C->GetDocument(),&E));
    TestTrue(TEXT("Undo author structure"),C->Undo());TestTrue(TEXT("Redo author structure"),C->Redo());
    TestFalse(TEXT("Unknown author element kind rejected"),C->AddElement(static_cast<EAkUGCRpgAuthorElement>(255),Copy,E));
    TestFalse(TEXT("Invalid action index rejected"),C->DeleteAction(Id,-1,E));
    TestFalse(TEXT("Unknown action type rejected"),C->SetActionType(Id,0,static_cast<EAkUGCRpgActionType>(255),E));
    TestTrue(TEXT("Move entity by author map command"),C->SetEntityLocation(TEXT("hero"),FVector(150,200,0),E));
    TestEqual(TEXT("Document stores author position"),C->GetDocument().Entities[0].Location,FVector(150,200,0));
    TestTrue(TEXT("Undo map move"),C->Undo());
    TestEqual(TEXT("Undo restores original position"),C->GetDocument().Entities[0].Location,FVector::ZeroVector);
    TestTrue(TEXT("Resize author region"),C->SetRegionBounds(TEXT("forest"),FVector(1000,0,0),FVector(700,500,300),E));
    TestFalse(TEXT("Invalid region extent rejected"),C->SetRegionBounds(TEXT("forest"),FVector::ZeroVector,FVector(-1,50,50),E));
    TestEqual(TEXT("Rejected region leaves valid extent"),C->GetDocument().Regions[0].Extent,FVector(700,500,300));
    TestTrue(TEXT("Select timer event"),C->SetTriggerEvent(Id,EAkUGCRpgEventType::Timer,NAME_None,E));
    auto TimerDraft=C->GetDocument();
    auto* Timer=TimerDraft.Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    if(Timer){Timer->TimerPeriodSeconds=2.5;Timer->bTimerRepeating=true;}
    TestTrue(TEXT("Apply timer author values"),C->ApplyDocument(TimerDraft,E));
    TestTrue(TEXT("Save timer author values"),C->SaveProject(File,E));TestTrue(TEXT("Reload timer author values"),C->LoadProject(File,E));
    const auto* TimerRead=C->GetDocument().Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    TestTrue(TEXT("Timer fields persisted"),TimerRead&&TimerRead->TimerPeriodSeconds==2.5&&TimerRead->bTimerRepeating);
    TestTrue(TEXT("Switch event clears stale timer fields"),C->SetTriggerEvent(Id,EAkUGCRpgEventType::GameStart,NAME_None,E));
    TimerRead=C->GetDocument().Triggers.FindByPredicate([Id](const auto& V){return V.Id==Id;});
    TestTrue(TEXT("Non timer fields restored to defaults"),TimerRead&&TimerRead->TimerPeriodSeconds==1.0&&!TimerRead->bTimerRepeating);
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgMapInputTest,"AkUGC.Editor.RpgCreator.MapCanvasDragTransactions",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgMapInputTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!C){return false;}FString E;C->NewExample(E);
    const auto Canvas=SNew(SAkUGCRpgMapCanvas,C);
    const FGeometry G=FGeometry::MakeRoot(FVector2D(720,380),FSlateLayoutTransform());
    TSet<FKey> Pressed;Pressed.Add(EKeys::LeftMouseButton);
    const FVector2D Start(296,190),End(312,174); // hero (0,0) -> snapped (100,100)
    FPointerEvent Down(0,Start,Start,Pressed,EKeys::LeftMouseButton,0,FModifierKeysState());
    FPointerEvent Move(0,End,Start,Pressed,EKeys::Invalid,0,FModifierKeysState());
    FPointerEvent Up(0,End,End,TSet<FKey>(),EKeys::LeftMouseButton,0,FModifierKeysState());
    TestTrue(TEXT("Canvas captures a unit"),Canvas->OnMouseButtonDown(G,Down).IsEventHandled());
    Canvas->OnMouseMove(G,Move);
    TestFalse(TEXT("Drag preview does not write history"),C->CanUndo());
    Canvas->OnMouseButtonUp(G,Up);
    TestEqual(TEXT("Mouse release commits snapped position"),C->GetDocument().Entities[0].Location,FVector(100,100,0));
    TestTrue(TEXT("Undo one drag"),C->Undo());TestFalse(TEXT("One drag is one history entry"),C->CanUndo());
    TestEqual(TEXT("Undo original position"),C->GetDocument().Entities[0].Location,FVector::ZeroVector);
    Canvas->OnMouseButtonDown(G,Down);Canvas->OnMouseMove(G,Move);
    Canvas->OnMouseCaptureLost(FCaptureLostEvent());
    TestEqual(TEXT("Lost capture discards drag preview"),C->GetDocument().Entities[0].Location,FVector::ZeroVector);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorExpressionTest,"AkUGC.Editor.RpgCreator.ExpressionsAndUnitActions",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorExpressionTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Id;C->NewExample(E);
    // count_kill (UnitKilled) has a triggering unit; a GameStart trigger does not.
    TestTrue(TEXT("Add kill action on death event"),C->AddAction(TEXT("count_kill"),EAkUGCRpgActionType::ReviveUnit,E));
    TestTrue(TEXT("Death event defaults to triggering unit"),C->GetDocument().Triggers[1].Actions.Last().Key.IsNone());
    TestTrue(TEXT("Add start trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Id,E));
    TestTrue(TEXT("Add damage on GameStart"),C->AddAction(Id,EAkUGCRpgActionType::DamageUnit,E));
    const auto* Start=C->GetDocument().Triggers.FindByPredicate([Id](const auto& T){return T.Id==Id;});
    TestTrue(TEXT("GameStart defaults to a concrete entity"),Start&&Start->Actions.Last().Key==TEXT("hero")&&Start->Actions.Last().Amount==50);
    TestTrue(TEXT("Add trigger toggle"),C->AddAction(Id,EAkUGCRpgActionType::DisableTrigger,E));
    for(const auto Type:{EAkUGCRpgActionType::HealUnit,EAkUGCRpgActionType::KillUnit,EAkUGCRpgActionType::RemoveItem,EAkUGCRpgActionType::EnableTrigger})
    {TestTrue(TEXT("Switch to new action type with valid defaults"),C->SetActionType(Id,0,Type,E));}

    auto Draft=C->GetDocument();
    auto& Reward=Draft.Triggers[3].Actions[1];
    Reward.Amount=0;Reward.AmountExpression.Left.Type=EAkUGCRpgOperandType::Variable;Reward.AmountExpression.Left.Key=TEXT("kills");
    Reward.AmountExpression.Operator=EAkUGCRpgArithmetic::Multiply;Reward.AmountExpression.Right.Value=40;
    Draft.Triggers[3].Actions[3].Text=TEXT("击杀 {kills} 次，金币 {gold}");
    TestTrue(TEXT("Apply expression reward"),C->ApplyDocument(Draft,E));
    TestTrue(TEXT("Rename variable"),C->RenameIdentifier(TEXT("kills"),TEXT("slain"),E));
    const auto& Renamed=C->GetDocument().Triggers[3].Actions;
    TestEqual(TEXT("Rename updates expression operand"),Renamed[1].AmountExpression.Left.Key,FName(TEXT("slain")));
    TestEqual(TEXT("Rename updates message placeholder only"),Renamed[3].Text,FString(TEXT("击杀 {slain} 次，金币 {gold}")));
    TestFalse(TEXT("Referenced variable cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Variable,TEXT("slain"),E));
    TestTrue(TEXT("Rename toggled trigger"),C->RenameIdentifier(TEXT("accept_quest"),TEXT("take_quest"),E));
    Start=C->GetDocument().Triggers.FindByPredicate([Id](const auto& T){return T.Id==Id;});
    TestTrue(TEXT("Rename updates trigger toggle reference"),Start&&Start->Actions.Last().Key==TEXT("take_quest"));
    TestFalse(TEXT("Toggled trigger cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Trigger,TEXT("take_quest"),E));
    TestTrue(TEXT("Remove helper trigger"),C->DeleteElement(EAkUGCRpgAuthorElement::Trigger,Id,E));

    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/Expressions.json");
    TestTrue(TEXT("Save"),C->SaveProject(File,E));TestTrue(TEXT("Reload"),C->LoadProject(File,E));
    FAkUGCRpgRuntime R;
    TestTrue(TEXT("Runtime loads authored expressions"),R.Load(C->GetDocument(),&E)&&R.Start(&E));
    R.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&E);
    for(const TCHAR* Wolf:{TEXT("wolf_1"),TEXT("wolf_2"),TEXT("wolf_3")}){R.Damage(TEXT("hero"),Wolf,90,&E);}
    R.Dispatch(EAkUGCRpgEventType::Interact,TEXT("quest_giver"),TEXT("hero"),&E);
    const auto S=R.GetSnapshot();
    TestEqual(TEXT("Reward scales with authored expression"),S.Variables.FindRef(TEXT("gold")),120);
    TestEqual(TEXT("Interpolated reward message"),S.Messages.Last(),FString(TEXT("击杀 3 次，金币 120")));
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorControlFlowTest,"AkUGC.Editor.RpgCreator.ControlFlowBlocks",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorControlFlowTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Id;C->NewExample(E);
    const auto Actions=[C,&Id](){return C->GetDocument().Triggers.FindByPredicate([&Id](const auto& T){return T.Id==Id;})->Actions;};
    TestTrue(TEXT("Add trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Id,E));
    TestTrue(TEXT("Add If pairs End"),C->AddAction(Id,EAkUGCRpgActionType::If,E));
    TestTrue(TEXT("If + End"),Actions().Num()==2&&Actions()[1].Type==EAkUGCRpgActionType::End);
    TestTrue(TEXT("Insert Else into If"),C->InsertAction(Id,1,EAkUGCRpgActionType::Else,E));
    TestTrue(TEXT("Insert unit loop into then-branch"),C->InsertAction(Id,1,EAkUGCRpgActionType::ForEachUnitOfType,E));
    TestTrue(TEXT("Picked unit action in GameStart loop body"),C->InsertAction(Id,2,EAkUGCRpgActionType::KillUnit,E));
    TestTrue(TEXT("Loop body defaults to a concrete entity on GameStart"),Actions()[2].Key==TEXT("hero"));
    TestTrue(TEXT("Clear key to the picked unit"),[&](){auto D=C->GetDocument();for(auto& T:D.Triggers){if(T.Id==Id){T.Actions[2].Key=NAME_None;}}return C->ApplyDocument(D,E);}());
    TestFalse(TEXT("Stray End rejected"),C->InsertAction(Id,0,EAkUGCRpgActionType::End,E));
    TestTrue(TEXT("Add Repeat"),C->AddAction(Id,EAkUGCRpgActionType::Repeat,E));
    TestTrue(TEXT("Add RunTrigger"),C->InsertAction(Id,Actions().Num()-1,EAkUGCRpgActionType::RunTrigger,E));
    TestEqual(TEXT("RunTrigger checks conditions by default"),Actions()[Actions().Num()-2].Amount,1);
    TestTrue(TEXT("Rename variable used by If condition"),C->RenameIdentifier(TEXT("quest_state"),TEXT("stage"),E));
    TestEqual(TEXT("If condition renamed"),Actions()[0].Condition.Variable,FName(TEXT("stage")));
    // [If, ForEach, Kill, End, Else, End, Repeat, RunTrigger, End]
    TestEqual(TEXT("Structure"),Actions().Num(),9);
    TestTrue(TEXT("Delete If unwraps"),C->DeleteAction(Id,0,E));
    TestTrue(TEXT("Else/End removed, body kept"),Actions().Num()==6&&Actions()[0].Type==EAkUGCRpgActionType::ForEachUnitOfType&&Actions()[3].Type==EAkUGCRpgActionType::Repeat);
    TestFalse(TEXT("Unwrap rejected while the body uses the picked unit"),C->DeleteAction(Id,0,E));
    TestEqual(TEXT("Rejected unwrap keeps structure"),Actions().Num(),6);
    TestTrue(TEXT("Function event selectable"),C->SetTriggerEvent(Id,EAkUGCRpgEventType::Function,NAME_None,E));
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/ControlFlow.json");
    TestTrue(TEXT("Save"),C->SaveProject(File,E));TestTrue(TEXT("Reload"),C->LoadProject(File,E));
    TestTrue(TEXT("Reloaded structure validates"),FAkUGCRpgDocumentCodec::Validate(C->GetDocument(),&E));
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorUnitOrderTest,"AkUGC.Editor.RpgCreator.UnitOrders",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorUnitOrderTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Id;C->NewExample(E);
    const auto Actions=[C,&Id](){return C->GetDocument().Triggers.FindByPredicate([&Id](const auto& T){return T.Id==Id;})->Actions;};
    TestTrue(TEXT("Add trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Id,E));
    TestTrue(TEXT("Add CreateUnit"),C->AddAction(Id,EAkUGCRpgActionType::CreateUnit,E));
    TestTrue(TEXT("CreateUnit defaults"),Actions()[0].Key==TEXT("hero_unit")&&Actions()[0].Target==TEXT("forest")&&Actions()[0].Amount==1);
    TestTrue(TEXT("Add OrderAttack"),C->AddAction(Id,EAkUGCRpgActionType::OrderAttack,E));
    TestTrue(TEXT("Attack defaults to a hostile victim"),Actions()[1].Key==TEXT("hero")&&Actions()[1].Target==TEXT("wolf_1"));
    TestTrue(TEXT("Add OrderMove"),C->AddAction(Id,EAkUGCRpgActionType::OrderMove,E));
    TestTrue(TEXT("Add OrderStop"),C->AddAction(Id,EAkUGCRpgActionType::OrderStop,E));
    TestTrue(TEXT("Rename region"),C->RenameIdentifier(TEXT("forest"),TEXT("woods"),E));
    TestTrue(TEXT("Rename updates action targets"),Actions()[0].Target==TEXT("woods")&&Actions()[2].Target==TEXT("woods"));
    TestFalse(TEXT("Targeted region cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Region,TEXT("woods"),E));
    auto D=C->GetDocument();D.Units[2].AcquireRange=650;D.Units[2].MoveSpeed=220;
    TestTrue(TEXT("Apply AI fields"),C->ApplyDocument(D,E));
    TestTrue(TEXT("AI fields exported"),C->ExportDocumentJson().Contains(TEXT("acquireRange")));
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/UnitOrders.json");
    TestTrue(TEXT("Save"),C->SaveProject(File,E));TestTrue(TEXT("Reload"),C->LoadProject(File,E));
    TestEqual(TEXT("AI fields persisted"),C->GetDocument().Units[2].AcquireRange,650.0);
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorAbilityTest,"AkUGC.Editor.RpgCreator.AbilitiesAndBuffs",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorAbilityTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Ability,Buff,Copy,Id;C->NewExample(E);
    TestFalse(TEXT("CastAbility needs an ability first"),C->AddAction(TEXT("accept_quest"),EAkUGCRpgActionType::CastAbility,E));
    TestTrue(TEXT("Add buff"),C->AddElement(EAkUGCRpgAuthorElement::Buff,Buff,E));
    TestTrue(TEXT("Add ability"),C->AddElement(EAkUGCRpgAuthorElement::Ability,Ability,E));
    TestTrue(TEXT("Duplicate ability"),C->DuplicateElement(EAkUGCRpgAuthorElement::Ability,Ability,Copy,E));
    TestTrue(TEXT("Delete unused copy"),C->DeleteElement(EAkUGCRpgAuthorElement::Ability,Copy,E));
    auto D=C->GetDocument();
    D.Abilities[0].Buff=Buff;D.Units[0].Abilities={Ability};D.Units[0].MaxMana=80;
    TestTrue(TEXT("Wire ability to buff and hero"),C->ApplyDocument(D,E));
    TestTrue(TEXT("Add AbilityCast trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Id,E));
    TestTrue(TEXT("AbilityCast event"),C->SetTriggerEvent(Id,EAkUGCRpgEventType::AbilityCast,Ability,E));
    TestTrue(TEXT("Caster is the current unit"),C->AddAction(Id,EAkUGCRpgActionType::ApplyBuff,E));
    TestTrue(TEXT("Cast action"),C->AddAction(Id,EAkUGCRpgActionType::CastAbility,E));
    TestTrue(TEXT("Rename buff"),C->RenameIdentifier(Buff,TEXT("chill"),E));
    TestTrue(TEXT("Rename ability"),C->RenameIdentifier(Ability,TEXT("frost"),E));
    const auto& R=C->GetDocument();
    const auto* T=R.Triggers.FindByPredicate([&Id](const auto& V){return V.Id==Id;});
    TestTrue(TEXT("Renames reach ability buff, unit list, event key and action targets"),R.Abilities[0].Buff==TEXT("chill")&&R.Units[0].Abilities[0]==TEXT("frost")
        &&T&&T->EventKey==TEXT("frost")&&T->Actions[0].Target==TEXT("chill")&&T->Actions[1].Target==TEXT("frost"));
    TestFalse(TEXT("Referenced buff cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Buff,TEXT("chill"),E));
    TestFalse(TEXT("Owned ability cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Ability,TEXT("frost"),E));
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/Abilities.json");
    TestTrue(TEXT("Save"),C->SaveProject(File,E));TestTrue(TEXT("Reload"),C->LoadProject(File,E));
    TestTrue(TEXT("Abilities persisted"),C->GetDocument().Abilities.Num()==1&&C->GetDocument().Buffs.Num()==1&&C->GetDocument().Units[0].MaxMana==80.0);
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorItemTest,"AkUGC.Editor.RpgCreator.ItemsAndDrops",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorItemTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Sword,Ability,Id;C->NewExample(E);
    TestFalse(TEXT("Unit item actions need a carried item"),C->AddAction(TEXT("accept_quest"),EAkUGCRpgActionType::GiveUnitItem,E));
    TestTrue(TEXT("Add item"),C->AddElement(EAkUGCRpgAuthorElement::Item,Sword,E));
    TestTrue(TEXT("Add ability"),C->AddElement(EAkUGCRpgAuthorElement::Ability,Ability,E));
    auto D=C->GetDocument();
    auto* Item=D.Items.FindByPredicate([&Sword](const auto& I){return I.Id==Sword;});
    Item->Kind=EAkUGCRpgItemKind::Equipment;Item->AttackBonus=15;Item->UseAbility=Ability;
    D.Units[0].InventorySlots=6;
    FAkUGCRpgDropDefinition Drop;Drop.Item=Sword;Drop.Chance=0.25;D.Units[2].Drops={Drop};
    TestTrue(TEXT("Wire equipment, slots and drops"),C->ApplyDocument(D,E));
    TestTrue(TEXT("Stash GiveItem still defaults to the stash item"),C->AddAction(TEXT("accept_quest"),EAkUGCRpgActionType::GiveItem,E)
        &&C->GetDocument().Triggers[0].Actions.Last().Key==TEXT("token"));
    TestTrue(TEXT("Pickup trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Id,E));
    TestTrue(TEXT("ItemPickedUp event"),C->SetTriggerEvent(Id,EAkUGCRpgEventType::ItemPickedUp,Sword,E));
    TestTrue(TEXT("Give carried item to the picker"),C->AddAction(Id,EAkUGCRpgActionType::GiveUnitItem,E));
    TestTrue(TEXT("Place ground item"),C->AddAction(Id,EAkUGCRpgActionType::CreateGroundItem,E));
    auto Placed=C->GetDocument();
    for(auto& V:Placed.Triggers){if(V.Id==Id){V.Actions[1].Key=Sword;}}
    TestTrue(TEXT("Ground item references the equipment"),C->ApplyDocument(Placed,E));
    TestTrue(TEXT("Rename item"),C->RenameIdentifier(Sword,TEXT("blade"),E));
    TestTrue(TEXT("Rename ability"),C->RenameIdentifier(Ability,TEXT("slash"),E));
    const auto R=C->GetDocument();
    const auto* T=R.Triggers.FindByPredicate([&Id](const auto& V){return V.Id==Id;});
    const auto* Renamed=R.Items.FindByPredicate([](const auto& I){return I.Id==TEXT("blade");});
    TestTrue(TEXT("Renames reach drops, use ability, event key and action targets"),Renamed&&Renamed->UseAbility==TEXT("slash")&&R.Units[2].Drops[0].Item==TEXT("blade")
        &&T&&T->EventKey==TEXT("blade")&&T->Actions[0].Target==TEXT("blade")&&T->Actions[1].Key==TEXT("blade"));
    TestFalse(TEXT("Dropped item cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Item,TEXT("blade"),E));
    TestFalse(TEXT("Item use ability cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Ability,TEXT("slash"),E));
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/Items.json");
    TestTrue(TEXT("Save"),C->SaveProject(File,E));TestTrue(TEXT("Reload"),C->LoadProject(File,E));
    TestTrue(TEXT("Item fields persisted"),C->GetDocument().Units[0].InventorySlots==6&&C->GetDocument().Units[2].Drops.Num()==1);
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorDialogTest,"AkUGC.Editor.RpgCreator.DialogsAndButtons",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorDialogTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName DialogId,ButtonId,TriggerId,Copy;C->NewExample(E);
    const auto Dialog=[C,&DialogId](){return C->GetDocument().Dialogs.FindByPredicate([&DialogId](const auto& D){return D.Id==DialogId;});};
    const auto Action=[C,&TriggerId](){return C->GetDocument().Triggers.FindByPredicate([&TriggerId](const auto& T){return T.Id==TriggerId;})->Actions[0];};
    const auto Trigger=[C,&TriggerId](){return *C->GetDocument().Triggers.FindByPredicate([&TriggerId](const auto& T){return T.Id==TriggerId;});};
    TestTrue(TEXT("Add dialog"),C->AddElement(EAkUGCRpgAuthorElement::Dialog,DialogId,E));
    TestTrue(TEXT("Creation seeds one enabled button"),Dialog()&&Dialog()->Buttons.Num()==1&&Dialog()->Buttons[0].bEnabled);
    ButtonId=Dialog()->Buttons[0].Id;
    TestTrue(TEXT("Add trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,TriggerId,E));
    TestTrue(TEXT("DialogButtonClicked runs on the authored button"),C->SetTriggerEvent(TriggerId,EAkUGCRpgEventType::DialogButtonClicked,ButtonId,E));
    TestTrue(TEXT("Add ShowDialog"),C->AddAction(TriggerId,EAkUGCRpgActionType::ShowDialog,E));
    TestEqual(TEXT("ShowDialog defaults to the only dialog"),Action().Key,DialogId);
    TestTrue(TEXT("Add HideDialog"),C->AddAction(TriggerId,EAkUGCRpgActionType::HideDialog,E));
    TestTrue(TEXT("Add SetDialogButtonEnabled"),C->AddAction(TriggerId,EAkUGCRpgActionType::SetDialogButtonEnabled,E));
    TestEqual(TEXT("SetDialogButtonEnabled defaults to the first button"),Trigger().Actions[2].Target,ButtonId);
    TestTrue(TEXT("Button click count is a condition operand"),[&](){
        auto D=C->GetDocument();D.Triggers.Last().Conditions.Add(FAkUGCRpgCondition());
        auto& Condition=D.Triggers.Last().Conditions.Last();
        Condition.Operator=EAkUGCRpgConditionOperator::GreaterOrEqual;Condition.Value=1;
        Condition.LeftExpression.Left.Type=EAkUGCRpgOperandType::DialogButtonClicks;Condition.LeftExpression.Left.Key=ButtonId;
        return C->ApplyDocument(D,E);}());
    TestTrue(TEXT("Rename button"),C->RenameIdentifier(ButtonId,TEXT("btn_ok"),E));
    TestTrue(TEXT("Event key, action target and operand follow the button"),[&](){
        const auto T=Trigger();return T.EventKey==TEXT("btn_ok")&&T.Actions[2].Target==TEXT("btn_ok")&&T.Conditions[0].LeftExpression.Left.Key==TEXT("btn_ok");}());
    TestFalse(TEXT("Referenced dialog cannot be deleted"),C->DeleteElement(EAkUGCRpgAuthorElement::Dialog,DialogId,E));
    TestTrue(TEXT("Rename dialog"),C->RenameIdentifier(DialogId,TEXT("gate_dialog"),E));
    TestTrue(TEXT("ShowDialog, HideDialog and SetDialogButtonEnabled follow the dialog"),[&](){
        const auto T=Trigger();return T.Actions[0].Key==TEXT("gate_dialog")&&T.Actions[1].Key==TEXT("gate_dialog")&&T.Actions[2].Key==TEXT("gate_dialog");}());
    TestTrue(TEXT("Duplicate dialog"),C->DuplicateElement(EAkUGCRpgAuthorElement::Dialog,TEXT("gate_dialog"),Copy,E));
    TestTrue(TEXT("Copy mints fresh button ids"),[&](){
        const auto D=C->GetDocument();
        const auto* Source=D.Dialogs.FindByPredicate([](const auto& V){return V.Id==TEXT("gate_dialog");});
        const auto* Clone=D.Dialogs.FindByPredicate([&Copy](const auto& V){return V.Id==Copy;});
        return Source&&Clone&&Clone->Buttons[0].Id!=Source->Buttons[0].Id;}());
    TestTrue(TEXT("Delete unused copy"),C->DeleteElement(EAkUGCRpgAuthorElement::Dialog,Copy,E));
    TestTrue(TEXT("Remove the trigger"),C->DeleteElement(EAkUGCRpgAuthorElement::Trigger,TriggerId,E));
    TestTrue(TEXT("Now the dialog is unreferenced"),C->DeleteElement(EAkUGCRpgAuthorElement::Dialog,TEXT("gate_dialog"),E));
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/Dialogs.json");
    C->NewExample(E);TestTrue(TEXT("Add dialog again"),C->AddElement(EAkUGCRpgAuthorElement::Dialog,DialogId,E));
    TestTrue(TEXT("Save"),C->SaveProject(File,E));TestTrue(TEXT("Reload"),C->LoadProject(File,E));
    TestEqual(TEXT("Dialogs persisted"),C->GetDocument().Dialogs.Num(),1);
    TestEqual(TEXT("Button ids persisted"),C->GetDocument().Dialogs[0].Buttons.Num(),1);
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorArrayFunctionTest,"AkUGC.Editor.RpgCreator.ArraysLocalsAndFunctions",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorArrayFunctionTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Arr;C->NewExample(E);
    TestTrue(TEXT("Add array variable"),C->AddElement(EAkUGCRpgAuthorElement::Variable,Arr,E));
    TestTrue(TEXT("Declare the variable as an array"),[&](){auto D=C->GetDocument();D.Variables.FindByPredicate([&Arr](const auto& V){return V.Id==Arr;})->ArraySize=3;return C->ApplyDocument(D,E);}());
    TestEqual(TEXT("Array size persisted"),C->GetDocument().Variables.FindByPredicate([&Arr](const auto& V){return V.Id==Arr;})->ArraySize,3);
    FName Fn;TestTrue(TEXT("Add the function trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Fn,E));
    TestTrue(TEXT("Function event"),C->SetTriggerEvent(Fn,EAkUGCRpgEventType::Function,NAME_None,E));
    FName Step;TestTrue(TEXT("Add a local"),C->AddLocalVariable(Fn,Step,E));
    TestFalse(TEXT("Local ids stay unique"),Step.IsNone());
    FName Slot;E.Reset();const bool bSecond=C->AddLocalVariable(Fn,Slot,E);
    TestTrue(FString::Printf(TEXT("Add a second local [%s]"),*E),bSecond);
    TestTrue(TEXT("Locals validate"),FAkUGCRpgDocumentCodec::Validate(C->GetDocument(),&E));
    TestTrue(TEXT("Both locals persisted"),[&](){const auto* T=C->GetDocument().Triggers.FindByPredicate([&Fn](const auto& V){return V.Id==Fn;});return T&&T->Locals.Num()==2;}());
    if(!TestTrue(TEXT("Two locals before binding a parameter"),[&](){const auto* T=C->GetDocument().Triggers.FindByPredicate([&Fn](const auto& V){return V.Id==Fn;});return T&&T->Locals.Num()==2;}())){C->NewExample(E);return false;}
    TestTrue(TEXT("Bind a parameter"),[&](){auto D=C->GetDocument();auto* T=D.Triggers.FindByPredicate([&Fn](const auto& V){return V.Id==Fn;});if(!T||T->Locals.Num()<2){return false;}T->Parameters={T->Locals[1].Id};return C->ApplyDocument(D,E);}());
    TestTrue(TEXT("Variable local initial value edits"),[&](){auto D=C->GetDocument();auto* T=D.Triggers.FindByPredicate([&Fn](const auto& V){return V.Id==Fn;});if(!T||T->Locals.Num()<2){return false;}T->Locals[1].InitialValue=7;return C->ApplyDocument(D,E);}());
    FName Caller;TestTrue(TEXT("Add a caller trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,Caller,E));
    TestTrue(TEXT("Add RunFunction"),C->AddAction(Caller,EAkUGCRpgActionType::RunFunction,E));
    const auto* CallerTrigger=C->GetDocument().Triggers.FindByPredicate([&Caller](const auto& T){return T.Id==Caller;});
    if(!TestNotNull(TEXT("Caller trigger exists"),CallerTrigger)||!TestTrue(TEXT("Caller has actions"),CallerTrigger->Actions.Num()>0)){C->NewExample(E);return false;}
    const FAkUGCRpgAction Call=CallerTrigger->Actions.Last();
    TestTrue(TEXT("RunFunction targets the function"),Call.Type==EAkUGCRpgActionType::RunFunction&&Call.Key==Fn);
    TestEqual(TEXT("One seeded argument per parameter"),Call.Arguments.Num(),1);
    TestEqual(TEXT("Seeded argument is a literal"),static_cast<uint8>(Call.Arguments[0].Left.Type),static_cast<uint8>(EAkUGCRpgOperandType::Literal));
    TestTrue(TEXT("Add SetVariable writing one element"),C->AddAction(Caller,EAkUGCRpgActionType::SetVariable,E));
    TestTrue(TEXT("Array element write"),[&](){auto D=C->GetDocument();auto* T=D.Triggers.FindByPredicate([&Caller](const auto& V){return V.Id==Caller;});T->Actions.Last().Key=Arr;T->Actions.Last().Index.Type=EAkUGCRpgOperandType::Literal;T->Actions.Last().Index.Value=2;return C->ApplyDocument(D,E);}());
    TestFalse(TEXT("Out-of-range element rejected"),[&](){auto D=C->GetDocument();D.Triggers.FindByPredicate([&Caller](const auto& V){return V.Id==Caller;})->Actions.Last().Index.Value=9;return C->ApplyDocument(D,E);}());
    TestFalse(TEXT("Unknown trigger has no locals"),C->AddLocalVariable(TEXT("no_such_trigger"),Step,E));
    const FString File=FPaths::ProjectSavedDir()/TEXT("RpgCreatorTests/ArraysFunctions.json");
    TestTrue(TEXT("Save"),C->SaveProject(File,E));TestTrue(TEXT("Reload"),C->LoadProject(File,E));
    const auto& Reloaded=C->GetDocument().Triggers.FindByPredicate([&Fn](const auto& T){return T.Id==Fn;});
    TestEqual(TEXT("Locals persisted"),Reloaded->Locals.Num(),2);
    TestEqual(TEXT("Parameters persisted"),Reloaded->Parameters.Num(),1);
    TestTrue(TEXT("Reloaded document validates"),FAkUGCRpgDocumentCodec::Validate(C->GetDocument(),&E));
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorDebugRunTest,"AkUGC.Editor.RpgCreator.DebugTraceRun",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorDebugRunTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;if(!C->NewExample(E)){AddError(E);return false;}
    const FString Before=C->ExportDocumentJson();
    const int64 Revision=C->GetRevision();
    TArray<FAkUGCRpgDebugStep> Trace;FString Summary;
    if(!C->DebugExampleRun(Trace,Summary,E)){AddError(E);return false;}
    TestTrue(TEXT("Debug run returns a trace"),Trace.Num()>0);
    TestTrue(TEXT("Debug run reports its outcome"),Summary.Contains(TEXT("调试运行完成")));
    // The traced run is isolated: the edited document, its revision and the undo stacks stay untouched.
    TestEqual(TEXT("Document is unchanged"),C->ExportDocumentJson(),Before);
    TestEqual(TEXT("Revision is unchanged"),C->GetRevision(),Revision);
    TestFalse(TEXT("Undo history is unchanged"),C->CanUndo());
    TestTrue(TEXT("Every step names a trigger"),Trace.ContainsByPredicate([C](const FAkUGCRpgDebugStep& Step)
    {return C->GetDocument().Triggers.ContainsByPredicate([&Step](const FAkUGCRpgTriggerDefinition& T){return T.Id==Step.TriggerId;});}));
    TestTrue(TEXT("Steps carry watched values"),Trace.ContainsByPredicate([](const FAkUGCRpgDebugStep& Step){return Step.Watch.Num()>0;}));
    TestTrue(TEXT("Steps are capped for the panel"),Trace.Num()<=AkUGCRpgLimits::MaxDebugTraceSteps);
    C->NewExample(E);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgMapPlacementTest,"AkUGC.Editor.RpgCreator.MapPlacement",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgMapPlacementTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;if(!C->NewExample(E)){AddError(E);return false;}
    const auto Doc=C->GetDocument();
    if(!TestTrue(TEXT("Example has a unit type to place"),Doc.Units.Num()>0)){return false;}
    const FName Template=Doc.Units[0].Id;
    const int32 Entities=Doc.Entities.Num(),Regions=Doc.Regions.Num();
    const FString Before=C->ExportDocumentJson();

    // A drop is one author action: create and position land in a single undo step, snapped to the 50cm grid.
    FName Dropped;
    TestTrue(TEXT("Drop a unit onto the map"),C->PlaceElement(EAkUGCRpgAuthorElement::Entity,Template,FVector(127,-333,0),Dropped,E));
    TestFalse(TEXT("Drop minted an id"),Dropped.IsNone());
    TestEqual(TEXT("One entity was added"),C->GetDocument().Entities.Num(),Entities+1);
    const FAkUGCRpgEntityDefinition* Placed=C->GetDocument().Entities.FindByPredicate([&Dropped](const auto& V){return V.Id==Dropped;});
    if(!TestNotNull(TEXT("Placed entity exists"),Placed)){return false;}
    TestEqual(TEXT("Template drives the unit type"),Placed->UnitId,Template);
    TestEqual(TEXT("Drop X snaps to the grid"),Placed->Location.X,150.0);
    TestEqual(TEXT("Drop Y snaps to the grid"),Placed->Location.Y,-350.0);
    TestTrue(TEXT("One undo reverts the whole drop"),C->Undo());
    TestEqual(TEXT("Undo removed the entity"),C->GetDocument().Entities.Num(),Entities);
    TestEqual(TEXT("Undo restored the exact document"),C->ExportDocumentJson(),Before);

    // A region drop gets a usable 6m footprint and the same grid snap, so it is immediately draggable.
    FName Zone;
    TestTrue(TEXT("Drop a region"),C->PlaceElement(EAkUGCRpgAuthorElement::Region,NAME_None,FVector(-99,41,0),Zone,E));
    TestEqual(TEXT("One region was added"),C->GetDocument().Regions.Num(),Regions+1);
    const FAkUGCRpgRegionDefinition* Region=C->GetDocument().Regions.FindByPredicate([&Zone](const auto& V){return V.Id==Zone;});
    if(!TestNotNull(TEXT("Placed region exists"),Region)){return false;}
    TestEqual(TEXT("Region default half extent"),Region->Extent.X,300.0);
    TestEqual(TEXT("Region center snaps to the grid"),Region->Center.X,-100.0);
    TestTrue(TEXT("Placed document still validates"),FAkUGCRpgDocumentCodec::Validate(C->GetDocument(),&E));

    // Rejections: unknown template, and element kinds that have no place on a map.
    FName Rejected;
    TestFalse(TEXT("Unknown unit template is rejected"),C->PlaceElement(EAkUGCRpgAuthorElement::Entity,TEXT("no_such_unit"),FVector::ZeroVector,Rejected,E));
    TestFalse(TEXT("Id is not reported for a rejected drop"),!Rejected.IsNone());
    TestFalse(TEXT("Variables are not droppable"),C->PlaceElement(EAkUGCRpgAuthorElement::Variable,NAME_None,FVector::ZeroVector,Rejected,E));
    TestEqual(TEXT("Rejected drops leave entities alone"),C->GetDocument().Entities.Num(),Entities);
    TestEqual(TEXT("Rejected drops leave regions alone"),C->GetDocument().Regions.Num(),Regions+1);

    // The palette payload is plain data, so a drop can be replayed without a live widget.
    const TSharedRef<FAkUGCRpgMapDragOp> Op=FAkUGCRpgMapDragOp::New(EAkUGCRpgAuthorElement::Entity,Template,TEXT("单位"));
    TestTrue(TEXT("Payload keeps the kind"),Op->Kind==EAkUGCRpgAuthorElement::Entity);
    TestEqual(TEXT("Payload keeps the template"),Op->TemplateId,Template);
    C->NewExample(E);return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorPlayerTest,"AkUGC.Editor.RpgCreator.PlayerSlotsAndOwnership",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorPlayerTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Id;
    C->NewExample(E);
    const FString Before=C->ExportDocumentJson();
    TestTrue(TEXT("Add slot"),C->AddElement(EAkUGCRpgAuthorElement::Player,Id,E));
    TestEqual(TEXT("One slot authored"),C->GetDocument().Players.Num(),1);
    TestEqual(TEXT("First slot is human"),static_cast<uint8>(C->GetDocument().Players[0].Control),static_cast<uint8>(EAkUGCRpgPlayerControl::Human));
    TestTrue(TEXT("Undo add"),C->Undo());
    TestEqual(TEXT("Add is exactly one undo step"),C->ExportDocumentJson(),Before);
    TestTrue(TEXT("Redo add"),C->Redo());
    TestEqual(TEXT("Redo restores slot"),C->GetDocument().Players.Num(),1);
    TestTrue(TEXT("Set team"),C->SetPlayerTeam(Id,2,E));
    TestEqual(TEXT("Team applied"),C->GetDocument().Players[0].Team,2);
    TestTrue(TEXT("Undo team"),C->Undo());
    TestEqual(TEXT("Team undo"),C->GetDocument().Players[0].Team,0);
    TestTrue(TEXT("Redo team"),C->Redo());
    TestFalse(TEXT("Team out of range rejected"),C->SetPlayerTeam(Id,AkUGCRpgLimits::MaxTeams,E));
    TestFalse(TEXT("Negative team rejected"),C->SetPlayerTeam(Id,-1,E));
    TestTrue(TEXT("Set control"),C->SetPlayerControl(Id,EAkUGCRpgPlayerControl::None,E));
    TestEqual(TEXT("Control applied"),static_cast<uint8>(C->GetDocument().Players[0].Control),static_cast<uint8>(EAkUGCRpgPlayerControl::None));
    TestTrue(TEXT("Set owner"),C->SetEntityOwner(TEXT("hero"),Id,E));
    TestEqual(TEXT("Owner applied"),C->GetDocument().Entities[0].Owner,Id);
    TestTrue(TEXT("Undo owner"),C->Undo());
    TestTrue(TEXT("Owner cleared by undo"),C->GetDocument().Entities[0].Owner.IsNone());
    TestFalse(TEXT("Unknown entity rejected"),C->SetEntityOwner(TEXT("no_such_entity"),Id,E));
    TestTrue(TEXT("Set owner again"),C->SetEntityOwner(TEXT("hero"),Id,E));
    TestTrue(TEXT("Rename slot"),C->RenameIdentifier(Id,TEXT("slot_a"),E));
    TestEqual(TEXT("Owner follows slot rename"),C->GetDocument().Entities[0].Owner,FName(TEXT("slot_a")));
    TestTrue(TEXT("Delete slot"),C->DeleteElement(EAkUGCRpgAuthorElement::Player,TEXT("slot_a"),E));
    TestTrue(TEXT("Owner cleared on delete"),C->GetDocument().Entities[0].Owner.IsNone());
    TestEqual(TEXT("Slots empty after delete"),C->GetDocument().Players.Num(),0);
    TestTrue(TEXT("Document still validates"),C->ApplyDocument(C->GetDocument(),E));
    C->NewExample(E);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorSoundTest,"AkUGC.Editor.RpgCreator.SoundAuthoring",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorSoundTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Id;
    C->NewExample(E);
    const FString Before=C->ExportDocumentJson();
    TestTrue(TEXT("Add cue"),C->AddSound(Id,E));
    TestEqual(TEXT("One cue authored"),C->GetDocument().Sounds.Num(),1);
    TestTrue(TEXT("Fresh cue has a path"),!C->GetDocument().Sounds[0].AssetPath.IsEmpty());
    TestTrue(TEXT("Undo add"),C->Undo());
    TestEqual(TEXT("Add is exactly one undo step"),C->ExportDocumentJson(),Before);
    TestTrue(TEXT("Redo add"),C->Redo());
    // The cue id is in the global namespace, so a trigger name cannot steal it.
    TestFalse(TEXT("Duplicate id rejected"),C->RenameIdentifier(TEXT("hero_unit"),Id,E));
    TestTrue(TEXT("Set asset path"),C->SetSoundAsset(Id,TEXT("/Game/Audio/Sword"),E));
    TestEqual(TEXT("Path applied"),C->GetDocument().Sounds[0].AssetPath,FString(TEXT("/Game/Audio/Sword")));
    TestFalse(TEXT("Non content path rejected"),C->SetSoundAsset(Id,TEXT("C:/Temp/Hit.wav"),E));
    FName TriggerId;
    TestTrue(TEXT("Add trigger"),C->AddElement(EAkUGCRpgAuthorElement::Trigger,TriggerId,E));
    TestTrue(TEXT("Add PlaySound action"),C->AddAction(TriggerId,EAkUGCRpgActionType::PlaySound,E));
    TestEqual(TEXT("PlaySound defaults to the first cue"),C->GetDocument().Triggers.Last().Actions[0].Key,
        C->GetDocument().Sounds[0].Id);
    TestTrue(TEXT("Rename cue"),C->RenameIdentifier(C->GetDocument().Sounds[0].Id,TEXT("sword"),E));
    TestEqual(TEXT("Action follows cue rename"),C->GetDocument().Triggers.Last().Actions[0].Key,FName(TEXT("sword")));
    TestFalse(TEXT("Delete refuses a cue a trigger still plays"),C->DeleteElement(EAkUGCRpgAuthorElement::Sound,TEXT("sword"),E));
    TestEqual(TEXT("Delete left the cue in place"),C->GetDocument().Sounds.Num(),1);
    C->NewExample(E);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAuthorUiTest,"AkUGC.Editor.RpgCreator.UiAuthoring",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAuthorUiTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;FName Id;
    C->NewExample(E);
    const FString Before=C->ExportDocumentJson();
    TestTrue(TEXT("Add HUD element"),C->AddUiElement(Id,E));
    TestEqual(TEXT("One element authored"),C->GetDocument().Ui.Num(),1);
    const FAkUGCRpgUiElement Fresh=C->GetDocument().Ui[0];
    TestTrue(TEXT("Starts as a text element"),Fresh.Kind==EAkUGCRpgUiElementKind::Text);
    TestTrue(TEXT("Starts bottom-left"),Fresh.Anchor==EAkUGCRpgUiAnchor::BottomLeft);
    TestTrue(TEXT("Starts with a positive rect"),Fresh.Size.X>=AkUGCRpgLimits::MinUiSize&&Fresh.Size.Y>=AkUGCRpgLimits::MinUiSize);
    TestTrue(TEXT("Undo add"),C->Undo());
    TestEqual(TEXT("Add is exactly one undo step"),C->ExportDocumentJson(),Before);
    TestTrue(TEXT("Redo add"),C->Redo());
    const FName ElementId=C->GetDocument().Ui[0].Id;
    // A placeholder must resolve to a registered variable, so a bare caption is rejected until the id exists.
    TestFalse(TEXT("Unknown placeholder rejected"),C->SetUiText(ElementId,TEXT("击杀 {nope}"),E));
    TestTrue(TEXT("Known placeholder accepted"),C->SetUiText(ElementId,TEXT("击杀 {kills} 金币 {gold}"),E));
    TestEqual(TEXT("Caption applied"),C->GetDocument().Ui[0].Text,FString(TEXT("击杀 {kills} 金币 {gold}")));
    // The example document already registers the scalar kills/gold variables a bar needs.
    TestTrue(TEXT("Bind bar to a scalar"),C->SetUiValueVariable(ElementId,TEXT("kills"),50.0,E));
    TestEqual(TEXT("Becomes a bar"),C->GetDocument().Ui[0].Kind,EAkUGCRpgUiElementKind::Bar);
    TestEqual(TEXT("Binding applied"),C->GetDocument().Ui[0].ValueVariable,FName(TEXT("kills")));
    TestEqual(TEXT("Full value applied"),C->GetDocument().Ui[0].MaxValue,50.0);
    TestFalse(TEXT("Zero full value rejected"),C->SetUiValueVariable(ElementId,TEXT("kills"),0.0,E));
    FName ArrayVariable=NAME_None;
    for(const auto& V:C->GetDocument().Variables){if(V.ArraySize>0){ArrayVariable=V.Id;break;}}
    if(!ArrayVariable.IsNone())
    {
        TestFalse(TEXT("Array variable cannot drive a bar"),C->SetUiValueVariable(ElementId,ArrayVariable,10.0,E));
    }
    // Renaming a variable follows into the bar binding and the caption placeholder in one step.
    TestTrue(TEXT("Rename kills"),C->RenameIdentifier(TEXT("kills"),TEXT("kills_total"),E));
    TestEqual(TEXT("Bar follows variable rename"),C->GetDocument().Ui[0].ValueVariable,FName(TEXT("kills_total")));
    TestEqual(TEXT("Caption follows variable rename"),C->GetDocument().Ui[0].Text,FString(TEXT("击杀 {kills_total} 金币 {gold}")));
    // Unbinding drops the element back to text so it never becomes an invalid bar.
    TestTrue(TEXT("Unbind bar"),C->SetUiValueVariable(ElementId,NAME_None,0.0,E));
    TestTrue(TEXT("Unbound element is text"),C->GetDocument().Ui[0].Kind==EAkUGCRpgUiElementKind::Text);
    TestTrue(TEXT("Delete element"),C->DeleteElement(EAkUGCRpgAuthorElement::Ui,ElementId,E));
    TestEqual(TEXT("Delete removed the element"),C->GetDocument().Ui.Num(),0);
    // The budget is shared with the other arrays, so a full document still refuses one more element.
    for(int32 Index=0;Index<AkUGCRpgLimits::MaxUiElements;++Index)
    {
        FName Extra;
        if(!C->AddUiElement(Extra,E)){break;}
    }
    TestEqual(TEXT("UI budget enforced"),C->GetDocument().Ui.Num(),AkUGCRpgLimits::MaxUiElements);
    FName Overflow;
    TestFalse(TEXT("Over budget rejected"),C->AddUiElement(Overflow,E));
    C->NewExample(E);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgCreatorPackagingTest,"AkUGC.Editor.RpgCreator.Packaging",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgCreatorPackagingTest::RunTest(const FString& Parameters)
{
    auto* C=GEditor?GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>():nullptr;
    if(!TestNotNull(TEXT("Creator"),C)){return false;}
    FString E;
    C->NewExample(E);
    // A fresh map gets an identity at once, so exporting never depends on the author remembering a step.
    TestFalse(TEXT("Identity has an id"),C->GetPackageId().IsEmpty());
    TestFalse(TEXT("Identity has a title"),C->GetPackageTitle().IsEmpty());
    TestEqual(TEXT("Identity starts at version 1"),C->GetPackageVersion(),1);
    TestFalse(TEXT("Version zero rejected"),C->SetPackageIdentity(TEXT("塔防测试地图"),TEXT("AGE"),0,E));
    TestFalse(TEXT("Over-long title rejected"),C->SetPackageIdentity(FString::ChrN(AkUGCRpgPackLimits::MaxTitleCharacters+1,TEXT('a')),TEXT("AGE"),1,E));
    TestTrue(TEXT("Valid identity accepted"),C->SetPackageIdentity(TEXT("塔防测试地图"),TEXT("AGE"),2,E));
    TestEqual(TEXT("Title applied"),C->GetPackageTitle(),FString(TEXT("塔防测试地图")));
    TestEqual(TEXT("Author applied"),C->GetPackageAuthor(),FString(TEXT("AGE")));
    TestEqual(TEXT("Version applied"),C->GetPackageVersion(),2);

    // The container is verifiable text: format marker, manifest and the document that runs it.
    const FString Container=C->ExportPackageJson();
    TestTrue(TEXT("Container is produced"),!Container.IsEmpty());
    TestTrue(TEXT("Container names the format"),Container.Contains(AkUGCRpgPackLimits::Format));
    FAkUGCRpgPackage Package;
    TestTrue(TEXT("Container parses"),FAkUGCRpgPackageCodec::Deserialize(Container,Package,&E));
    TestEqual(TEXT("Identity survives the round trip"),Package.Manifest.Title,FString(TEXT("塔防测试地图")));
    TestTrue(TEXT("Content hash present"),!Package.Manifest.ContentHash.IsEmpty());
    TestTrue(TEXT("Document hash verifies"),FAkUGCRpgPackageCodec::Verify(Package,&E));

    // Identity must survive a save/load cycle, otherwise every session would publish a different map.
    const FString Id=C->GetPackageId();
    // Never the shipped example: a test that writes into Content would silently replace the playable map with this
    // synthetic "塔防测试地图" every time the suite ran, which is exactly what it did until this line changed.
    const FString IdentityPath=FPaths::ProjectSavedDir()/TEXT("Rpg/Tests/CreatorIdentity.json");
    FString Path=C->SaveProject(IdentityPath,E)?IdentityPath:FString();
    if(Path.IsEmpty()){AddError(FString::Printf(TEXT("SaveProject failed: %s"),*E));return false;}
    TestTrue(TEXT("Identity sidecar exists"),FPaths::FileExists(UAkUGCRpgCreatorSubsystem::IdentityPath(Path)));
    C->NewExample(E);
    TestTrue(TEXT("Reload succeeds"),C->LoadProject(Path,E));
    TestEqual(TEXT("Id survives reload"),C->GetPackageId(),Id);
    TestEqual(TEXT("Title survives reload"),C->GetPackageTitle(),FString(TEXT("塔防测试地图")));

    // Export to disk and read it back through the same path the runtime uses.
    const FString ExportPath=FPaths::ProjectSavedDir()/TEXT("Rpg/Exports/AkUGCPackagingTest.rpkg");
    FString Out,Error;
    TestTrue(TEXT("Export writes a package"),C->SavePackage(ExportPath,Out,E));
    TestEqual(TEXT("Export path honoured"),FPaths::ConvertRelativePathToFull(Out),FPaths::ConvertRelativePathToFull(ExportPath));
    FAkUGCRpgPackage FromDisk;
    TestTrue(TEXT("Exported package reads back"),FAkUGCRpgPackLibrary::ReadFile(ExportPath,FromDisk,&E));
    TestEqual(TEXT("Exported document is canonical"),FromDisk.DocumentJson,Package.DocumentJson);
    IFileManager::Get().Delete(*ExportPath,false,true,true);

    // Install/list/uninstall is the whole distribution loop on one machine.
    TestTrue(TEXT("Install succeeds"),C->InstallPackage(Out,E));
    TestTrue(TEXT("Installed file exists"),FPaths::FileExists(Out));
    bool bListed=false;
    for(const FAkUGCRpgPackEntry& Entry:C->ListInstalledPackages())
    {
        if(Entry.Manifest.PackageId.ToString(EGuidFormats::DigitsWithHyphens).ToLower()==Id){bListed=true;
            TestEqual(TEXT("Installed title"),Entry.Manifest.Title,C->GetPackageTitle());}
    }
    TestTrue(TEXT("Installed map is listed"),bListed);
    TestTrue(TEXT("Description names the map"),C->DescribeInstalledPackages().Contains(C->GetPackageTitle()));
    // Editing the document invalidates the old hash, which is exactly what stops a silent content swap.
    FName UnitId;
    TestTrue(TEXT("Author an edit after install"),C->AddElement(EAkUGCRpgAuthorElement::Unit,UnitId,E));
    FAkUGCRpgPackage Edited;
    TestTrue(TEXT("Edited map exports"),FAkUGCRpgPackageCodec::Deserialize(C->ExportPackageJson(),Edited,&E));
    TestNotEqual(TEXT("Edited document changes the hash"),Edited.Manifest.ContentHash,FromDisk.Manifest.ContentHash);
    TestFalse(TEXT("Uninstall rejects an unknown id"),C->UninstallPackage(TEXT("00000000-0000-0000-0000-000000000000"),E));
    TestTrue(TEXT("Uninstall removes the map"),C->UninstallPackage(Id,E));
    bListed=false;
    for(const FAkUGCRpgPackEntry& Entry:C->ListInstalledPackages())
    {
        if(Entry.Manifest.PackageId.ToString(EGuidFormats::DigitsWithHyphens).ToLower()==Id){bListed=true;}
    }
    TestFalse(TEXT("Uninstalled map is gone from the list"),bListed);
    C->NewExample(E);
    return true;
}

#endif
