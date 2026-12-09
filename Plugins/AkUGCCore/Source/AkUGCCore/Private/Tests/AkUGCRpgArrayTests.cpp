#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgArrayTestsPrivate
{
    using EAT = EAkUGCRpgActionType;
    using EOT = EAkUGCRpgOperandType;
    using EET = EAkUGCRpgEventType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, int32 Amount = 0)
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; return A;
    }
    FAkUGCRpgExpression Ref(EOT Type, FName Key, int32 Value = 0)
    {
        FAkUGCRpgExpression E; E.Left.Type = Type; E.Left.Key = Key; E.Left.Value = Value; return E;
    }
    FAkUGCRpgVariableDefinition Variable(FName Id, int32 Initial = 0, int32 ArraySize = 0)
    {
        FAkUGCRpgVariableDefinition V; V.Id = Id; V.InitialValue = Initial; V.ArraySize = ArraySize; return V;
    }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EET Event, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event;
        T.Actions = MoveTemp(Actions); return T;
    }
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name, AkUGCRpgLimits::MaxJsonBytes,
            TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
    int32 Element(const FAkUGCRpgRuntime& R, FName ArrayId, int32 Index)
    {
        const FAkUGCRpgSnapshot Snapshot = R.GetSnapshot();
        const auto* Found = Snapshot.Arrays.FindByPredicate([ArrayId](const FAkUGCRpgVariableValues& V) { return V.Id == ArrayId; });
        return Found && Found->Values.IsValidIndex(Index) ? Found->Values[Index] : -1;
    }
    int32 ArrayCount(const FAkUGCRpgRuntime& R, FName ArrayId)
    {
        const FAkUGCRpgSnapshot Snapshot = R.GetSnapshot();
        const auto* Found = Snapshot.Arrays.FindByPredicate([ArrayId](const FAkUGCRpgVariableValues& V) { return V.Id == ArrayId; });
        return Found ? Found->Values.Num() : 0;
    }
    /** A bank of three slots written through a function whose parameters are trigger locals. */
    FAkUGCRpgDocument ArrayDoc()
    {
        FAkUGCRpgDocument D = FAkUGCRpgDocumentCodec::CreateExample();
        D.Variables = { Variable(TEXT("kills")), Variable(TEXT("probe")), Variable(TEXT("slots"), 7, 3) };

        FAkUGCRpgTriggerDefinition Store = Trigger(TEXT("store"), EET::Function,
            { Action(EAT::SetVariable, TEXT("slots")), Action(EAT::AddVariable, TEXT("kills")) });
        Store.Locals = { Variable(TEXT("slot_index")), Variable(TEXT("slot_amount")) };
        Store.Parameters = { TEXT("slot_index"), TEXT("slot_amount") };
        Store.Actions[0].Index = FAkUGCRpgOperand();
        Store.Actions[0].Index.Type = EOT::Variable;
        Store.Actions[0].Index.Key = TEXT("slot_index");
        Store.Actions[0].AmountExpression = Ref(EOT::Variable, TEXT("slot_amount"));
        Store.Actions[1].AmountExpression = Ref(EOT::Variable, TEXT("slot_amount"));

        FAkUGCRpgAction Call = Action(EAT::RunFunction, TEXT("store"));
        Call.Arguments = { Ref(EOT::Literal, NAME_None, 1), Ref(EOT::Literal, NAME_None, 40) };

        FAkUGCRpgAction Read = Action(EAT::SetVariable, TEXT("probe"));
        Read.AmountExpression = Ref(EOT::IndexedVariable, TEXT("slots"), 1);

        FAkUGCRpgTriggerDefinition Drive = Trigger(TEXT("drive"), EET::GameStart, { Call, Read });
        Drive.Locals = { Variable(TEXT("i")) };
        D.Triggers = { Store, Drive };
        return D;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgArrayCodecTest, "AkUGC.Core.Rpg.ArrayValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgArrayCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgArrayTestsPrivate;
    FString Error;
    const FAkUGCRpgDocument D = ArrayDoc();
    TestTrue(TEXT("Array document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));

    // Arrays and locals survive a JSON round trip, and non-array documents stay free of the new keys.
    FString Json, Again;
    FAkUGCRpgDocument Read;
    TestTrue(TEXT("Array document round trips"), FAkUGCRpgDocumentCodec::ToJson(D, Json, &Error)
        && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestEqual(TEXT("Array size persisted"), Read.Variables[2].ArraySize, 3);
    TestEqual(TEXT("Locals persisted"), Read.Triggers[0].Locals.Num(), 2);
    TestEqual(TEXT("Parameters persisted"), Read.Triggers[0].Parameters.Num(), 2);
    TestTrue(TEXT("Pretty JSON shows the new keys"), Json.Contains(TEXT("\"arraySize\": 3")) && Json.Contains(TEXT("\"arguments\"")));
    TestFalse(TEXT("Classic documents omit array keys"), ([&]()
    {
        FString Classic;
        FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
        return Classic.Contains(TEXT("\"arraySize\"")) || Classic.Contains(TEXT("\"locals\"")) || Classic.Contains(TEXT("\"indexKey\""));
    })());

    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = D; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Array size over the limit"), [](auto& X) { X.Variables[2].ArraySize = AkUGCRpgLimits::MaxArraySize + 1; });
    Rejects(TEXT("Constant index over the array size"), [](auto& X) { X.Triggers[1].Actions[1].AmountExpression.Left.Value = 3; });
    Rejects(TEXT("Negative constant index"), [](auto& X) { X.Triggers[1].Actions[1].AmountExpression.Left.Value = -1; });
    Rejects(TEXT("Element read needs an array variable"), [](auto& X) { X.Triggers[1].Actions[1].AmountExpression.Left.Key = TEXT("kills"); });
    Rejects(TEXT("Scalar operand cannot name an array"), [](auto& X) { X.Triggers[1].Actions[1].AmountExpression.Left.Type = EOT::Variable; });
    Rejects(TEXT("Index variable must be a scalar"), [](auto& X) { X.Triggers[0].Actions[0].Index.Key = TEXT("slots"); });
    Rejects(TEXT("Local cannot shadow a global"), [](auto& X) { X.Triggers[1].Locals = { Variable(TEXT("kills")) }; });
    Rejects(TEXT("Locals need unique ids"), [](auto& X) {
        X.Triggers[1].Locals = { Variable(TEXT("j")), Variable(TEXT("j")) }; });
    Rejects(TEXT("Locals are capped"), [](auto& X) {
        X.Triggers[1].Locals.Reset();
        for (int32 I = 0; I <= AkUGCRpgLimits::MaxLocalsPerTrigger; ++I)
        { X.Triggers[1].Locals.Add(Variable(*FString::Printf(TEXT("l%d"), I))); } });
    Rejects(TEXT("Parameter must be a declared scalar local"), [](auto& X) { X.Triggers[0].Parameters[1] = TEXT("ghost"); });
    Rejects(TEXT("Parameter cannot be an array local"), [](auto& X) { X.Triggers[0].Locals[0].ArraySize = 2; });
    Rejects(TEXT("Parameters are capped"), [](auto& X) {
        for (int32 I = 0; I <= AkUGCRpgLimits::MaxFunctionParameters; ++I)
        { const FName Id = *FString::Printf(TEXT("p%d"), I); X.Triggers[0].Locals.Add(Variable(Id)); X.Triggers[0].Parameters.Add(Id); } });
    Rejects(TEXT("Only function triggers take parameters"), [](auto& X) { X.Triggers[1].Parameters = { TEXT("i") }; });
    Rejects(TEXT("RunFunction needs a function trigger"), [](auto& X) { X.Triggers[1].Actions[0].Key = TEXT("drive"); });
    Rejects(TEXT("RunFunction needs the declared argument count"), [](auto& X) { X.Triggers[1].Actions[0].Arguments.SetNum(1); });
    Rejects(TEXT("Plain actions take no arguments"), [](auto& X) { X.Triggers[1].Actions[0].Arguments.SetNum(2); X.Triggers[1].Actions[0].Key = TEXT("store"); X.Triggers[1].Actions[0].Type = EAT::Message; });
    Rejects(TEXT("Plain actions take no element index"), [](auto& X) { X.Triggers[0].Actions[1].Index = X.Triggers[0].Actions[0].Index; });
    Rejects(TEXT("Array write index beyond the declared size"), [](auto& X) {
        X.Triggers[0].Actions[0].Index = FAkUGCRpgOperand();
        X.Triggers[0].Actions[0].Index.Value = 3; });
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgArrayRuntimeTest, "AkUGC.Core.Rpg.ArraysAndLocals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgArrayRuntimeTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgArrayTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    if (!R.Load(ArrayDoc(), &Error) || !R.Start(&Error)) { AddError(Error); return false; }

    // The start trigger calls store(1, 40): the function writes the array slot and the counter.
    TestEqual(TEXT("Array is expanded to its declared size"), ArrayCount(R, TEXT("slots")), 3);
    TestEqual(TEXT("Untouched slots keep the initial value"), Element(R, TEXT("slots"), 0), 7);
    TestEqual(TEXT("Function parameter wrote its slot"), Element(R, TEXT("slots"), 1), 40);
    TestEqual(TEXT("Function parameter drove the counter"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 40);
    TestEqual(TEXT("Element read back by constant index"), R.GetSnapshot().Variables.FindRef(TEXT("probe")), 40);
    TestTrue(TEXT("Trigger locals do not leak into globals"), R.GetSnapshot().Variables.Find(TEXT("slot_index")) == nullptr);
    TestTrue(TEXT("Finished triggers pop their scope"), R.GetSnapshot().Scopes.IsEmpty());

    // Out-of-range indexes clamp instead of failing the whole trigger, so authoring slips stay playable.
    // A constant is validated against the declared size, so the overflow has to come from a variable.
    FAkUGCRpgDocument Clamp = ArrayDoc();
    Clamp.Triggers[1].Locals[0].InitialValue = 99;
    Clamp.Triggers[1].Actions[1].AmountExpression.Left.Value = 0;
    Clamp.Triggers[1].Actions[1].AmountExpression.Left.IndexKey = TEXT("i");
    FAkUGCRpgRuntime C;
    if (!C.Load(Clamp, &Error) || !C.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Out-of-range index clamps to the last slot"), C.GetSnapshot().Variables.FindRef(TEXT("probe")), Element(C, TEXT("slots"), 2));

    // A function may call another function: nesting gets its own scope and still sees the globals.
    FAkUGCRpgDocument Nested = ArrayDoc();
    FAkUGCRpgTriggerDefinition Bump = Trigger(TEXT("bump"), EET::Function, { Action(EAT::AddVariable, TEXT("kills"), 1) });
    Bump.Locals = { Variable(TEXT("step")) };
    Bump.Parameters = { TEXT("step") };
    Bump.Actions[0].Amount = 0;
    Bump.Actions[0].AmountExpression = Ref(EOT::Variable, TEXT("step"));
    FAkUGCRpgAction CallBump = Action(EAT::RunFunction, TEXT("bump"));
    CallBump.Arguments = { Ref(EOT::Literal, NAME_None, 2) };
    Nested.Triggers[0].Actions.Add(CallBump);
    Nested.Triggers.Insert(Bump, 1);
    FAkUGCRpgRuntime Rec;
    if (!Rec.Load(Nested, &Error) || !Rec.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Nested call added its own step"), Rec.GetSnapshot().Variables.FindRef(TEXT("kills")), 42);
    TestTrue(TEXT("Nested scopes all popped"), Rec.GetSnapshot().Scopes.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgArrayRunExampleTest, "AkUGC.Core.Rpg.ArrayRunExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgArrayRunExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgArrayTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D;
    if (!LoadExample(TEXT("ArrayRun.json"), D, Error)) { AddError(Error); return false; }

    FString Json, Again;
    FAkUGCRpgDocument Read;
    TestTrue(TEXT("Example round trips"), FAkUGCRpgDocumentCodec::ToJson(D, Json, &Error)
        && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);

    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Three lanes were recorded"), R.GetSnapshot().Variables.FindRef(TEXT("score")), 30);
    TestEqual(TEXT("Lane 1 holds its score"), Element(R, TEXT("lane_hits"), 1), 10);
    TestEqual(TEXT("Lane 3 holds its score"), Element(R, TEXT("lane_hits"), 3), 10);
    TestEqual(TEXT("Variable index read back"), R.GetSnapshot().Variables.FindRef(TEXT("probe")), 10);

    TestTrue(TEXT("Talk to the captain"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("captain"), TEXT("captain"), &Error));
    TestEqual(TEXT("Interact wrote the fixed slot"), Element(R, TEXT("lane_hits"), 5), 99);
    TestEqual(TEXT("Interact read it back"), R.GetSnapshot().Variables.FindRef(TEXT("probe")), 99);
    return true;
}
#endif
