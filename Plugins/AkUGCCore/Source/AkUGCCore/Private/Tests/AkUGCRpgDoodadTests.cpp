#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgDoodadTestsPrivate
{
    using EAT = EAkUGCRpgActionType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, int32 Amount = 0, FName Target = NAME_None)
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; A.Target = Target; return A;
    }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EAkUGCRpgEventType Event, FName Key, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event; T.EventKey = Key;
        T.Actions = MoveTemp(Actions); return T;
    }
    FAkUGCRpgDoodadDefinition Doodad(FName Id, EAkUGCRpgDoodadKind Kind, FVector Location, int32 Health = 0,
        FName YieldItem = NAME_None, int32 YieldCount = 1)
    {
        FAkUGCRpgDoodadDefinition D; D.Id = Id; D.Kind = Kind; D.Location = Location; D.bBlocking = true;
        D.Health = Health; D.YieldItem = YieldItem; D.YieldCount = YieldCount; return D;
    }
    FAkUGCRpgDocument Base()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset(); return D;
    }
    /** A choppable tree east of the hero, dropping the example's stash item two times. */
    FAkUGCRpgDocument TreeDoc()
    {
        auto D = Base();
        D.Doodads = { Doodad(TEXT("oak"), EAkUGCRpgDoodadKind::Tree, FVector(300.0, 0.0, 0.0), 100, TEXT("token"), 2) };
        return D;
    }
    const FAkUGCRpgDoodadState* DoodadState(const FAkUGCRpgRuntime& R, FName Id)
    {
        const auto& Props = R.GetSnapshot().Doodads;
        const int32 Index = Props.IndexOfByPredicate([Id](const FAkUGCRpgDoodadState& D) { return D.Id == Id; });
        static FAkUGCRpgDoodadState Copy;
        if (Index == INDEX_NONE) { return nullptr; }
        Copy = Props[Index];
        return &Copy;
    }
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name, AkUGCRpgLimits::MaxJsonBytes,
            TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDoodadCodecTest, "AkUGC.Core.Rpg.DoodadHealthValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDoodadCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDoodadTestsPrivate;
    FString Error, Json, Again, Classic;
    FAkUGCRpgDocument Scratch;
    FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
    TestFalse(TEXT("Classic documents omit the new doodad fields"),
        Classic.Contains(TEXT("\"health\"")) || Classic.Contains(TEXT("\"yieldItem\"")) || Classic.Contains(TEXT("\"yieldCount\"")));

    const FAkUGCRpgDocument Source = TreeDoc();
    TestTrue(TEXT("Tree document validates"), FAkUGCRpgDocumentCodec::ToJson(Source, Json, &Error));
    FAkUGCRpgDocument Read;
    TestTrue(TEXT("Doodad health round-trips"), FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error));
    TestTrue(TEXT("Encoded health survives"), Read.Doodads.Num() == 1 && Read.Doodads[0].Health == 100
        && Read.Doodads[0].YieldItem == FName(TEXT("token")) && Read.Doodads[0].YieldCount == 2);
    FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error);
    TestEqual(TEXT("Doodad fields are byte-stable"), Again, Json);

    // yieldCount 1 is the default and must be omitted rather than written.
    FAkUGCRpgDocument Single = Base();
    Single.Doodads = { Doodad(TEXT("pine"), EAkUGCRpgDoodadKind::Tree, FVector(300.0, 0.0, 0.0), 40, TEXT("token")) };
    TestTrue(TEXT("yieldCount 1 encodes"), FAkUGCRpgDocumentCodec::ToJson(Single, Json, &Error));
    TestFalse(TEXT("yieldCount 1 is omitted"), Json.Contains(TEXT("\"yieldCount\"")));
    TestTrue(TEXT("Explicit default yieldCount is rejected"),
        !FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("\"yieldItem\": \"token\""), TEXT("\"yieldItem\": \"token\", \"yieldCount\": 1")), Scratch, &Error));
    Error.Reset();
    // A yield without health describes an indestructible prop that drops loot: not a legal document.
    TestTrue(TEXT("Yield without health is rejected"),
        !FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("\"health\": 40,"), TEXT("")), Scratch, &Error));
    Error.Reset();
    TestTrue(TEXT("Fractional health is rejected"),
        !FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("\"health\": 40"), TEXT("\"health\": 40.5")), Scratch, &Error));
    Error.Reset();
    TestTrue(TEXT("Health above the limit is rejected"),
        !FAkUGCRpgDocumentCodec::FromJson(Json.Replace(TEXT("\"health\": 40"), TEXT("\"health\": 5001")), Scratch, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDoodadHarvestTest, "AkUGC.Core.Rpg.DoodadHarvest",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDoodadHarvestTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDoodadTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    TestTrue(TEXT("Load"), R.Load(TreeDoc(), &Error));
    TestTrue(TEXT("Start"), R.Start(&Error));
    const auto* Loaded = DoodadState(R, TEXT("oak"));
    TestTrue(TEXT("Runtime mirrors authored health"), Loaded && Loaded->Health == 100 && !Loaded->bDestroyed);

    TestFalse(TEXT("Damage above the limit is refused"), R.DamageDoodad(TEXT("oak"), 100001.0, TEXT("hero"), &Error));
    Error.Reset();
    TestFalse(TEXT("Unregistered props are refused"), R.DamageDoodad(TEXT("ghost"), 10.0, TEXT("hero"), &Error));
    Error.Reset();
    TestFalse(TEXT("Environment damage needs no source"), !R.DamageDoodad(TEXT("oak"), 40.0, NAME_None, &Error));
    const auto* Chipped = DoodadState(R, TEXT("oak"));
    TestTrue(TEXT("Non-lethal damage only chips"), Chipped && Chipped->Health == 60 && !Chipped->bDestroyed);
    TestTrue(TEXT("No loot before the prop breaks"), R.GetSnapshot().GroundItems.IsEmpty());

    // 60 remaining: this hit breaks it, drops two items and raises DoodadDestroyed exactly once.
    FAkUGCRpgDocument Doc = TreeDoc();
    Doc.Triggers = { Trigger(TEXT("chop"), EAkUGCRpgEventType::DoodadDestroyed, TEXT("oak"),
        { Action(EAT::AddVariable, TEXT("kills"), 1) }) };
    if (!R.Load(Doc, &Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Start with trigger"), R.Start(&Error));
    TestTrue(TEXT("Lethal hit succeeds"), R.DamageDoodad(TEXT("oak"), 100.0, TEXT("hero"), &Error));
    const auto* Broken = DoodadState(R, TEXT("oak"));
    TestTrue(TEXT("Prop is destroyed"), Broken && Broken->bDestroyed && Broken->Health == 0);
    TestEqual(TEXT("Yield drops one item per count"), R.GetSnapshot().GroundItems.Num(), 2);
    TestEqual(TEXT("All drops use the authored item"),
        R.GetSnapshot().GroundItems.FilterByPredicate([](const FAkUGCRpgGroundItem& G) { return G.ItemId == FName(TEXT("token")); }).Num(), 2);
    TestEqual(TEXT("DoodadDestroyed raised once"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 1);

    TestTrue(TEXT("Hitting rubble is a no-op"), R.DamageDoodad(TEXT("oak"), 50.0, TEXT("hero"), &Error));
    TestEqual(TEXT("Destroyed props never fire twice"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 1);
    TestEqual(TEXT("Destroyed props never drop twice"), R.GetSnapshot().GroundItems.Num(), 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDoodadBlockingTest, "AkUGC.Core.Rpg.DoodadBlocking",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDoodadBlockingTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDoodadTestsPrivate;
    FString Error;
    FAkUGCRpgDocument Doc = Base();
    // A wall of blocking crates across the hero's path; only the destructible one can be removed.
    Doc.Doodads = {
        Doodad(TEXT("crate_soft"), EAkUGCRpgDoodadKind::Crate, FVector(400.0, 0.0, 0.0), 50),
        Doodad(TEXT("crate_hard"), EAkUGCRpgDoodadKind::Crate, FVector(400.0, 300.0, 0.0))
    };
    TestTrue(TEXT("Blocking is reported by the document"), AkUGCRpgIsBlockedAt(Doc, FVector(400.0, 0.0, 0.0)));
    const TSet<FName> Broken = { TEXT("crate_soft") };
    TestFalse(TEXT("Broken props stop blocking"), AkUGCRpgIsBlockedAt(Doc, FVector(400.0, 0.0, 0.0), nullptr, &Broken));
    TestTrue(TEXT("Other props still block"), AkUGCRpgIsBlockedAt(Doc, FVector(400.0, 300.0, 0.0), nullptr, &Broken));

    FAkUGCRpgRuntime R;
    TestTrue(TEXT("Load"), R.Load(Doc, &Error));
    TestTrue(TEXT("Start"), R.Start(&Error));
    TestFalse(TEXT("Moving onto an intact crate fails"), R.Move(TEXT("hero"), FVector(400.0, 0.0, 0.0), &Error));
    Error.Reset();
    TestTrue(TEXT("Chopping the crate"), R.DamageDoodad(TEXT("crate_soft"), 50.0, TEXT("hero"), &Error));
    TestTrue(TEXT("The cleared cell is walkable"), R.Move(TEXT("hero"), FVector(400.0, 0.0, 0.0), &Error));
    TestFalse(TEXT("Indestructible props refuse damage"), R.DamageDoodad(TEXT("crate_hard"), 10.0, TEXT("hero"), &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDoodadActionTest, "AkUGC.Core.Rpg.DoodadActions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDoodadActionTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDoodadTestsPrivate;
    FString Error;
    FAkUGCRpgDocument Doc = TreeDoc();
    // Interacting with the veteran chops the tree and records its remaining health in a variable.
    FAkUGCRpgTriggerDefinition Chop = Trigger(TEXT("chop"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {});
    Chop.Actions = {
        Action(EAT::DamageDoodad, TEXT("oak"), 30),
        Action(EAT::SetVariable, TEXT("kills"), 0)
    };
    FAkUGCRpgExpression Health;
    Health.Left.Type = EAkUGCRpgOperandType::DoodadHealth; Health.Left.Key = TEXT("oak");
    Chop.Actions[1].AmountExpression = Health;
    Doc.Triggers = { Chop };
    FAkUGCRpgRuntime R;
    if (!R.Load(Doc, &Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Start"), R.Start(&Error));
    TestTrue(TEXT("Interact runs the trigger"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    const auto* Prop = DoodadState(R, TEXT("oak"));
    TestTrue(TEXT("Action damage applies"), Prop && Prop->Health == 70);
    TestEqual(TEXT("DoodadHealth reads live health"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 70);

    // Hitting rubble makes the action fail, which rolls the whole command back.
    FAkUGCRpgDocument Roll = TreeDoc();
    Roll.Triggers = { Trigger(TEXT("smash"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"),
        { Action(EAT::DamageDoodad, TEXT("oak"), 100), Action(EAT::AddVariable, TEXT("kills"), 1) }) };
    if (!R.Load(Roll, &Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Start rollback document"), R.Start(&Error));
    TestTrue(TEXT("First smash fells the tree"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("The command committed"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 1);
    Error.Reset();
    // Rubble is a no-op, not an error, so loops and timers can keep hitting a cleared cell.
    TestTrue(TEXT("DamageDoodad on rubble is a no-op"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("The no-op still runs the rest of the command"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 2);
    TestEqual(TEXT("Rubble never drops twice"), R.GetSnapshot().GroundItems.Num(), 2);

    // Public dispatch cannot fake a destroyed prop.
    Error.Reset();
    TestFalse(TEXT("DoodadDestroyed is not publicly dispatchable"),
        R.Dispatch(EAkUGCRpgEventType::DoodadDestroyed, TEXT("oak"), TEXT("hero"), &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgGatherExampleTest, "AkUGC.Core.Rpg.GatherExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgGatherExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgDoodadTestsPrivate;
    FString Error, Json, Again;
    FAkUGCRpgDocument Example;
    if (!LoadExample(TEXT("GatherRun.json"), Example, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Example re-encodes"), FAkUGCRpgDocumentCodec::ToJson(Example, Json, &Error));
    FAkUGCRpgDocument Reparsed;
    TestTrue(TEXT("Example is byte-stable"), FAkUGCRpgDocumentCodec::FromJson(Json, Reparsed, &Error)
        && FAkUGCRpgDocumentCodec::ToJson(Reparsed, Again, &Error) && Again == Json);
    const auto* Tree = AkUGCRpgFindDoodad(Example, TEXT("tree_a"));
    TestTrue(TEXT("Trees are destructible with a drop"), Tree && Tree->Health == 100 && Tree->YieldItem == FName(TEXT("wood")));

    FAkUGCRpgRuntime R;
    TestTrue(TEXT("Load example"), R.Load(Example, &Error));
    TestTrue(TEXT("Start example"), R.Start(&Error));
    const auto QuestState = [&R]()
    {
        const auto& Quests = R.GetSnapshot().Quests;
        const auto* Quest = Quests.FindByPredicate([](const FAkUGCRpgQuestProgress& Q) { return Q.QuestId == FName(TEXT("gather_wood")); });
        if (!Quest || Quest->Objectives.IsEmpty()) { return -1; }
        return Quest->Objectives[0];
    };
    TestEqual(TEXT("Quest starts empty"), QuestState(), 0);
    for (const TCHAR* Id : { TEXT("tree_a"), TEXT("tree_b"), TEXT("tree_c") })
    {
        TestTrue(FString::Printf(TEXT("Chop %s"), Id), R.DamageDoodad(FName(Id), 200.0, TEXT("hero"), &Error));
    }
    TestEqual(TEXT("Three trees complete the objective"), QuestState(), 3);
    TestTrue(TEXT("Felling drops wood"), R.GetSnapshot().GroundItems.ContainsByPredicate(
        [](const FAkUGCRpgGroundItem& G) { return G.ItemId == FName(TEXT("wood")); }));
    TestEqual(TEXT("Quest reward reached the stash"), R.GetSnapshot().Inventory.FindRef(TEXT("wood")), 2);
    return true;
}
#endif
