#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgQuestTestsPrivate
{
    using EAT = EAkUGCRpgActionType;
    using EOT = EAkUGCRpgOperandType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, int32 Amount = 0, FName Target = NAME_None)
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; A.Target = Target; return A;
    }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EAkUGCRpgEventType Event, FName Key, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event; T.EventKey = Key;
        T.Actions = MoveTemp(Actions); return T;
    }
    /** Condition whose left side is a plain operand, e.g. QuestState/QuestProgress. */
    FAkUGCRpgCondition OperandCondition(EOT Type, FName Key, EAkUGCRpgConditionOperator Operator, int32 Value)
    {
        FAkUGCRpgCondition C; C.Operator = Operator; C.Value = Value;
        C.LeftExpression.Left.Type = Type; C.LeftExpression.Left.Key = Key; return C;
    }
    FAkUGCRpgObjectiveDefinition Objective(FName Id, const TCHAR* Text, EAkUGCRpgObjectiveKind Kind = EAkUGCRpgObjectiveKind::Manual,
        FName Target = NAME_None, int32 Required = 1)
    {
        FAkUGCRpgObjectiveDefinition O; O.Id = Id; O.Text = Text; O.Kind = Kind; O.Target = Target; O.Required = Required; return O;
    }
    FAkUGCRpgQuestDefinition Quest(FName Id, const TCHAR* DisplayName, TArray<FAkUGCRpgObjectiveDefinition> Objectives)
    {
        FAkUGCRpgQuestDefinition Q; Q.Id = Id; Q.DisplayName = DisplayName; Q.Objectives = MoveTemp(Objectives); return Q;
    }
    FAkUGCRpgQuestProgress Progress(const FAkUGCRpgRuntime& R, FName QuestId)
    {
        const FAkUGCRpgSnapshot Snapshot = R.GetSnapshot();
        const auto* Found = Snapshot.Quests.FindByPredicate([QuestId](const FAkUGCRpgQuestProgress& Q) { return Q.QuestId == QuestId; });
        return Found ? *Found : FAkUGCRpgQuestProgress();
    }
    /** Example world plus two quests: a two-kill cull with a manual report goal, and a manual talking quest. */
    FAkUGCRpgDocument ExampleDoc()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample();
        D.Quests = {
            Quest(TEXT("wolf_cull"), TEXT("清除林地"), { Objective(TEXT("kill_wolf"), TEXT("击杀豺狼人"), EAkUGCRpgObjectiveKind::Kill, TEXT("gnoll"), 2),
                Objective(TEXT("wolf_report"), TEXT("回报林地守望者")) }),
            Quest(TEXT("supply"), TEXT("补给线"), { Objective(TEXT("gather"), TEXT("收集补给")) }) };
        FAkUGCRpgVariableDefinition Probe; Probe.Id = TEXT("probe"); D.Variables.Add(Probe);
        D.Triggers = {
            Trigger(TEXT("accept_cull"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::AcceptQuest, TEXT("wolf_cull")) }),
            Trigger(TEXT("count_kill"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"), { Action(EAT::AddVariable, TEXT("kills"), 1) }),
            Trigger(TEXT("probe_progress"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::AddVariable, TEXT("probe"), 1) }),
            Trigger(TEXT("report"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::AdvanceObjective, TEXT("wolf_report"), 1) }),
            Trigger(TEXT("finish"), EAkUGCRpgEventType::QuestCompleted, TEXT("wolf_cull"), { Action(EAT::AddVariable, TEXT("gold"), 100) }),
            Trigger(TEXT("abandon"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::FailQuest, TEXT("supply")) }) };
        D.Triggers[0].Conditions = { OperandCondition(EOT::QuestState, TEXT("wolf_cull"), EAkUGCRpgConditionOperator::Equal, 0) };
        D.Triggers[2].Conditions = { OperandCondition(EOT::QuestProgress, TEXT("kill_wolf"), EAkUGCRpgConditionOperator::Equal, 2) };
        D.Triggers[3].Conditions = { OperandCondition(EOT::QuestProgress, TEXT("kill_wolf"), EAkUGCRpgConditionOperator::Equal, 2) };
        D.Triggers[5].Conditions = { OperandCondition(EOT::QuestState, TEXT("wolf_cull"), EAkUGCRpgConditionOperator::Equal, 0) };
        return D;
    }
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name, AkUGCRpgLimits::MaxJsonBytes,
            TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgQuestCodecTest, "AkUGC.Core.Rpg.QuestValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgQuestCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgQuestTestsPrivate;
    FString Error, Json, Again, Classic;
    FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
    TestFalse(TEXT("Classic documents omit quests"), Classic.Contains(TEXT("\"quests\"")));
    FAkUGCRpgDocument Example, Read;
    if (!LoadExample(TEXT("QuestRun.json"), Example, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Example round trip is byte stable"), FAkUGCRpgDocumentCodec::ToJson(Example, Json, &Error)
        && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestEqual(TEXT("Quests persisted"), Read.Quests.Num(), 2);
    TestTrue(TEXT("Pretty JSON has the quest pattern"), Json.Contains(TEXT("\"quests\": [")) && Json.Contains(TEXT("\"kind\": \"Kill\"")));
    // Optional defaults are never written, so spelling them out is non-canonical. Anchors come from the
    // parsed document so the mutations never depend on the example's localized text.
    const FString Manual = FString::Printf(TEXT("\"text\": \"%s\""), *Read.Quests[0].Objectives[1].Text);
    const FString Kill = FString::Printf(TEXT("\"text\": \"%s\""), *Read.Quests[1].Objectives[0].Text);
    TestFalse(TEXT("Explicit Manual kind rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(*Manual, *FString::Printf(TEXT("%s, \"kind\": \"Manual\""), *Manual), ESearchCase::CaseSensitive), Read, &Error));
    TestFalse(TEXT("Explicit default required rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(*Kill, *FString::Printf(TEXT("%s, \"required\": 1"), *Kill), ESearchCase::CaseSensitive), Read, &Error));
    TestFalse(TEXT("Unregistered kill target rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("\"target\": \"wolf\""), TEXT("\"target\": \"ghost\""), ESearchCase::CaseSensitive), Read, &Error));
    TestFalse(TEXT("Manual objective with target rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(*Manual, *FString::Printf(TEXT("%s, \"target\": \"wolf\""), *Manual), ESearchCase::CaseSensitive), Read, &Error));

    const FAkUGCRpgDocument D = ExampleDoc();
    TestTrue(TEXT("Quest document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = D; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Quest without objectives"), [](auto& X) { X.Quests[0].Objectives.Reset(); });
    Rejects(TEXT("Nine objectives"), [](auto& X) {
        for (int32 I = 0; I < 9; ++I) { X.Quests[0].Objectives.Add(Objective(*FString::Printf(TEXT("goal_%d"), I), TEXT("目标"))); } });
    Rejects(TEXT("Empty quest name"), [](auto& X) { X.Quests[0].DisplayName.Reset(); });
    Rejects(TEXT("Empty objective text"), [](auto& X) { X.Quests[0].Objectives[1].Text.Reset(); });
    Rejects(TEXT("Duplicate objective id"), [](auto& X) { X.Quests[1].Objectives[0].Id = TEXT("wolf_report"); });
    Rejects(TEXT("Objective id collides with a unit"), [](auto& X) { X.Quests[1].Objectives[0].Id = TEXT("gnoll"); });
    Rejects(TEXT("Kill objective needs a registered unit"), [](auto& X) { X.Quests[0].Objectives[0].Target = TEXT("ghost"); });
    Rejects(TEXT("Kill objective needs a target"), [](auto& X) { X.Quests[0].Objectives[0].Target = NAME_None; });
    Rejects(TEXT("Manual objective forbids a target"), [](auto& X) { X.Quests[0].Objectives[1].Target = TEXT("gnoll"); });
    Rejects(TEXT("Required above the cap"), [](auto& X) { X.Quests[0].Objectives[0].Required = AkUGCRpgLimits::MaxObjectiveRequired + 1; });
    Rejects(TEXT("Zero required"), [](auto& X) { X.Quests[0].Objectives[0].Required = 0; });
    Rejects(TEXT("More than 32 quests"), [](auto& X) {
        for (int32 I = 0; I <= AkUGCRpgLimits::MaxQuests; ++I)
        { X.Quests.Add(Quest(*FString::Printf(TEXT("extra_%d"), I), TEXT("额外任务"), { Objective(*FString::Printf(TEXT("extra_goal_%d"), I), TEXT("目标")) })); } });
    Rejects(TEXT("QuestAccepted key must be a quest"), [](auto& X) {
        X.Triggers[3].Event = EAkUGCRpgEventType::QuestAccepted; X.Triggers[3].EventKey = TEXT("gnoll"); });
    Rejects(TEXT("QuestCompleted key must be a quest"), [](auto& X) { X.Triggers[4].EventKey = TEXT("wolf_report"); });
    Rejects(TEXT("QuestState needs a quest"), [](auto& X) { X.Triggers[2].Conditions[0].LeftExpression.Left.Key = TEXT("supply_line"); });
    Rejects(TEXT("QuestProgress needs an objective"), [](auto& X) { X.Triggers[2].Conditions[0].LeftExpression.Left.Key = TEXT("wolf_cull"); });
    Rejects(TEXT("AcceptQuest key must be a quest"), [](auto& X) { X.Triggers[0].Actions[0].Key = TEXT("wolf_report"); });
    Rejects(TEXT("AcceptQuest takes no amount"), [](auto& X) { X.Triggers[0].Actions[0].Amount = 1; });
    Rejects(TEXT("AdvanceObjective key must be an objective"), [](auto& X) { X.Triggers[3].Actions[0].Key = TEXT("wolf_cull"); });
    Rejects(TEXT("AdvanceObjective takes no target"), [](auto& X) { X.Triggers[3].Actions[0].Target = TEXT("gnoll"); });
    Rejects(TEXT("AdvanceObjective needs a positive amount"), [](auto& X) { X.Triggers[3].Actions[0].Amount = 0; });

    auto Good = D;
    Good.Triggers[3].Actions[0].AmountExpression.Left.Type = EOT::QuestProgress;
    Good.Triggers[3].Actions[0].AmountExpression.Left.Key = TEXT("wolf_report");
    Good.Triggers[3].Actions[0].Amount = 0;
    TestTrue(TEXT("AdvanceObjective accepts a progress expression"), FAkUGCRpgDocumentCodec::Validate(Good, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgQuestRuntimeTest, "AkUGC.Core.Rpg.QuestsAndObjectives",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgQuestRuntimeTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgQuestTestsPrivate;
    using EOS = EAkUGCRpgQuestState;
    FString Error;
    auto D = ExampleDoc();
    FAkUGCRpgRuntime R, Twin;
    if (!R.Load(D, &Error) || !R.Start(&Error) || !Twin.Load(D, &Error) || !Twin.Start(&Error)) { AddError(Error); return false; }
    const auto Var = [&R](const TCHAR* Id) { return R.GetSnapshot().Variables.FindRef(Id); };
    TestTrue(TEXT("Quests start inactive"), Progress(R, TEXT("wolf_cull")).State == EOS::Inactive
        && Progress(R, TEXT("wolf_cull")).Objectives.Num() == 2 && Progress(R, TEXT("wolf_cull")).Objectives[0] == 0);
    TestTrue(TEXT("Accept puts the quest in the log"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Quest is active"), Progress(R, TEXT("wolf_cull")).State == EOS::Active);
    // Kills advance kill goals only; the manual report goal keeps the quest open.
    TestTrue(TEXT("First kill"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 90.0, &Error));
    TestEqual(TEXT("Kill goal counted"), Progress(R, TEXT("wolf_cull")).Objectives[0], 1);
    TestTrue(TEXT("Quest still active after one kill"), Progress(R, TEXT("wolf_cull")).State == EOS::Active);
    TestEqual(TEXT("UnitKilled triggers still run"), Var(TEXT("kills")), 1);
    TestTrue(TEXT("Second kill"), R.Damage(TEXT("hero"), TEXT("wolf_2"), 90.0, &Error));
    TestEqual(TEXT("Kill goal filled"), Progress(R, TEXT("wolf_cull")).Objectives[0], 2);
    TestTrue(TEXT("Third kill"), R.Damage(TEXT("hero"), TEXT("wolf_3"), 90.0, &Error));
    TestEqual(TEXT("Kill goal clamps at required"), Progress(R, TEXT("wolf_cull")).Objectives[0], 2);
    TestTrue(TEXT("Manual goal still open"), Progress(R, TEXT("wolf_cull")).State == EOS::Active && Var(TEXT("gold")) == 0);
    // The QuestProgress operand gates the report and probe triggers at exactly two kills.
    TestTrue(TEXT("Report to the quest giver"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("QuestProgress operand matched"), Var(TEXT("probe")), 1);
    TestEqual(TEXT("Manual goal advanced"), Progress(R, TEXT("wolf_cull")).Objectives[1], 1);
    TestTrue(TEXT("All goals filled completes the quest"), Progress(R, TEXT("wolf_cull")).State == EOS::Complete);
    TestEqual(TEXT("QuestCompleted trigger rewarded"), Var(TEXT("gold")), 100);

    // A completed quest is not re-acceptable through the state-gated trigger, and Complete/Fail stay Active-only.
    TestTrue(TEXT("Completed quest keeps its state"), Progress(R, TEXT("wolf_cull")).State == EOS::Complete);
    TestTrue(TEXT("Fail a quest that was never active"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("FailQuest is a no-op while inactive"), Progress(R, TEXT("supply")).State == EOS::Inactive);
    TestTrue(TEXT("Feeding a quest"), R.Load([&]() { auto Q = D; Q.Triggers = { Trigger(TEXT("give"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Action(EAT::AcceptQuest, TEXT("supply")), Action(EAT::FailQuest, TEXT("supply")) }) }; return Q; }(), &Error) && R.Start(&Error));
    TestTrue(TEXT("Accept then fail in one trigger"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Quest failed"), Progress(R, TEXT("supply")).State == EOS::Failed);
    TestTrue(TEXT("AcceptQuest resets a repeatable quest"), R.Load([&]() { auto Q = D; Q.Triggers = {
        Trigger(TEXT("first"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::AcceptQuest, TEXT("wolf_cull")), Action(EAT::AdvanceObjective, TEXT("kill_wolf"), 2) }),
        Trigger(TEXT("again"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::AcceptQuest, TEXT("wolf_cull")) }) }; return Q; }(), &Error) && R.Start(&Error));
    TestTrue(TEXT("Repeatable quest starts clean"), Progress(R, TEXT("wolf_cull")).State == EOS::Active
        && Progress(R, TEXT("wolf_cull")).Objectives.Num() == 2
        && Progress(R, TEXT("wolf_cull")).Objectives[0] == 0 && Progress(R, TEXT("wolf_cull")).Objectives[1] == 0);
    // Deterministic: an identical document and identical commands produce identical quest state.
    Twin.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error);
    Twin.Damage(TEXT("hero"), TEXT("wolf_1"), 90.0, &Error);
    Twin.Damage(TEXT("hero"), TEXT("wolf_2"), 90.0, &Error);
    TestTrue(TEXT("Twin runtime mirrors progress"), Twin.GetSnapshot().Quests.Num() == D.Quests.Num()
        && Progress(Twin, TEXT("wolf_cull")).Objectives[0] == 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgQuestRunExampleTest, "AkUGC.Core.Rpg.QuestRunExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgQuestRunExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgQuestTestsPrivate;
    using EOS = EAkUGCRpgQuestState;
    FString Error;
    FAkUGCRpgDocument D;
    if (!LoadExample(TEXT("QuestRun.json"), D, Error)) { AddError(Error); return false; }
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto Var = [&R](const TCHAR* Id) { return R.GetSnapshot().Variables.FindRef(Id); };
    TestTrue(TEXT("Quest log starts empty"), Progress(R, TEXT("wolf_cull")).State == EOS::Inactive
        && Progress(R, TEXT("bandit_trail")).State == EOS::Inactive);
    TestTrue(TEXT("Take the cull"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("veteran"), TEXT("hero"), &Error));
    TestTrue(TEXT("Cull is active"), Progress(R, TEXT("wolf_cull")).State == EOS::Active);
    for (const TCHAR* Wolf : { TEXT("wolf_1"), TEXT("wolf_2"), TEXT("wolf_3") })
    { TestTrue(*FString::Printf(TEXT("Slay %s"), Wolf), R.Damage(TEXT("hero"), Wolf, 95.0, &Error)); }
    TestEqual(TEXT("Three wolves counted"), Progress(R, TEXT("wolf_cull")).Objectives[0], 3);
    TestTrue(TEXT("Report goal still open"), Progress(R, TEXT("wolf_cull")).State == EOS::Active);
    TestTrue(TEXT("Report back"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("veteran"), TEXT("hero"), &Error));
    TestTrue(TEXT("Cull completed"), Progress(R, TEXT("wolf_cull")).State == EOS::Complete);
    TestEqual(TEXT("Reputation for the cull"), Var(TEXT("reputation")), 5);
    TestEqual(TEXT("One pelt per wolf"), R.GetSnapshot().Inventory.FindRef(TEXT("wolf_pelt")), 3);
    TestTrue(TEXT("The trail unlocks after the cull"), Progress(R, TEXT("bandit_trail")).State == EOS::Active);
    TestTrue(TEXT("Slay the bandit"), R.Damage(TEXT("hero"), TEXT("bandit_1"), 190.0, &Error));
    TestTrue(TEXT("Bandit quest completes on the kill"), Progress(R, TEXT("bandit_trail")).State == EOS::Complete);
    TestEqual(TEXT("Reputation for the trail"), Var(TEXT("reputation")), 15);
    TestEqual(TEXT("Bandit token awarded"), R.GetSnapshot().Inventory.FindRef(TEXT("bandit_token")), 1);
    return true;
}
#endif
