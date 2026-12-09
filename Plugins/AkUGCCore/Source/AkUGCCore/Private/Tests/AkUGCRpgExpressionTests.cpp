#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Dom/JsonObject.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Validation/AkUGCInputBudget.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgExpressionTestsPrivate
{
    FAkUGCRpgOperand Operand(EAkUGCRpgOperandType Type, FName Key = NAME_None, int32 Value = 0, int32 MaxValue = 0)
    {
        FAkUGCRpgOperand O; O.Type = Type; O.Key = Key; O.Value = Value; O.MaxValue = MaxValue; return O;
    }
    FAkUGCRpgExpression Expr(FAkUGCRpgOperand Left, EAkUGCRpgArithmetic Op = EAkUGCRpgArithmetic::None, FAkUGCRpgOperand Right = FAkUGCRpgOperand())
    {
        FAkUGCRpgExpression X; X.Left = Left; X.Operator = Op; X.Right = Right; return X;
    }
    FAkUGCRpgAction Action(EAkUGCRpgActionType Type, FName Key = NAME_None, int32 Amount = 0, const TCHAR* Text = TEXT(""))
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; A.Text = Text; return A;
    }
    FAkUGCRpgAction ExprAction(EAkUGCRpgActionType Type, FName Key, FAkUGCRpgExpression X)
    {
        FAkUGCRpgAction A = Action(Type, Key); A.AmountExpression = X; return A;
    }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EAkUGCRpgEventType Event, FName Key, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event; T.EventKey = Key;
        T.Actions = MoveTemp(Actions); return T;
    }
    FAkUGCRpgTriggerDefinition Timer(FName Id, double Period, bool bRepeat, TArray<FAkUGCRpgAction> Actions)
    {
        auto T = Trigger(Id, EAkUGCRpgEventType::Timer, NAME_None, MoveTemp(Actions));
        T.TimerPeriodSeconds = Period; T.bTimerRepeating = bRepeat; return T;
    }
    FAkUGCRpgDocument Base()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset();
        for (const TCHAR* Id : { TEXT("bounty"), TEXT("roll"), TEXT("ticks") })
        {
            FAkUGCRpgVariableDefinition V; V.Id = Id; D.Variables.Add(V);
        }
        D.Variables.Last(2).InitialValue = 25;
        return D;
    }
    const FAkUGCRpgUnitState* Unit(const FAkUGCRpgSnapshot& S, FName Id)
    {
        return S.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == Id; });
    }
    bool Interact(FAkUGCRpgRuntime& R, FString& Error)
    {
        return R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgExpressionCodecTest, "AkUGC.Core.Rpg.ExpressionsAndCodec",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgExpressionCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgExpressionTestsPrivate;
    using EOp = EAkUGCRpgOperandType;
    using EA = EAkUGCRpgArithmetic;
    FString Error, Json, Again;
    // Byte stability: documents without expressions never emit the new optional fields.
    TestTrue(TEXT("Example serializes"), FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Json, &Error));
    TestFalse(TEXT("No expression fields in classic documents"), Json.Contains(TEXT("Expression")));

    auto D = Base();
    FAkUGCRpgCondition Richer; Richer.Operator = EAkUGCRpgConditionOperator::Greater;
    Richer.LeftExpression = Expr(Operand(EOp::Variable, TEXT("gold")), EA::Add, Operand(EOp::ItemCount, TEXT("token")));
    Richer.ValueExpression = Expr(Operand(EOp::Variable, TEXT("bounty")));
    auto Pay = Trigger(TEXT("pay"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        ExprAction(EAkUGCRpgActionType::AddVariable, TEXT("gold"), Expr(Operand(EOp::Variable, TEXT("bounty")), EA::Multiply, Operand(EOp::Literal, NAME_None, 2))),
        ExprAction(EAkUGCRpgActionType::SetVariable, TEXT("roll"), Expr(Operand(EOp::Random, NAME_None, 1, 6))),
        Action(EAkUGCRpgActionType::Message, NAME_None, 0, TEXT("金币 {gold}，骰子 {roll}，{ 字面量 }")) });
    auto Rich = Trigger(TEXT("rich"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        ExprAction(EAkUGCRpgActionType::GiveItem, TEXT("token"), Expr(Operand(EOp::UnitHealth), EA::Divide, Operand(EOp::Literal, NAME_None, 100))) });
    Rich.Conditions.Add(Richer);
    D.Triggers = { Pay, Rich };
    TestTrue(TEXT("Expression document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    TestTrue(TEXT("Expression JSON"), FAkUGCRpgDocumentCodec::ToJson(D, Json, &Error));
    FAkUGCRpgDocument Read;
    TestTrue(TEXT("Expression JSON reloads"), FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error));
    TestTrue(TEXT("Round trip is byte stable"), FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestTrue(TEXT("Expression preserved"), Read.Triggers[1].Conditions[0].LeftExpression == Richer.LeftExpression);

    FAkUGCRpgRuntime R, Twin;
    TestTrue(TEXT("Load"), R.Load(Read, &Error) && R.Start(&Error));
    TestTrue(TEXT("Twin"), Twin.Load(Read, &Error) && Twin.Start(&Error));
    TestTrue(TEXT("Interact evaluates expressions"), Interact(R, Error));
    Interact(Twin, Error);
    auto S = R.GetSnapshot();
    TestEqual(TEXT("Variable * literal"), S.Variables.FindRef(TEXT("gold")), 50);
    const int32 Roll = S.Variables.FindRef(TEXT("roll"));
    TestTrue(TEXT("Random within inclusive range"), Roll >= 1 && Roll <= 6);
    TestEqual(TEXT("Same seed, same random"), Twin.GetSnapshot().Variables.FindRef(TEXT("roll")), Roll);
    TestEqual(TEXT("Message interpolation"), S.Messages.Last(), FString::Printf(TEXT("金币 50，骰子 %d，{ 字面量 }"), Roll));
    // Left gold(50)+token(0) > bounty(25); triggering unit is quest_giver with 300 health → 3 tokens.
    TestEqual(TEXT("Condition expressions and triggering-unit health"), S.Inventory.FindRef(TEXT("token")), 3);
    FAkUGCRpgRuntime Seeded;
    Seeded.Load(Read, &Error);
    TestTrue(TEXT("Seed before start"), Seeded.SetRandomSeed(7, &Error));
    Seeded.Start(&Error);
    TestFalse(TEXT("Seed after start rejected"), Seeded.SetRandomSeed(8, &Error));

    // Strict canonical form.
    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = D; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Expression plus nonzero literal"), [](auto& X) { X.Triggers[0].Actions[0].Amount = 1; });
    Rejects(TEXT("Bare literal expression"), [](auto& X) { X.Triggers[0].Actions[0].AmountExpression = Expr(Operand(EOp::Literal, NAME_None, 5)); });
    Rejects(TEXT("Stale right operand"), [](auto& X) { X.Triggers[0].Actions[1].AmountExpression.Right.Value = 3; });
    Rejects(TEXT("Missing operand variable"), [](auto& X) { X.Triggers[0].Actions[0].AmountExpression.Left.Key = TEXT("missing"); });
    Rejects(TEXT("Wrong-kind operand key"), [](auto& X) { X.Triggers[0].Actions[0].AmountExpression.Left.Key = TEXT("token"); });
    Rejects(TEXT("Random min > max"), [](auto& X) { X.Triggers[0].Actions[1].AmountExpression.Left.Value = 9; });
    Rejects(TEXT("Random beyond range"), [](auto& X) { X.Triggers[0].Actions[1].AmountExpression.Left.MaxValue = 2000000; });
    Rejects(TEXT("Missing placeholder variable"), [](auto& X) { X.Triggers[0].Actions[2].Text = TEXT("{nope}"); });
    Rejects(TEXT("Condition variable with left expression"), [](auto& X) { X.Triggers[1].Conditions[0].Variable = TEXT("gold"); });
    Rejects(TEXT("Condition without left side"), [](auto& X) { X.Triggers[1].Conditions[0].LeftExpression = FAkUGCRpgExpression(); });
    Rejects(TEXT("Triggering unit unavailable on GameStart"), [](auto& X) { X.Triggers[1].Event = EAkUGCRpgEventType::GameStart; X.Triggers[1].EventKey = NAME_None; });
    Rejects(TEXT("Unit action without unit on Timer"), [](auto& X) { X.Triggers = { Timer(TEXT("t"), 1, false, { Action(EAkUGCRpgActionType::KillUnit) }) }; });
    Rejects(TEXT("Kill with amount"), [](auto& X) { X.Triggers = { Trigger(TEXT("k"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAkUGCRpgActionType::KillUnit, TEXT("wolf_1"), 1) }) }; });
    Rejects(TEXT("Toggle missing trigger"), [](auto& X) { X.Triggers[0].Actions.Add(Action(EAkUGCRpgActionType::DisableTrigger, TEXT("ghost"))); });
    Rejects(TEXT("Damage beyond cap"), [](auto& X) { X.Triggers[0].Actions.Add(Action(EAkUGCRpgActionType::DamageUnit, TEXT("wolf_1"), 100001)); });
    FAkUGCRpgDocument Out;
    TestFalse(TEXT("Unknown operand enum"), FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("\"Random\""), TEXT("\"random\""), ESearchCase::CaseSensitive), Out, &Error));
    TestFalse(TEXT("Unknown expression field"), FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("\"amountExpression\""), TEXT("\"amountExpr\""), ESearchCase::CaseSensitive), Out, &Error));
    {
        FString Classic; FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
        TSharedPtr<FJsonObject> Root;
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Classic), Root);
        const auto Literal = []()
        {
            auto O = MakeShared<FJsonObject>(); O->SetStringField(TEXT("type"), TEXT("Literal"));
            O->SetNumberField(TEXT("value"), 0); O->SetNumberField(TEXT("maxValue"), 0); O->SetStringField(TEXT("key"), TEXT("")); return O;
        };
        auto UnusedExpr = MakeShared<FJsonObject>();
        UnusedExpr->SetObjectField(TEXT("left"), Literal()); UnusedExpr->SetStringField(TEXT("operator"), TEXT("None"));
        UnusedExpr->SetObjectField(TEXT("right"), Literal());
        Root->GetArrayField(TEXT("triggers"))[0]->AsObject()->GetArrayField(TEXT("actions"))[1]->AsObject()->SetObjectField(TEXT("amountExpression"), UnusedExpr);
        FString Edited; FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Edited));
        TestFalse(TEXT("Explicit unused expression rejected"), FAkUGCRpgDocumentCodec::FromJson(Edited, Out, &Error));
        TestTrue(TEXT("Diagnosis names the field"), Error.Contains(TEXT("amountExpression")));
    }

    // Arithmetic failures roll the whole command back.
    const auto Rollback = [&](const TCHAR* What, FAkUGCRpgExpression X, int32 Bounty)
    {
        auto Doc = Base(); Doc.Variables.Last(2).InitialValue = Bounty;
        Doc.Triggers = { Trigger(TEXT("math"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
            { Action(EAkUGCRpgActionType::GiveItem, TEXT("token"), 1), ExprAction(EAkUGCRpgActionType::SetVariable, TEXT("gold"), X) }) };
        FAkUGCRpgRuntime M;
        if (!M.Load(Doc, &Error) || !M.Start(&Error)) { AddError(Error); return; }
        TestFalse(What, Interact(M, Error));
        TestEqual(TEXT("No partial reward"), M.GetSnapshot().Inventory.FindRef(TEXT("token")), 0);
    };
    Rollback(TEXT("Divide by zero"), Expr(Operand(EOp::Literal, NAME_None, 10), EA::Divide, Operand(EOp::Variable, TEXT("bounty"))), 0);
    Rollback(TEXT("Modulo by zero"), Expr(Operand(EOp::Literal, NAME_None, 10), EA::Modulo, Operand(EOp::Variable, TEXT("bounty"))), 0);
    Rollback(TEXT("Multiply overflow"), Expr(Operand(EOp::Variable, TEXT("bounty")), EA::Multiply, Operand(EOp::Variable, TEXT("bounty"))), 100000);
    Rollback(TEXT("MIN / -1 overflow"), Expr(Operand(EOp::Variable, TEXT("bounty")), EA::Divide, Operand(EOp::Literal, NAME_None, -1)), MIN_int32);

    auto Ops = Base();
    const auto Calc = [&](EA Op, int32 L, int32 Rv)
    {
        Ops.Triggers = { Trigger(TEXT("calc"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
            { ExprAction(EAkUGCRpgActionType::SetVariable, TEXT("gold"), Expr(Operand(EOp::Literal, NAME_None, L), Op, Operand(EOp::Literal, NAME_None, Rv))) }) };
        FAkUGCRpgRuntime M; M.Load(Ops, &Error); M.Start(&Error); Interact(M, Error);
        return M.GetSnapshot().Variables.FindRef(TEXT("gold"));
    };
    TestEqual(TEXT("Subtract"), Calc(EA::Subtract, 3, 10), -7);
    TestEqual(TEXT("Divide truncates toward zero"), Calc(EA::Divide, -7, 2), -3);
    TestEqual(TEXT("Modulo sign follows dividend"), Calc(EA::Modulo, -7, 3), -1);
    TestEqual(TEXT("Min"), Calc(EA::Min, 4, -2), -2);
    TestEqual(TEXT("Max"), Calc(EA::Max, 4, -2), 4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUnitActionsTest, "AkUGC.Core.Rpg.UnitActionsAndTriggerControl",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUnitActionsTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgExpressionTestsPrivate;
    using EAT = EAkUGCRpgActionType;
    FString Error;
    FAkUGCRpgRuntime R;

    // Action kills emit UnitKilled immediately and expose the killed unit as the triggering unit.
    auto D = Base();
    D.Triggers = {
        Trigger(TEXT("smite"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
            { Action(EAT::KillUnit, TEXT("wolf_1")), Action(EAT::DamageUnit, TEXT("wolf_2"), 1000), Action(EAT::DamageUnit, TEXT("wolf_3"), 45) }),
        Trigger(TEXT("count"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"),
            { Action(EAT::AddVariable, TEXT("kills"), 1), Action(EAT::Message, NAME_None, 0, TEXT("击杀 {kills}")) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Smite"), Interact(R, Error));
    auto S = R.GetSnapshot();
    TestEqual(TEXT("Nested UnitKilled per action kill"), S.Variables.FindRef(TEXT("kills")), 2);
    TestEqual(TEXT("Kill counter"), S.KillCount, 2);
    TestEqual(TEXT("Nested message order"), S.Messages.Last(), FString(TEXT("击杀 2")));
    TestEqual(TEXT("Nonlethal action damage"), Unit(S, TEXT("wolf_3"))->CurrentHealth, 45.0);
    TestTrue(TEXT("Dead unit actions are no-ops"), Interact(R, Error));
    TestEqual(TEXT("Dead units not killed twice"), R.GetSnapshot().KillCount, 3);
    TestEqual(TEXT("Second damage kills wolf_3"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 3);

    // Revive restores authored spawn, full health, without counting as a region enter.
    D.Triggers = {
        Trigger(TEXT("respawn"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"), { Action(EAT::ReviveUnit) }),
        Trigger(TEXT("enter"), EAkUGCRpgEventType::RegionEnter, TEXT("forest"), { Action(EAT::AddVariable, TEXT("gold"), 1) }),
        Trigger(TEXT("heal"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::HealUnit, TEXT("hero"), 30) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Wolf moves away"), R.Move(TEXT("wolf_1"), FVector(5000, 0, 0), &Error));
    TestTrue(TEXT("Kill triggers immediate revive"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 90, &Error));
    S = R.GetSnapshot();
    TestTrue(TEXT("Revived alive at spawn with full health"), Unit(S, TEXT("wolf_1"))->bAlive
        && Unit(S, TEXT("wolf_1"))->Location == FVector(900, -300, 0) && Unit(S, TEXT("wolf_1"))->CurrentHealth == 90.0);
    TestEqual(TEXT("Kill still counted"), S.KillCount, 1);
    R.Damage(TEXT("quest_giver"), TEXT("hero"), 100, &Error);
    TestTrue(TEXT("Heal"), Interact(R, Error));
    TestEqual(TEXT("Heal adds"), Unit(R.GetSnapshot(), TEXT("hero"))->CurrentHealth, 230.0);
    for (int32 I = 0; I < 5; ++I) { Interact(R, Error); }
    TestEqual(TEXT("Heal clamps to max"), Unit(R.GetSnapshot(), TEXT("hero"))->CurrentHealth, 300.0);

    // Self-reviving kill loops hit the nesting cap and roll back entirely.
    D.Triggers = { Trigger(TEXT("loop"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"),
        { Action(EAT::AddVariable, TEXT("gold"), 1), Action(EAT::ReviveUnit), Action(EAT::KillUnit) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Infinite kill chain rejected"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 90, &Error));
    TestTrue(TEXT("Depth diagnosis"), Error.Contains(TEXT("depth")));
    S = R.GetSnapshot();
    TestTrue(TEXT("Chain rollback"), Unit(S, TEXT("wolf_1"))->bAlive && Unit(S, TEXT("wolf_1"))->CurrentHealth == 90.0
        && S.KillCount == 0 && S.Variables.FindRef(TEXT("gold")) == 0);

    // One-shot via DisableTrigger; timers enabled and disabled by actions.
    D.Triggers = {
        Trigger(TEXT("once"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
            { Action(EAT::AddVariable, TEXT("gold"), 10), Action(EAT::DisableTrigger, TEXT("once")), Action(EAT::EnableTrigger, TEXT("pulse")) }),
        Timer(TEXT("pulse"), 1.0, true, { Action(EAT::AddVariable, TEXT("ticks"), 1) }),
        Timer(TEXT("self_stop"), 0.5, true, { Action(EAT::AddVariable, TEXT("roll"), 1), Action(EAT::DisableTrigger, TEXT("self_stop")) }),
        Trigger(TEXT("stop"), EAkUGCRpgEventType::RegionEnter, TEXT("forest"), { Action(EAT::DisableTrigger, TEXT("pulse")) }) };
    D.Triggers[1].bEnabled = false;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    R.AdvanceTime(2.0, &Error);
    S = R.GetSnapshot();
    TestEqual(TEXT("Disabled timer idle"), S.Variables.FindRef(TEXT("ticks")), 0);
    TestEqual(TEXT("Self-disabling timer fires once"), S.Variables.FindRef(TEXT("roll")), 1);
    Interact(R, Error); Interact(R, Error);
    TestEqual(TEXT("Self-disabled trigger runs once"), R.GetSnapshot().Variables.FindRef(TEXT("gold")), 10);
    R.AdvanceTime(0.5, &Error);
    TestEqual(TEXT("Enabled timer counts from enable time"), R.GetSnapshot().Variables.FindRef(TEXT("ticks")), 0);
    R.AdvanceTime(2.5, &Error);
    TestEqual(TEXT("Enabled timer fires"), R.GetSnapshot().Variables.FindRef(TEXT("ticks")), 3);
    TestTrue(TEXT("Enter region"), R.Move(TEXT("hero"), FVector(900, 0, 0), &Error));
    R.AdvanceTime(5, &Error);
    TestEqual(TEXT("Disabled timer stops"), R.GetSnapshot().Variables.FindRef(TEXT("ticks")), 3);
    TestTrue(TEXT("Disabled state is snapshot state"), R.GetSnapshot().DisabledTriggers.Contains(TEXT("pulse")));

    // RemoveItem clamps; AliveUnits and KillCount operands.
    D.Triggers = {
        Trigger(TEXT("trade"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
            { Action(EAT::GiveItem, TEXT("token"), 2), Action(EAT::RemoveItem, TEXT("token"), 5) }),
        Trigger(TEXT("census"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"), {
            ExprAction(EAT::SetVariable, TEXT("bounty"), Expr(Operand(EAkUGCRpgOperandType::AliveUnits, TEXT("gnoll")))),
            ExprAction(EAT::SetVariable, TEXT("roll"), Expr(Operand(EAkUGCRpgOperandType::KillCount))) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    Interact(R, Error);
    TestEqual(TEXT("Remove clamps at zero"), R.GetSnapshot().Inventory.FindRef(TEXT("token")), 0);
    R.Damage(TEXT("hero"), TEXT("wolf_1"), 90, &Error);
    TestEqual(TEXT("Alive census"), R.GetSnapshot().Variables.FindRef(TEXT("bounty")), 2);
    TestEqual(TEXT("Kill count operand"), R.GetSnapshot().Variables.FindRef(TEXT("roll")), 1);

    // EnableTrigger restarts a one-shot timer that has already fired.
    D.Triggers = {
        Trigger(TEXT("arm"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::EnableTrigger, TEXT("fuse")) }),
        Timer(TEXT("fuse"), 2.0, false, { Action(EAT::AddVariable, TEXT("ticks"), 1) }) };
    D.Triggers[1].bEnabled = false;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    Interact(R, Error); R.AdvanceTime(3, &Error);
    TestEqual(TEXT("Armed one-shot fires once"), R.GetSnapshot().Variables.FindRef(TEXT("ticks")), 1);
    Interact(R, Error); R.AdvanceTime(1, &Error);
    TestEqual(TEXT("Re-armed one-shot counts from re-arm"), R.GetSnapshot().Variables.FindRef(TEXT("ticks")), 1);
    R.AdvanceTime(1, &Error);
    TestEqual(TEXT("Re-armed one-shot fires again"), R.GetSnapshot().Variables.FindRef(TEXT("ticks")), 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgBountyHuntExampleTest, "AkUGC.Core.Rpg.BountyHuntExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgBountyHuntExampleTest::RunTest(const FString& Parameters)
{
    FString Error, Json;
    FAkUGCRpgDocument D;
    const FString Path = FPaths::ProjectContentDir() / TEXT("Rpg/Examples/BountyHunt.json");
    if (!AkUGCInputBudget::LoadTextFile(Path, AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG example"), Json, &Error)
        || !FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error)) { AddError(Error); return false; }
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto Var = [&R](const TCHAR* Id) { return R.GetSnapshot().Variables.FindRef(Id); };
    const int32 Bounty = Var(TEXT("bounty"));
    TestTrue(TEXT("Random opening bounty"), Bounty >= 20 && Bounty <= 40);
    TestTrue(TEXT("Enter camp"), R.Move(TEXT("hero"), FVector(450, 0, 0), &Error));
    const int32 Hp = Var(TEXT("hero_hp"));
    TestTrue(TEXT("Ambush damage within authored range"), Hp >= 240 && Hp <= 280);
    int32 ExpectedGold = 0;
    for (int32 Wave = 0; Wave < 3; ++Wave)
    {
        ExpectedGold += 3 * (Bounty + 10 * Wave);
        for (const TCHAR* Gnoll : { TEXT("gnoll_1"), TEXT("gnoll_2"), TEXT("gnoll_3") })
        {
            TestTrue(TEXT("Hunt gnoll"), R.Damage(TEXT("hero"), Gnoll, 90, &Error));
        }
        TestEqual(TEXT("Gold follows escalating bounty"), Var(TEXT("gold")), ExpectedGold);
        if (Wave < 2)
        {
            TestTrue(TEXT("Countdown not instant"), R.AdvanceTime(7.5, &Error) && !R.GetSnapshot().Units[2].bAlive);
            TestTrue(TEXT("Regroup after 8 seconds"), R.AdvanceTime(0.5, &Error) && R.GetSnapshot().Units[2].bAlive);
        }
    }
    TestEqual(TEXT("Hunt complete"), Var(TEXT("wave")), 3);
    TestEqual(TEXT("Nine kills"), Var(TEXT("hunted")), 9);
    R.AdvanceTime(10, &Error);
    TestFalse(TEXT("No regroup after completion"), R.GetSnapshot().Units[2].bAlive);
    TestTrue(TEXT("Sell pelts and buy potion"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("keeper"), TEXT("hero"), &Error));
    TestEqual(TEXT("Pelts sold"), R.GetSnapshot().Inventory.FindRef(TEXT("pelt")), 0);
    TestEqual(TEXT("Pelt income minus potion"), Var(TEXT("gold")), ExpectedGold + 9 * 15 - 60);
    TestEqual(TEXT("Potion heals hero to max"), Var(TEXT("hero_hp")), 300);
    TestTrue(TEXT("Completion message"), R.GetSnapshot().Messages.ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("狩猎完成")); }));
    return true;
}
#endif
