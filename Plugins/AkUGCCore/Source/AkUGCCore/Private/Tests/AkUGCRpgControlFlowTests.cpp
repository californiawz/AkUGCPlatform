#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Dom/JsonObject.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgControlFlowTestsPrivate
{
    using EAT = EAkUGCRpgActionType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, int32 Amount = 0, const TCHAR* Text = TEXT(""))
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; A.Text = Text; return A;
    }
    FAkUGCRpgCondition Compare(FName Variable, EAkUGCRpgConditionOperator Op, int32 Value)
    {
        FAkUGCRpgCondition C; C.Variable = Variable; C.Operator = Op; C.Value = Value; return C;
    }
    FAkUGCRpgAction If(FAkUGCRpgCondition C) { auto A = Action(EAT::If); A.Condition = C; return A; }
    FAkUGCRpgAction End() { return Action(EAT::End); }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EAkUGCRpgEventType Event, FName Key, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event; T.EventKey = Key;
        T.Actions = MoveTemp(Actions); return T;
    }
    FAkUGCRpgDocument Base()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset();
        for (const TCHAR* Id : { TEXT("i"), TEXT("calls") }) { FAkUGCRpgVariableDefinition V; V.Id = Id; D.Variables.Add(V); }
        return D;
    }
    bool Interact(FAkUGCRpgRuntime& R, FString& Error)
    {
        return R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error);
    }
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name,
            AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgControlFlowCodecTest, "AkUGC.Core.Rpg.ControlFlowValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgControlFlowCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgControlFlowTestsPrivate;
    using EOp = EAkUGCRpgConditionOperator;
    FString Error, Json, Again;
    FAkUGCRpgDocument D;
    if (!LoadExample(TEXT("TotemTrial.json"), D, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Control-flow JSON"), FAkUGCRpgDocumentCodec::ToJson(D, Json, &Error));
    FAkUGCRpgDocument Read;
    TestTrue(TEXT("Round trip"), FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    FString Classic; FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
    TestFalse(TEXT("Classic documents have no condition field on actions"), Classic.Contains(TEXT("\"condition\"")));

    const auto Rejects = [&](const TCHAR* What, TArray<FAkUGCRpgAction> Actions, EAkUGCRpgEventType Event = EAkUGCRpgEventType::GameStart)
    {
        auto Bad = Base(); Bad.Triggers = { Trigger(TEXT("t"), Event, NAME_None, MoveTemp(Actions)) };
        TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    const auto Accepts = [&](const TCHAR* What, TArray<FAkUGCRpgAction> Actions, EAkUGCRpgEventType Event = EAkUGCRpgEventType::GameStart)
    {
        auto Good = Base(); Good.Triggers = { Trigger(TEXT("t"), Event, NAME_None, MoveTemp(Actions)) };
        TestTrue(What, FAkUGCRpgDocumentCodec::Validate(Good, &Error));
    };
    const auto Gold = Compare(TEXT("gold"), EOp::Equal, 0);
    Rejects(TEXT("If without End"), { If(Gold) });
    Rejects(TEXT("Stray End"), { End() });
    Rejects(TEXT("Else outside If"), { Action(EAT::Else) });
    Rejects(TEXT("Else inside Repeat"), { Action(EAT::Repeat, NAME_None, 2), Action(EAT::Else), End() });
    Rejects(TEXT("Double Else"), { If(Gold), Action(EAT::Else), Action(EAT::Else), End() });
    TArray<FAkUGCRpgAction> Deep;
    for (int32 I = 0; I < 9; ++I) { Deep.Add(If(Gold)); }
    for (int32 I = 0; I < 9; ++I) { Deep.Add(End()); }
    Rejects(TEXT("Nine nested blocks"), Deep);
    Deep.RemoveAt(0); Deep.Pop();
    Accepts(TEXT("Eight nested blocks"), Deep);
    Rejects(TEXT("If with unregistered condition"), { If(FAkUGCRpgCondition()), End() });
    auto Stale = Action(EAT::Message, NAME_None, 0, TEXT("x")); Stale.Condition = Gold;
    Rejects(TEXT("Condition on non-If"), { Stale });
    Rejects(TEXT("End with key"), { If(Gold), Action(EAT::End, TEXT("gold")) });
    Rejects(TEXT("Repeat over 1000"), { Action(EAT::Repeat, NAME_None, 1001), End() });
    Rejects(TEXT("Repeat index must be variable"), { Action(EAT::Repeat, TEXT("token"), 2), End() });
    Rejects(TEXT("ForEach type key kind"), { Action(EAT::ForEachUnitOfType, TEXT("forest")), End() });
    Rejects(TEXT("ForEach region key kind"), { Action(EAT::ForEachUnitInRegion, TEXT("gnoll")), End() });
    Rejects(TEXT("RunTrigger amount"), { Action(EAT::RunTrigger, TEXT("t"), 2) });
    Rejects(TEXT("Current unit outside loop on GameStart"), { Action(EAT::KillUnit) });
    Rejects(TEXT("Current unit after loop End"), { Action(EAT::ForEachUnitOfType, TEXT("gnoll")), End(), Action(EAT::KillUnit) });
    Accepts(TEXT("Picked unit inside loop on GameStart"), { Action(EAT::ForEachUnitOfType, TEXT("gnoll")), Action(EAT::KillUnit), End() });
    Accepts(TEXT("Function inherits caller unit"), { Action(EAT::KillUnit) }, EAkUGCRpgEventType::Function);
    auto Keyed = Base(); Keyed.Triggers = { Trigger(TEXT("f"), EAkUGCRpgEventType::Function, TEXT("hero"), {}) };
    TestFalse(TEXT("Function has no event key"), FAkUGCRpgDocumentCodec::Validate(Keyed, &Error));

    // Wire format: condition exists exactly on If.
    const auto Edit = [&](TFunction<void(const TSharedPtr<FJsonObject>&)> Change)
    {
        TSharedPtr<FJsonObject> Root;
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root);
        Change(Root);
        FString Out; FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Out));
        return Out;
    };
    const auto ActionAt = [](const TSharedPtr<FJsonObject>& Root, int32 Trigger, int32 Index)
    {
        return Root->GetArrayField(TEXT("triggers"))[Trigger]->AsObject()->GetArrayField(TEXT("actions"))[Index]->AsObject();
    };
    FAkUGCRpgDocument Out;
    TestFalse(TEXT("If without condition field"), FAkUGCRpgDocumentCodec::FromJson(Edit([&](const auto& Root) { ActionAt(Root, 0, 1)->RemoveField(TEXT("condition")); }), Out, &Error));
    TestFalse(TEXT("Condition field on non-If"), FAkUGCRpgDocumentCodec::FromJson(Edit([&](const auto& Root)
        { ActionAt(Root, 0, 3)->SetObjectField(TEXT("condition"), ActionAt(Root, 0, 1)->GetObjectField(TEXT("condition"))); }), Out, &Error));

    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Function events cannot be dispatched"), R.Dispatch(EAkUGCRpgEventType::Function, NAME_None, TEXT("hero"), &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgControlFlowRuntimeTest, "AkUGC.Core.Rpg.ControlFlowRuntime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgControlFlowRuntimeTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgControlFlowTestsPrivate;
    using EOp = EAkUGCRpgConditionOperator;
    FString Error;
    FAkUGCRpgRuntime R;
    const auto Var = [&R](const TCHAR* Id) { return R.GetSnapshot().Variables.FindRef(Id); };

    // If/Else picks exactly one branch, observing state changed earlier in the same trigger.
    auto D = Base();
    D.Triggers = { Trigger(TEXT("branch"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        If(Compare(TEXT("gold"), EOp::GreaterOrEqual, 10)), Action(EAT::Message, NAME_None, 0, TEXT("rich")),
        Action(EAT::Else), Action(EAT::Message, NAME_None, 0, TEXT("poor")), Action(EAT::AddVariable, TEXT("gold"), 10), End(),
        Action(EAT::Message, NAME_None, 0, TEXT("after")) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    Interact(R, Error); Interact(R, Error);
    TestTrue(TEXT("Else then If branch"), R.GetSnapshot().Messages == TArray<FString>{ TEXT("poor"), TEXT("after"), TEXT("rich"), TEXT("after") });

    // Repeat with index, nested If on an expression: add even indices 2 + 4.
    auto Even = If(Compare(NAME_None, EOp::Equal, 0));
    Even.Condition.LeftExpression.Left.Type = EAkUGCRpgOperandType::Variable; Even.Condition.LeftExpression.Left.Key = TEXT("i");
    Even.Condition.LeftExpression.Operator = EAkUGCRpgArithmetic::Modulo; Even.Condition.LeftExpression.Right.Value = 2;
    auto AddIndex = Action(EAT::AddVariable, TEXT("gold"));
    AddIndex.AmountExpression.Left.Type = EAkUGCRpgOperandType::Variable; AddIndex.AmountExpression.Left.Key = TEXT("i");
    D.Triggers = { Trigger(TEXT("loop"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        Action(EAT::Repeat, TEXT("i"), 5), Even, AddIndex, End(), End() }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Loop"), Interact(R, Error));
    TestEqual(TEXT("Even indices summed"), Var(TEXT("gold")), 6);
    TestEqual(TEXT("Index keeps last value"), Var(TEXT("i")), 5);

    // Repeat counts from expressions are range-checked at run time.
    auto Huge = Action(EAT::Repeat);
    Huge.AmountExpression.Left.Type = EAkUGCRpgOperandType::Variable; Huge.AmountExpression.Left.Key = TEXT("calls");
    D.Triggers = { Trigger(TEXT("huge"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        Action(EAT::GiveItem, TEXT("token"), 1), Huge, Action(EAT::AddVariable, TEXT("gold"), 1), End() }) };
    D.Variables.Last().InitialValue = 1001;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Runtime repeat cap"), Interact(R, Error));
    TestEqual(TEXT("Cap rollback"), R.GetSnapshot().Inventory.FindRef(TEXT("token")), 0);
    D.Variables.Last().InitialValue = 0;
    D.Triggers = { Trigger(TEXT("nested"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        Action(EAT::Repeat, NAME_None, 1000), Action(EAT::Repeat, NAME_None, 1000), Action(EAT::AddVariable, TEXT("gold"), 1), End(), End() }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Nested loops hit the shared budget"), Interact(R, Error));
    TestTrue(TEXT("Budget diagnosis"), Error.Contains(TEXT("budget")));
    TestEqual(TEXT("Budget rollback"), Var(TEXT("gold")), 0);

    // ForEach picks living units at loop start; empty unit key is the picked unit.
    D.Triggers = { Trigger(TEXT("sweep"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        Action(EAT::ForEachUnitInRegion, TEXT("forest")), Action(EAT::DamageUnit, NAME_None, 50), Action(EAT::AddVariable, TEXT("calls"), 1), End(),
        Action(EAT::ForEachUnitOfType, TEXT("gnoll")), Action(EAT::DamageUnit, NAME_None, 50), End() }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Move wolf out of region"), R.Move(TEXT("wolf_3"), FVector(0, 2000, 0), &Error));
    TestTrue(TEXT("Sweep"), Interact(R, Error));
    TestEqual(TEXT("Region loop picks units inside only"), Var(TEXT("calls")), 2);
    TestEqual(TEXT("Two wolves took both hits"), R.GetSnapshot().KillCount, 2);
    TestEqual(TEXT("Outside wolf took the type-loop hit only"), R.GetSnapshot().Units[4].CurrentHealth, 40.0);
    TestTrue(TEXT("Sweep again skips the dead"), Interact(R, Error));
    TestEqual(TEXT("Dead units are not picked"), Var(TEXT("calls")), 2);

    // RunTrigger: conditions optional, runs disabled function triggers, inherits the current unit.
    auto Fn = Trigger(TEXT("fn"), EAkUGCRpgEventType::Function, NAME_None, { Action(EAT::AddVariable, TEXT("calls"), 1), Action(EAT::HealUnit, NAME_None, 10) });
    Fn.Conditions.Add(Compare(TEXT("gold"), EOp::Greater, 0));
    Fn.bEnabled = false;
    D.Triggers = { Fn, Trigger(TEXT("caller"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        Action(EAT::RunTrigger, TEXT("fn"), 1), Action(EAT::RunTrigger, TEXT("fn"), 0) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    R.Damage(TEXT("hero"), TEXT("quest_giver"), 50, &Error);
    TestTrue(TEXT("Caller"), Interact(R, Error));
    TestEqual(TEXT("Checked call skipped, unchecked call ran"), Var(TEXT("calls")), 1);
    TestEqual(TEXT("Function healed the caller's triggering unit"), R.GetSnapshot().Units[1].CurrentHealth, 260.0);
    TestFalse(TEXT("Function is never raised by events"), R.GetSnapshot().Messages.Num() > 0);

    D.Triggers = { Trigger(TEXT("self"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        Action(EAT::AddVariable, TEXT("gold"), 1), Action(EAT::RunTrigger, TEXT("self"), 0) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Recursive RunTrigger hits depth"), Interact(R, Error));
    TestTrue(TEXT("Depth diagnosis"), Error.Contains(TEXT("depth")));
    TestEqual(TEXT("Recursion rollback"), Var(TEXT("gold")), 0);

    D.Triggers = { Trigger(TEXT("fn"), EAkUGCRpgEventType::Function, NAME_None, { Action(EAT::KillUnit) }),
        Trigger(TEXT("start"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::RunTrigger, TEXT("fn"), 0) }) };
    if (!R.Load(D, &Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Function without a current unit fails at run time"), R.Start(&Error));
    TestFalse(TEXT("Failed Start stays unstarted"), R.GetSnapshot().bStarted);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTotemTrialExampleTest, "AkUGC.Core.Rpg.TotemTrialExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTotemTrialExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgControlFlowTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D;
    if (!LoadExample(TEXT("TotemTrial.json"), D, Error)) { AddError(Error); return false; }
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto Var = [&R](const TCHAR* Id) { return R.GetSnapshot().Variables.FindRef(Id); };
    const auto Shaman = [&]() { return R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("shaman"), TEXT("hero"), &Error); };
    const auto Health = [&R](int32 Index) { return R.GetSnapshot().Units[Index].CurrentHealth; };

    TestTrue(TEXT("First cast"), Shaman());
    TestEqual(TEXT("Charge spent"), Var(TEXT("charges")), 2);
    TestEqual(TEXT("Two volleys via Repeat + function"), Var(TEXT("volleys")), 2);
    TestEqual(TEXT("Each volley hits every gnoll"), Health(2), 30.0);
    TestEqual(TEXT("Message after loop"), R.GetSnapshot().Messages.Last(), FString(TEXT("萨满连续召唤 2 道雷霆，剩余充能 2。")));
    TestTrue(TEXT("Totem pulse"), R.AdvanceTime(2, &Error));
    TestEqual(TEXT("Totem heals wounded units in camp"), Health(4), 45.0);
    TestEqual(TEXT("Hero outside camp untouched"), Var(TEXT("healed")), 3);
    TestTrue(TEXT("Second cast"), Shaman());
    TestEqual(TEXT("All gnolls dead"), R.GetSnapshot().KillCount, 3);
    TestTrue(TEXT("Completion message"), R.GetSnapshot().Messages.Contains(TEXT("试炼完成：雷霆齐射 4 次，图腾治疗 3 次。")));
    R.AdvanceTime(4, &Error);
    TestEqual(TEXT("Totem disabled after completion"), Var(TEXT("healed")), 3);
    Shaman();
    TestTrue(TEXT("Last charge"), Shaman());
    TestEqual(TEXT("Charges exhausted"), Var(TEXT("charges")), 0);
    TestEqual(TEXT("Else branch"), R.GetSnapshot().Messages.Last(), FString(TEXT("萨满的充能已耗尽，去营地亲手解决剩下的豺狼人吧。")));
    return true;
}
#endif
