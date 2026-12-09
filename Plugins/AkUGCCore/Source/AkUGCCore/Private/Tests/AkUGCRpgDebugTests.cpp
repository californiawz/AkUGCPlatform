#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgDebugTestsPrivate
{
    using EAT = EAkUGCRpgActionType;
    using EET = EAkUGCRpgEventType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, int32 Amount = 0)
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; return A;
    }
    FAkUGCRpgVariableDefinition Variable(FName Id, int32 Initial = 0)
    {
        FAkUGCRpgVariableDefinition V; V.Id = Id; V.InitialValue = Initial; return V;
    }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EET Event, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event;
        T.Actions = MoveTemp(Actions); return T;
    }
    /** One GameStart trigger that counts twice, so a trace has a stable, checkable shape. */
    FAkUGCRpgDocument DebugDoc()
    {
        FAkUGCRpgDocument D = FAkUGCRpgDocumentCodec::CreateExample();
        D.Variables = { Variable(TEXT("kills")), Variable(TEXT("gold"), 5) };
        D.Triggers = { Trigger(TEXT("boot"), EET::GameStart, { Action(EAT::AddVariable, TEXT("kills"), 2),
            Action(EAT::AddVariable, TEXT("gold"), 3) }) };
        return D;
    }
    const int32* WatchOf(const FAkUGCRpgDebugStep& Step, FName Id)
    {
        const FAkUGCRpgWatchValue* Found = Step.Watch.FindByPredicate([Id](const FAkUGCRpgWatchValue& W) { return W.Id == Id; });
        return Found ? &Found->Value : nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDebugTraceTest, "AkUGC.Core.Rpg.DebugTrace",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDebugTraceTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDebugTestsPrivate;
    FString Error;
    const FAkUGCRpgDocument Doc = DebugDoc();

    // Tracing is off by default: shipped play pays nothing and the snapshot carries an empty trace.
    FAkUGCRpgRuntime Quiet;
    if (!Quiet.Load(Doc, &Error) || !Quiet.Start(&Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Tracing starts off"), Quiet.IsDebugTraceEnabled());
    TestTrue(TEXT("No trace while off"), Quiet.GetSnapshot().DebugTrace.IsEmpty());

    FAkUGCRpgRuntime Traced;
    Traced.SetDebugTraceEnabled(true);
    if (!Traced.Load(Doc, &Error) || !Traced.Start(&Error)) { AddError(Error); return false; }
    const FAkUGCRpgSnapshot S = Traced.GetSnapshot();
    TestTrue(TEXT("Tracing stays enabled across Load"), Traced.IsDebugTraceEnabled());
    TestEqual(TEXT("One trace entry per executed action"), S.DebugTrace.Num(), S.ExecutedActions);
    TestEqual(TEXT("Trace count matches the doc"), S.DebugTrace.Num(), 2);

    // Tracing must not change outcomes: a traced run computes exactly what an untraced one does.
    TestEqual(TEXT("Traced kills equal untraced kills"), S.Variables.FindRef(TEXT("kills")), Quiet.GetSnapshot().Variables.FindRef(TEXT("kills")));
    TestEqual(TEXT("Traced gold equals untraced gold"), S.Variables.FindRef(TEXT("gold")), Quiet.GetSnapshot().Variables.FindRef(TEXT("gold")));

    if (S.DebugTrace.Num() != 2) { return false; }
    const FAkUGCRpgDebugStep& First = S.DebugTrace[0];
    TestEqual(TEXT("Entry names its trigger"), First.TriggerId, FName(TEXT("boot")));
    TestEqual(TEXT("Entry names its action index"), First.ActionIndex, 0);
    TestTrue(TEXT("Entry names its action type"), First.ActionType == EAT::AddVariable);
    TestEqual(TEXT("Top-level actions record depth 0"), First.Depth, 0);
    // Watch holds the state the action is about to see, so the first step still reads the initial value.
    const int32* Watch = WatchOf(First, TEXT("kills"));
    TestTrue(TEXT("Watch carries the global"), Watch != nullptr);
    if (Watch) { TestEqual(TEXT("Watch is the pre-action value"), *Watch, 0); }
    const int32* SecondWatch = WatchOf(S.DebugTrace[1], TEXT("kills"));
    if (SecondWatch) { TestEqual(TEXT("Second step sees the first action applied"), *SecondWatch, 2); }
    TestTrue(TEXT("Step describes itself"), Traced.DescribeDebugStep(First).Contains(TEXT("boot")));
    TestTrue(TEXT("Step text names the action type"),
        Traced.DescribeDebugStep(First).Contains(FAkUGCRpgDocumentCodec::ActionTypeToString(EAT::AddVariable)));

    // Clearing drops the recording but keeps the switch and never touches rule state.
    Traced.ClearDebugTrace();
    TestTrue(TEXT("Clear empties the trace"), Traced.GetSnapshot().DebugTrace.IsEmpty());
    TestTrue(TEXT("Clear keeps tracing on"), Traced.IsDebugTraceEnabled());
    TestEqual(TEXT("Clear keeps rule state"), Traced.GetSnapshot().Variables.FindRef(TEXT("kills")), S.Variables.FindRef(TEXT("kills")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDebugTraceBoundedTest, "AkUGC.Core.Rpg.DebugTraceBounded",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDebugTraceBoundedTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDebugTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D = DebugDoc();
    // A 100-iteration loop overruns the ring so the oldest entries have to be dropped, not the newest.
    FAkUGCRpgAction Loop = Action(EAT::Repeat, NAME_None, 100);
    FAkUGCRpgAction End = Action(EAT::End);
    FAkUGCRpgAction Bump = Action(EAT::AddVariable, TEXT("kills"), 1);
    D.Triggers[0].Actions = { Loop, Bump, End };

    FAkUGCRpgRuntime R;
    R.SetDebugTraceEnabled(true);
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const FAkUGCRpgSnapshot S = R.GetSnapshot();
    TestEqual(TEXT("Every body action ran"), S.Variables.FindRef(TEXT("kills")), 100);
    TestEqual(TEXT("Trace is capped"), S.DebugTrace.Num(), AkUGCRpgLimits::MaxDebugTraceSteps);
    TestTrue(TEXT("Cap keeps the newest entries"), S.DebugTrace.Num() > 0 && S.DebugTrace.Last().ActionIndex == 1);
    TestTrue(TEXT("Trace never exceeds the cap across runs"), S.DebugTrace.Num() <= AkUGCRpgLimits::MaxDebugTraceSteps);
    TestTrue(TEXT("Loop body steps still watch the counter"),
        S.DebugTrace.Last().Watch.ContainsByPredicate([](const FAkUGCRpgWatchValue& W) { return W.Id == FName(TEXT("kills")); }));
    return true;
}
#endif
