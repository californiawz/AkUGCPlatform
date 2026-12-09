#include "Misc/AutomationTest.h"

#include "Dom/JsonObject.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Validation/AkUGCInputBudget.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace AkUGCRpgTestsPrivate
{
    FAkUGCRpgAction Action(EAkUGCRpgActionType Type, FName Key = NAME_None, int32 Amount = 0, const TCHAR* Text = TEXT(""))
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; A.Text = Text; return A;
    }

    FAkUGCRpgTriggerDefinition Trigger(FName Id, EAkUGCRpgEventType Event, FName Key, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event;
        T.EventKey = Key; T.Actions = MoveTemp(Actions); return T;
    }

    bool Same(const FAkUGCRpgSnapshot& A, const FAkUGCRpgSnapshot& B)
    {
        if (!A.Variables.OrderIndependentCompareEqual(B.Variables)
            || !A.Inventory.OrderIndependentCompareEqual(B.Inventory) || A.Messages.Num() != B.Messages.Num()
            || A.ExecutedActions != B.ExecutedActions || A.KillCount != B.KillCount
            || A.bStarted != B.bStarted || A.Units.Num() != B.Units.Num()
            || A.ElapsedGameSeconds != B.ElapsedGameSeconds || A.TimerFirings != B.TimerFirings) { return false; }
        for (int32 Index = 0; Index < A.Messages.Num(); ++Index)
        {
            if (!A.Messages[Index].Equals(B.Messages[Index], ESearchCase::CaseSensitive)) { return false; }
        }
        for (int32 Index = 0; Index < A.Units.Num(); ++Index)
        {
            const auto& X = A.Units[Index]; const auto& Y = B.Units[Index];
            if (X.Id != Y.Id || X.UnitId != Y.UnitId || X.Location != Y.Location
                || X.CurrentHealth != Y.CurrentHealth || X.MaximumHealth != Y.MaximumHealth || X.bAlive != Y.bAlive) { return false; }
        }
        return true;
    }

    int32 Variable(const FAkUGCRpgRuntime& Runtime, FName Id)
    {
        const auto S = Runtime.GetSnapshot(); const int32* Value = S.Variables.Find(Id);
        return Value ? *Value : MIN_int32;
    }

    int32 Inventory(const FAkUGCRpgRuntime& Runtime, FName Id)
    {
        const auto S = Runtime.GetSnapshot(); const int32* Value = S.Inventory.Find(Id);
        return Value ? *Value : MIN_int32;
    }

    FString Export(const TSharedPtr<FJsonObject>& Root)
    {
        FString Json;
        FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
        return Json;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgCodecRoundTripAndValidationTest,
    "AkUGC.Core.Rpg.CodecRoundTripAndValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCRpgCodecRoundTripAndValidationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTestsPrivate;
    const FAkUGCRpgDocument Example = FAkUGCRpgDocumentCodec::CreateExample();
    FString Json, Error;
    if (!TestTrue(TEXT("Example validates"), FAkUGCRpgDocumentCodec::Validate(Example, &Error))
        || !TestTrue(TEXT("Example serializes"), FAkUGCRpgDocumentCodec::ToJson(Example, Json, &Error))) { AddError(Error); return false; }
    FAkUGCRpgDocument Restored;
    if (!TestTrue(TEXT("Example imports"), FAkUGCRpgDocumentCodec::FromJson(Json, Restored, &Error))) { AddError(Error); return false; }
    FString RoundTrip;
    TestTrue(TEXT("Restored serializes"), FAkUGCRpgDocumentCodec::ToJson(Restored, RoundTrip, &Error));
    TestTrue(TEXT("Stable complete JSON round trip"), RoundTrip.Equals(Json, ESearchCase::CaseSensitive));
    TestEqual(TEXT("Independent schema"), Restored.SchemaVersion, 1);
    TestTrue(TEXT("Chinese display name"), Restored.DisplayName.Equals(Example.DisplayName, ESearchCase::CaseSensitive));
    FAkUGCRpgSnapshot ExactSnapshot;
    ExactSnapshot.Messages.Add(TEXT("Reward"));
    auto ChangedMessage = ExactSnapshot;
    ChangedMessage.Messages[0] = TEXT("reward");
    TestFalse(TEXT("Snapshot message comparison detects case-only mutation"), Same(ExactSnapshot, ChangedMessage));
    TestEqual(TEXT("Entity count"), Restored.Entities.Num(), 5);
    TestEqual(TEXT("Authored condition target"), Restored.Triggers[2].Conditions[1].Value, 3);
    TestEqual(TEXT("Authored reward"), Restored.Triggers[3].Actions[1].Amount, 100);

    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root)) { return false; }
    Root->SetStringField(TEXT("nativeScript"), TEXT("forbidden"));
    TestFalse(TEXT("Unknown root field"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    Root->RemoveField(TEXT("nativeScript"));
    Root->RemoveField(TEXT("schemaVersion"));
    TestFalse(TEXT("Missing required field"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    Root->SetNumberField(TEXT("schemaVersion"), 1.5);
    TestFalse(TEXT("Fractional int rejected"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    Root->SetNumberField(TEXT("schemaVersion"), 2147483648.0);
    TestFalse(TEXT("Out of range int rejected before cast"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    Root->SetStringField(TEXT("schemaVersion"), TEXT("1"));
    TestFalse(TEXT("String int rejected"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    Root->SetNumberField(TEXT("schemaVersion"), 2);
    TestFalse(TEXT("Future schema rejected"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    TestFalse(TEXT("Field casing rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("\"displayName\""), TEXT("\"DisplayName\""), ESearchCase::CaseSensitive), Restored, &Error));
    TestFalse(TEXT("Duplicate field rejected"), FAkUGCRpgDocumentCodec::FromJson(
        TEXT("{\"schemaVersion\":1,") + Json.RightChop(1), Restored, &Error));
    TestFalse(TEXT("Escaped duplicate field rejected"), FAkUGCRpgDocumentCodec::FromJson(
        TEXT("{\"schema\\u0056ersion\":1,") + Json.RightChop(1), Restored, &Error));
    TestFalse(TEXT("Enum string is exact"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("Friendly"), TEXT("friendly"), ESearchCase::CaseSensitive), Restored, &Error));
    TestFalse(TEXT("Unknown enum rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("GiveItem"), TEXT("NativeCall"), ESearchCase::CaseSensitive), Restored, &Error));
    // Cover nested schema names, all enum families, and both DOM insertion orders for aliases.
    for (const TCHAR* FieldName : { TEXT("schemaVersion"), TEXT("faction"), TEXT("event"), TEXT("operator"), TEXT("type"), TEXT("bEnabled"), TEXT("x") })
    {
        const FString Canonical(FieldName);
        const FString Mutated = Json.Replace(*(TEXT("\"") + Canonical + TEXT("\"")),
            *(TEXT("\"") + Canonical.ToUpper() + TEXT("\"")), ESearchCase::CaseSensitive);
        TestFalse(*FString::Printf(TEXT("Exact schema field %s"), FieldName),
            FAkUGCRpgDocumentCodec::FromJson(Mutated, Restored, &Error));
    }
    for (const TCHAR* EnumName : { TEXT("Friendly"), TEXT("Hostile"), TEXT("Neutral"), TEXT("Interact"), TEXT("UnitKilled"),
        TEXT("Equal"), TEXT("GreaterOrEqual"), TEXT("SetVariable"), TEXT("AddVariable"), TEXT("GiveItem"), TEXT("Message") })
    {
        TestFalse(*FString::Printf(TEXT("Exact enum value %s"), EnumName), FAkUGCRpgDocumentCodec::FromJson(
            Json.Replace(EnumName, *FString(EnumName).ToLower(), ESearchCase::CaseSensitive), Restored, &Error));
    }
    TestFalse(TEXT("Case-variant duplicate before canonical field"), FAkUGCRpgDocumentCodec::FromJson(
        TEXT("{\"SchemaVersion\":1,") + Json.RightChop(1), Restored, &Error));
    TestFalse(TEXT("Case-variant duplicate after canonical field"), FAkUGCRpgDocumentCodec::FromJson(
        Json.LeftChop(1) + TEXT(",\"SchemaVersion\":1}"), Restored, &Error));
    // DOM mutations are independent of pretty-printer whitespace.
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root)) { return false; }
    const auto Entity = Root->GetArrayField(TEXT("entities"))[0]->AsObject();
    Entity->SetStringField(TEXT("unitId"), TEXT("missing"));
    TestFalse(TEXT("DOM missing reference"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    Entity->SetStringField(TEXT("unitId"), TEXT("hero_unit"));
    Entity->GetObjectField(TEXT("location"))->SetNumberField(TEXT("unexpected"), 0);
    TestFalse(TEXT("Unknown nested vector field"), FAkUGCRpgDocumentCodec::FromJson(Export(Root), Restored, &Error));
    FString Preserved;
    FAkUGCRpgDocumentCodec::ToJson(Restored, Preserved, &Error);
    TestTrue(TEXT("All failed imports preserve accepted output"), Preserved.Equals(Json, ESearchCase::CaseSensitive));

    FString Deep;
    for (int32 Index = 0; Index <= AkUGCInputBudget::MaxJsonDepth; ++Index) { Deep += TEXT("["); }
    Deep += TEXT("0");
    for (int32 Index = 0; Index <= AkUGCInputBudget::MaxJsonDepth; ++Index) { Deep += TEXT("]"); }
    TestFalse(TEXT("Depth budget"), FAkUGCRpgDocumentCodec::FromJson(Deep, Restored, &Error));
    TestTrue(TEXT("Depth diagnosis"), Error.Contains(TEXT("nesting budget")));
    TestFalse(TEXT("1 MiB byte budget"), FAkUGCRpgDocumentCodec::FromJson(
        FString::ChrN(static_cast<int32>(AkUGCRpgLimits::MaxJsonBytes + 1), TEXT('x')), Restored, &Error));
    TestTrue(TEXT("Byte diagnosis"), Error.Contains(TEXT("UTF-8 bytes")));
    FString Tokens = TEXT("[");
    for (int32 Index = 0; Index < AkUGCInputBudget::MaxJsonTokens; ++Index) { Tokens += Index ? TEXT(",0") : TEXT("0"); }
    Tokens += TEXT("]");
    TestFalse(TEXT("Token budget"), FAkUGCRpgDocumentCodec::FromJson(Tokens, Restored, &Error));
    TestTrue(TEXT("Token diagnosis"), Error.Contains(TEXT("token budget")));

    auto Bad = Example;
    Bad.Entities[0].UnitId = TEXT("missing");
    TestFalse(TEXT("Native missing ref"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    FString Out = TEXT("unchanged");
    TestFalse(TEXT("Invalid export fails"), FAkUGCRpgDocumentCodec::ToJson(Bad, Out, &Error));
    TestEqual(TEXT("Invalid export preserves output"), Out, FString(TEXT("unchanged")));
    Bad = Example; Bad.Items[0].Id = TEXT("HERO");
    TestFalse(TEXT("IDs globally unique and case insensitive"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Entities[0].Id = NAME_None;
    TestFalse(TEXT("None ID rejected"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Units[0].Faction = static_cast<EAkUGCRpgFaction>(255);
    TestFalse(TEXT("Native unknown faction"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers[0].Conditions[0].Operator = static_cast<EAkUGCRpgConditionOperator>(255);
    TestFalse(TEXT("Native unknown operator"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Units[0].MaxHealth = std::numeric_limits<double>::quiet_NaN();
    TestFalse(TEXT("Nonfinite health"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Units[0].AttackRange = 9.0;
    TestFalse(TEXT("Range bound"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Regions[0].Extent.X = -1.0;
    TestFalse(TEXT("Negative region extent"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers[3].Actions[0].Amount = -1;
    TestFalse(TEXT("Negative inventory award"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers[0].EventKey = TEXT("gnoll");
    TestFalse(TEXT("Interact requires entity ID"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers[1].EventKey = TEXT("wolf_1");
    TestFalse(TEXT("UnitKilled requires unit definition ID"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers[0].Event = EAkUGCRpgEventType::RegionEnter;
    TestFalse(TEXT("RegionEnter requires region ID"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Entities.SetNum(AkUGCRpgLimits::MaxEntities + 1);
    TestFalse(TEXT("Entity budget"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers[0].Conditions.SetNum(AkUGCRpgLimits::MaxConditionsPerTrigger + 1);
    TestFalse(TEXT("Condition budget"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers[0].Actions.SetNum(AkUGCRpgLimits::MaxActionsPerTrigger + 1);
    TestFalse(TEXT("Action budget"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = Example; Bad.Triggers.Reset();
    for (int32 Index = 0; Index < 128; ++Index)
    {
        auto T = Trigger(FName(*FString::Printf(TEXT("many_%d"), Index)), EAkUGCRpgEventType::GameStart, NAME_None, {});
        for (int32 A = 0; A < 32; ++A) { T.Actions.Add(Action(EAkUGCRpgActionType::AddVariable, TEXT("gold"), 1)); }
        Bad.Triggers.Add(T);
    }
    TestFalse(TEXT("Total operation budget"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    TestTrue(TEXT("Total budget diagnosis"), Error.Contains(TEXT("total operation budget")));
    // Under the operation count, but over 1 MiB after UTF-8 serialization.
    for (auto& T : Bad.Triggers)
    {
        T.Actions.SetNum(4);
        for (auto& A : T.Actions) { A = Action(EAkUGCRpgActionType::Message, NAME_None, 0, *FString::ChrN(1024, TEXT('界'))); }
    }
    TestFalse(TEXT("Native Load document has same UTF-8 budget"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    TestTrue(TEXT("Native wire byte diagnosis"), Error.Contains(TEXT("UTF-8 bytes")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgMechanismsAndRewardsTest,
    "AkUGC.Core.Rpg.MechanismsAndRewards", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCRpgMechanismsAndRewardsTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    auto D = FAkUGCRpgDocumentCodec::CreateExample();
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Accept authored quest"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("Accepted state"), Variable(R, TEXT("quest_state")), 1);
    TestTrue(TEXT("Partial authored damage"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 45.0, &Error));
    TestEqual(TEXT("No kill from partial damage"), R.GetSnapshot().KillCount, 0);
    TestTrue(TEXT("First kill"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 45.0, &Error));
    TestEqual(TEXT("ECA counter"), Variable(R, TEXT("kills")), 1);
    const auto AfterKill = R.GetSnapshot();
    TestFalse(TEXT("Dead target cannot count again"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 90.0, &Error));
    TestTrue(TEXT("Repeat kill preserves state"), Same(AfterKill, R.GetSnapshot()));
    TestEqual(TEXT("Death keeps entity state"), R.GetSnapshot().Units.Num(), 5);
    TestFalse(TEXT("Killed state remains dead"), R.GetSnapshot().Units[2].bAlive);
    TestTrue(TEXT("Second kill"), R.Damage(TEXT("hero"), TEXT("wolf_2"), 90.0, &Error));
    TestEqual(TEXT("Two not enough"), Variable(R, TEXT("quest_state")), 1);
    TestTrue(TEXT("Third kill"), R.Damage(TEXT("hero"), TEXT("wolf_3"), 90.0, &Error));
    TestEqual(TEXT("Later trigger sees counter changed in this event"), Variable(R, TEXT("quest_state")), 2);
    TestTrue(TEXT("Claim authored rewards"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("Token once"), Inventory(R, TEXT("token")), 1);
    TestEqual(TEXT("Gold reward"), Variable(R, TEXT("gold")), 100);
    TestEqual(TEXT("Claimed state"), Variable(R, TEXT("quest_state")), 3);
    const auto Claimed = R.GetSnapshot();
    TestTrue(TEXT("Repeat interaction legal without matching actions"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Repeat reward has no side effects"), Same(Claimed, R.GetSnapshot()));
    TestFalse(TEXT("Duplicate Start rejected"), R.Start(&Error));
    TestTrue(TEXT("Duplicate Start never rewards"), Same(Claimed, R.GetSnapshot()));

    // Change the design, not the algorithm: two kills, 250 gold, custom message.
    D.Triggers[2].Conditions[1].Value = 2;
    D.Triggers[3].Actions[1].Amount = 250;
    D.Triggers[3].Actions[3].Text = TEXT("双目标委托，奖励二百五十金币。");
    FAkUGCRpgRuntime Custom;
    if (!Custom.Load(D, &Error) || !Custom.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Modified quest accept"), Custom.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Modified first kill"), Custom.Damage(TEXT("hero"), TEXT("wolf_1"), 90.0, &Error));
    TestTrue(TEXT("Modified second kill"), Custom.Damage(TEXT("hero"), TEXT("wolf_2"), 90.0, &Error));
    TestEqual(TEXT("Two now sufficient"), Variable(Custom, TEXT("quest_state")), 2);
    TestTrue(TEXT("Modified reward"), Custom.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("250 without runtime change"), Variable(Custom, TEXT("gold")), 250);
    TestEqual(TEXT("Independent first runtime"), Variable(R, TEXT("gold")), 100);
    TestEqual(TEXT("Original authored doc unaffected"), R.GetDocument().Triggers[2].Conditions[1].Value, 3);
    auto Copy = Custom.GetSnapshot(); Copy.Variables.Add(TEXT("gold"), -999);
    TestEqual(TEXT("Snapshot cannot mutate authority"), Variable(Custom, TEXT("gold")), 250);
    TestTrue(TEXT("Load resets run"), Custom.Load(FAkUGCRpgDocumentCodec::CreateExample(), &Error));
    TestFalse(TEXT("Load clears started"), Custom.GetSnapshot().bStarted);
    TestEqual(TEXT("Load clears inventory"), Inventory(Custom, TEXT("token")), 0);
    TestEqual(TEXT("Load clears counters"), Custom.GetSnapshot().KillCount, 0);
    TestEqual(TEXT("Load clears messages"), Custom.GetSnapshot().Messages.Num(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSafetyAndIsolationTest,
    "AkUGC.Core.Rpg.SafetyAndIsolation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCRpgSafetyAndIsolationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    TestFalse(TEXT("Start before Load"), R.Start(&Error));
    TestFalse(TEXT("Damage before Start"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 1.0, &Error));
    auto D = FAkUGCRpgDocumentCodec::CreateExample();
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto Initial = R.GetSnapshot();
    auto Invalid = D; Invalid.Entities[0].UnitId = TEXT("missing");
    TestFalse(TEXT("Invalid Load"), R.Load(Invalid, &Error));
    TestTrue(TEXT("Invalid Load preserves runtime"), Same(Initial, R.GetSnapshot()));
    TestEqual(TEXT("Invalid Load preserves document"), R.GetDocument().Entities[0].UnitId, FName(TEXT("hero_unit")));
    TestFalse(TEXT("Public fake kill denied"), R.Dispatch(EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"), TEXT("hero"), &Error));
    TestFalse(TEXT("Public GameStart denied"), R.Dispatch(EAkUGCRpgEventType::GameStart, NAME_None, TEXT("hero"), &Error));
    TestFalse(TEXT("Unknown public enum denied"), R.Dispatch(static_cast<EAkUGCRpgEventType>(255), TEXT("forest"), TEXT("hero"), &Error));
    TestFalse(TEXT("Hostile cannot Interact"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("wolf_1"), &Error));
    TestFalse(TEXT("Neutral cannot Interact"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("quest_giver"), &Error));
    TestFalse(TEXT("Missing Interact target"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("missing"), TEXT("hero"), &Error));
    TestFalse(TEXT("Missing source"), R.Damage(TEXT("missing"), TEXT("wolf_1"), 1.0, &Error));
    TestFalse(TEXT("Negative damage"), R.Damage(TEXT("hero"), TEXT("wolf_1"), -1.0, &Error));
    TestFalse(TEXT("Huge damage"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 100001.0, &Error));
    TestFalse(TEXT("NaN damage"), R.Damage(TEXT("hero"), TEXT("wolf_1"), std::numeric_limits<double>::quiet_NaN(), &Error));
    TestFalse(TEXT("Infinity move"), R.Move(TEXT("hero"), FVector(std::numeric_limits<double>::infinity(), 0.0, 0.0), &Error));
    TestTrue(TEXT("Invalid inputs preserve entire snapshot"), Same(Initial, R.GetSnapshot()));
    TestTrue(TEXT("Zero damage primitive legal"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 0.0, &Error));
    TestTrue(TEXT("Zero damage has no side effects"), Same(Initial, R.GetSnapshot()));
    TestTrue(TEXT("Primitive damage ignores range/faction/definition damage"), R.Damage(TEXT("quest_giver"), TEXT("hero"), 300.0, &Error));
    if (!TestFalse(TEXT("Hero is dead"), R.GetSnapshot().Units[0].bAlive)) { return false; }
    const auto DeadHero = R.GetSnapshot();
    TestFalse(TEXT("Dead source cannot damage"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 1.0, &Error));
    TestFalse(TEXT("Dead source cannot move"), R.Move(TEXT("hero"), FVector::ZeroVector, &Error));
    TestFalse(TEXT("Dead Friendly cannot Interact"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Dead input checks preserve state"), Same(DeadHero, R.GetSnapshot()));

    // Reward actions preceding an overflowing variable add are also rolled back.
    D.Variables[2].InitialValue = MAX_int32;
    D.Triggers = { Trigger(TEXT("overflow_reward"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Action(EAkUGCRpgActionType::GiveItem, TEXT("token"), 1),
          Action(EAkUGCRpgActionType::Message, NAME_None, 0, TEXT("不能留下此消息")),
          Action(EAkUGCRpgActionType::AddVariable, TEXT("gold"), 1) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto BeforeOverflow = R.GetSnapshot();
    TestFalse(TEXT("Variable overflow fails whole event"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("No partial item/message/counter"), Same(BeforeOverflow, R.GetSnapshot()));
    D.Triggers[0].Actions = { Action(EAkUGCRpgActionType::GiveItem, TEXT("token"), MAX_int32), Action(EAkUGCRpgActionType::GiveItem, TEXT("token"), 1) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto BeforeInventory = R.GetSnapshot();
    TestFalse(TEXT("Inventory overflow"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("No partial inventory"), Same(BeforeInventory, R.GetSnapshot()));
    D.Triggers[0].Event = EAkUGCRpgEventType::GameStart; D.Triggers[0].EventKey = NAME_None;
    if (!R.Load(D, &Error)) { AddError(Error); return false; }
    const auto BeforeStart = R.GetSnapshot();
    TestFalse(TEXT("Start overflow"), R.Start(&Error));
    TestTrue(TEXT("Failed Start remains unstarted with no reward"), Same(BeforeStart, R.GetSnapshot()));
    D.Triggers[0].Event = EAkUGCRpgEventType::UnitKilled; D.Triggers[0].EventKey = TEXT("gnoll");
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto BeforeDamage = R.GetSnapshot();
    TestFalse(TEXT("Death event overflow"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 90.0, &Error));
    TestTrue(TEXT("Death/health/count/rewards all roll back"), Same(BeforeDamage, R.GetSnapshot()));

    D.Triggers = { Trigger(TEXT("once_on_start"), EAkUGCRpgEventType::GameStart, NAME_None,
        { Action(EAkUGCRpgActionType::GiveItem, TEXT("token"), 1) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("GameStart award occurs once"), Inventory(R, TEXT("token")), 1);
    const auto StartedAward = R.GetSnapshot();
    TestFalse(TEXT("GameStart award cannot repeat"), R.Start(&Error));
    TestTrue(TEXT("Duplicate Start preserves awarded snapshot"), Same(StartedAward, R.GetSnapshot()));

    // Lower bound overflow with a valid negative variable delta.
    D.Triggers = { Trigger(TEXT("underflow"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Action(EAkUGCRpgActionType::AddVariable, TEXT("gold"), -1) }) };
    D.Variables[2].InitialValue = MIN_int32;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto BeforeUnderflow = R.GetSnapshot();
    TestFalse(TEXT("Variable underflow"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Underflow rollback"), Same(BeforeUnderflow, R.GetSnapshot()));

    D = FAkUGCRpgDocumentCodec::CreateExample();
    D.Triggers = { Trigger(TEXT("region_visit"), EAkUGCRpgEventType::RegionEnter, TEXT("forest"),
        { Action(EAkUGCRpgActionType::AddVariable, TEXT("gold"), 1) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Initial inside enemies cause no enter"), Variable(R, TEXT("gold")), 0);
    TestFalse(TEXT("Fake region enter outside denied"), R.Dispatch(EAkUGCRpgEventType::RegionEnter, TEXT("forest"), TEXT("hero"), &Error));
    TestTrue(TEXT("Move edge enters boundary"), R.Move(TEXT("hero"), FVector(400.0, 0.0, 0.0), &Error));
    TestEqual(TEXT("First edge"), Variable(R, TEXT("gold")), 1);
    TestTrue(TEXT("Move inside is not edge"), R.Move(TEXT("hero"), FVector(900.0, 0.0, 0.0), &Error));
    TestEqual(TEXT("No tick spam"), Variable(R, TEXT("gold")), 1);
    TestFalse(TEXT("Public replay after Move denied"), R.Dispatch(EAkUGCRpgEventType::RegionEnter, TEXT("forest"), TEXT("hero"), &Error));
    TestTrue(TEXT("Leave region"), R.Move(TEXT("hero"), FVector::ZeroVector, &Error));
    TestTrue(TEXT("Re-enter region"), R.Move(TEXT("hero"), FVector(900.0, 0.0, 0.0), &Error));
    TestEqual(TEXT("Second edge"), Variable(R, TEXT("gold")), 2);
    TestTrue(TEXT("Hostile can leave"), R.Move(TEXT("wolf_1"), FVector::ZeroVector, &Error));
    TestTrue(TEXT("Hostile can enter without Friendly event"), R.Move(TEXT("wolf_1"), FVector(900.0, 0.0, 0.0), &Error));
    TestEqual(TEXT("Hostile move does not award"), Variable(R, TEXT("gold")), 2);
    TestFalse(TEXT("Hostile public region denied"), R.Dispatch(EAkUGCRpgEventType::RegionEnter, TEXT("forest"), TEXT("wolf_1"), &Error));
    D.Entities[0].Location = FVector(900.0, 0.0, 0.0);
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Friendly initially inside no event"), R.Move(TEXT("hero"), FVector(950.0, 0.0, 0.0), &Error));
    TestEqual(TEXT("No starting inside reward"), Variable(R, TEXT("gold")), 0);

    // Many simultaneous regions share one Move budget, not 4096 per region.
    D.Entities[0].Location = FVector::ZeroVector;
    const auto Region = D.Regions[0];
    for (int32 Index = 1; Index < 32; ++Index)
    {
        auto Copy = Region; Copy.Id = FName(*FString::Printf(TEXT("region_%d"), Index)); D.Regions.Add(Copy);
    }
    D.Triggers.Reset();
    for (int32 Index = 0; Index < 128; ++Index)
    {
        D.Triggers.Add(Trigger(FName(*FString::Printf(TEXT("edge_%d"), Index)), EAkUGCRpgEventType::RegionEnter, TEXT("forest"),
            { Action(EAkUGCRpgActionType::AddVariable, TEXT("gold"), 1) }));
    }
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto BeforeMove = R.GetSnapshot();
    TestFalse(TEXT("Multi-region Move budget fails"), R.Move(TEXT("hero"), FVector(900.0, 0.0, 0.0), &Error));
    TestTrue(TEXT("Explicit event budget diagnosis"), Error.Contains(TEXT("operation budget")));
    TestTrue(TEXT("Move position/rewards fully rolled back"), Same(BeforeMove, R.GetSnapshot()));
    TestFalse(TEXT("Failed Move has no forged inside membership"), R.Dispatch(EAkUGCRpgEventType::RegionEnter, TEXT("forest"), TEXT("hero"), &Error));
    TestFalse(TEXT("Retry has same unconsumed edges and fails atomically"), R.Move(TEXT("hero"), FVector(900.0, 0.0, 0.0), &Error));
    TestTrue(TEXT("Retry preserves state"), Same(BeforeMove, R.GetSnapshot()));

    D = FAkUGCRpgDocumentCodec::CreateExample();
    D.Triggers = { Trigger(TEXT("message_ring"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Action(EAkUGCRpgActionType::Message, NAME_None, 0, TEXT("保留最近消息")) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    for (int32 Index = 0; Index < 70; ++Index)
    {
        TestTrue(TEXT("Bounded message dispatch"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    }
    TestEqual(TEXT("Message ring bounded to 64"), R.GetSnapshot().Messages.Num(), 64);
    TestEqual(TEXT("Action telemetry includes dropped old messages"), R.GetSnapshot().ExecutedActions, 70);
    // Disable and ordered state evaluation, including all four operators.
    D.Triggers[0].bEnabled = false;
    D.Triggers.Add(Trigger(TEXT("set_state"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Action(EAkUGCRpgActionType::SetVariable, TEXT("gold"), 5) }));
    auto Follow = Trigger(TEXT("ordered_conditions"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Action(EAkUGCRpgActionType::GiveItem, TEXT("token"), 1) });
    for (EAkUGCRpgConditionOperator Op : { EAkUGCRpgConditionOperator::Equal, EAkUGCRpgConditionOperator::NotEqual,
        EAkUGCRpgConditionOperator::Less, EAkUGCRpgConditionOperator::GreaterOrEqual })
    {
        FAkUGCRpgCondition C; C.Variable = TEXT("gold"); C.Operator = Op;
        C.Value = Op == EAkUGCRpgConditionOperator::NotEqual ? 4 : Op == EAkUGCRpgConditionOperator::Less ? 6 : 5;
        Follow.Conditions.Add(C);
    }
    D.Triggers.Add(Follow);
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Ordered conditions event"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("Disabled trigger no message"), R.GetSnapshot().Messages.Num(), 0);
    TestEqual(TEXT("AND observes preceding trigger state"), Inventory(R, TEXT("token")), 1);
    Follow.Id = TEXT("and_fail"); Follow.Conditions[0].Value = 999; D.Triggers.Add(Follow);
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Failing AND event legal"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("Failing AND trigger does not give second item"), Inventory(R, TEXT("token")), 1);
    return true;
}

#endif
