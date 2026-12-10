#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgUnitAITestsPrivate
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
    FAkUGCRpgTriggerDefinition OnStart(TArray<FAkUGCRpgAction> Actions)
    {
        return Trigger(TEXT("start"), EAkUGCRpgEventType::GameStart, NAME_None, MoveTemp(Actions));
    }
    FAkUGCRpgDocument Base()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset(); return D;
    }
    const FAkUGCRpgUnitState* Unit(const FAkUGCRpgRuntime& R, FName Id)
    {
        const auto& Units = R.GetSnapshot().Units;
        const int32 Index = Units.IndexOfByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == Id; });
        static FAkUGCRpgUnitState Copy;
        if (Index == INDEX_NONE) { return nullptr; }
        Copy = Units[Index];
        return &Copy;
    }
    bool Run(FAkUGCRpgRuntime& R, double Seconds, FString& Error)
    {
        // World-like small ticks.
        for (double T = 0.0; T < Seconds - 1e-9; T += 0.05) { if (!R.AdvanceTime(0.05, &Error)) { return false; } }
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUnitCodecTest, "AkUGC.Core.Rpg.UnitOrdersValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUnitCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUnitAITestsPrivate;
    FString Error, Json, Again, Classic;
    FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
    TestFalse(TEXT("Classic units omit new fields"), Classic.Contains(TEXT("moveSpeed")) || Classic.Contains(TEXT("acquireRange")) || Classic.Contains(TEXT("\"target\"")));
    auto D = Base();
    D.Units[2].MoveSpeed = 250; D.Units[2].AttackCooldown = 1.5; D.Units[2].AcquireRange = 600;
    D.Triggers = { OnStart({ Action(EAT::CreateUnit, TEXT("gnoll"), 2, TEXT("forest")), Action(EAT::OrderMove, TEXT("wolf_1"), 1, TEXT("quest_giver")),
        Action(EAT::OrderAttack, TEXT("hero"), 0, TEXT("wolf_2")), Action(EAT::OrderStop, TEXT("wolf_3")) }) };
    TestTrue(TEXT("Unit/order document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    FAkUGCRpgDocument Read;
    TestTrue(TEXT("Round trip"), FAkUGCRpgDocumentCodec::ToJson(D, Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error)
        && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestEqual(TEXT("Acquire range persisted"), Read.Units[2].AcquireRange, 600.0);
    TestEqual(TEXT("Target persisted"), Read.Triggers[0].Actions[0].Target, FName(TEXT("forest")));
    FAkUGCRpgDocument Out;
    TestTrue(TEXT("Pretty JSON has the faction pattern"), Classic.Contains(TEXT("\"faction\": \"Hostile\"")));
    TestFalse(TEXT("Explicit default unit field rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Classic.Replace(TEXT("\"faction\": \"Hostile\""), TEXT("\"faction\": \"Hostile\", \"moveSpeed\": 300"), ESearchCase::CaseSensitive), Out, &Error));
    TestTrue(TEXT("Diagnosis names the field"), Error.Contains(TEXT("moveSpeed")));
    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = D; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Negative speed"), [](auto& X) { X.Units[2].MoveSpeed = -1; });
    Rejects(TEXT("Tiny cooldown"), [](auto& X) { X.Units[2].AttackCooldown = 0.01; });
    Rejects(TEXT("Huge acquire"), [](auto& X) { X.Units[2].AcquireRange = 5001; });
    Rejects(TEXT("Spawn zero"), [](auto& X) { X.Triggers[0].Actions[0].Amount = 0; });
    Rejects(TEXT("Spawn seventeen"), [](auto& X) { X.Triggers[0].Actions[0].Amount = 17; });
    Rejects(TEXT("Spawn needs region target"), [](auto& X) { X.Triggers[0].Actions[0].Target = TEXT("hero"); });
    Rejects(TEXT("Move amount is a flag"), [](auto& X) { X.Triggers[0].Actions[1].Amount = 2; });
    Rejects(TEXT("Move target kind"), [](auto& X) { X.Triggers[0].Actions[1].Target = TEXT("gnoll"); });
    Rejects(TEXT("Attack without target on GameStart"), [](auto& X) { X.Triggers[0].Actions[2].Target = NAME_None; });
    Rejects(TEXT("Target on other actions"), [](auto& X) { X.Triggers[0].Actions[3].Target = TEXT("hero"); });
    auto Both = D; Both.Triggers = { Trigger(TEXT("k"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"), { Action(EAT::OrderAttack) }) };
    TestFalse(TEXT("Attacker and target cannot both be the current unit"), FAkUGCRpgDocumentCodec::Validate(Both, &Error));
    Both.Triggers[0].Actions[0].Target = TEXT("hero");
    TestTrue(TEXT("Current unit attacks a named entity"), FAkUGCRpgDocumentCodec::Validate(Both, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUnitSpawnTest, "AkUGC.Core.Rpg.CreateUnitsAndCorpses",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUnitSpawnTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUnitAITestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    auto D = Base();
    D.Triggers = { OnStart({ Action(EAT::CreateUnit, TEXT("gnoll"), 3, TEXT("forest")) }),
        Trigger(TEXT("smite"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::KillUnit, TEXT("gnoll#1")) }) };
    // gnoll#1 is not an authored entity, so smite references must come from loops, not literal keys.
    TestFalse(TEXT("Created IDs are not authorable references"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    D.Triggers[1].Actions = { Action(EAT::ForEachUnitOfType, TEXT("gnoll")), Action(EAT::KillUnit), Action(EAT::End) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    auto S = R.GetSnapshot();
    TestEqual(TEXT("Three created units"), S.Units.Num(), 8);
    const auto* First = Unit(R, TEXT("gnoll#1"));
    TestTrue(TEXT("Deterministic created ID, full health, home at spawn"), First && First->bSpawned && First->CurrentHealth == 90.0 && First->HomeLocation == First->Location);
    TestTrue(TEXT("Spawned inside region"), First && FMath::Abs(First->Location.X - 900) <= 500 && FMath::Abs(First->Location.Y) <= 600);
    FAkUGCRpgRuntime Twin;
    Twin.Load(D, &Error); Twin.Start(&Error);
    TestTrue(TEXT("Same seed, same spawn point"), Unit(Twin, TEXT("gnoll#3"))->Location == Unit(R, TEXT("gnoll#3"))->Location);
    TestTrue(TEXT("Kill all gnolls"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("Six kills"), R.GetSnapshot().KillCount, 6);
    TestTrue(TEXT("Advance below corpse time"), Run(R, 7.9, Error));
    TestEqual(TEXT("Corpses remain briefly"), R.GetSnapshot().Units.Num(), 8);
    TestTrue(TEXT("Advance past corpse time"), Run(R, 0.2, Error));
    TestEqual(TEXT("Created corpses decay, authored units stay"), R.GetSnapshot().Units.Num(), 5);
    TestNotNull(TEXT("Authored corpse stays revivable"), Unit(R, TEXT("wolf_1")));

    // Unit cap is atomic.
    D.Triggers = { OnStart({ Action(EAT::Repeat, NAME_None, 33), Action(EAT::CreateUnit, TEXT("gnoll"), 16, TEXT("forest")), Action(EAT::End) }) };
    if (!R.Load(D, &Error)) { AddError(Error); return false; }
    TestFalse(TEXT("Unit cap"), R.Start(&Error));
    TestTrue(TEXT("Cap diagnosis"), Error.Contains(TEXT("cap")));
    TestEqual(TEXT("Cap rollback"), R.GetSnapshot().Units.Num(), 5);

    // Reviving a created unit before decay returns it to its spawn point.
    D.Triggers = { OnStart({ Action(EAT::CreateUnit, TEXT("gnoll"), 1, TEXT("forest")) }),
        Trigger(TEXT("cycle"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
            Action(EAT::ForEachUnitOfType, TEXT("gnoll")), Action(EAT::KillUnit), Action(EAT::ReviveUnit), Action(EAT::End) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const FVector Home = Unit(R, TEXT("gnoll#1"))->HomeLocation;
    R.Move(TEXT("gnoll#1"), FVector(0, 3000, 0), &Error);
    TestTrue(TEXT("Kill and revive created unit"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Revived at spawn"), Unit(R, TEXT("gnoll#1"))->bAlive && Unit(R, TEXT("gnoll#1"))->Location == Home);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUnitOrderTest, "AkUGC.Core.Rpg.UnitOrdersAndAI",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUnitOrderTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUnitAITestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;

    // Move order: travels at MoveSpeed and stops exactly at the goal; simulated movement raises RegionEnter.
    auto D = Base();
    D.Triggers = { OnStart({ Action(EAT::OrderMove, TEXT("wolf_1"), 0, TEXT("quest_giver")), Action(EAT::OrderMove, TEXT("hero"), 0, TEXT("forest")) }),
        Trigger(TEXT("enter"), EAkUGCRpgEventType::RegionEnter, TEXT("forest"), { Action(EAT::AddVariable, TEXT("gold"), 1) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Two seconds"), Run(R, 2.0, Error));
    const double Covered = FVector::Dist(Unit(R, TEXT("wolf_1"))->Location, FVector(900, -300, 0));
    // Crowd avoidance can bend the first seconds of a march, so "300 cm/s" is a straight-line claim within a few
    // percent rather than an exact 600.
    TestTrue(TEXT("Moves at 300 cm/s"), FMath::IsNearlyEqual(Covered, 600.0, 30.0));
    TestEqual(TEXT("Simulated move enters region once"), R.GetSnapshot().Variables.FindRef(TEXT("gold")), 1);
    TestTrue(TEXT("More time"), Run(R, 3.0, Error));
    // The goal is where the quest giver stands, and two bodies cannot occupy one spot: the wolf stops beside it.
    TestTrue(TEXT("Arrives next to the goal and goes idle"),
        FVector::Dist2D(Unit(R, TEXT("wolf_1"))->Location, FVector(-400, 0, 0)) <= 90.0
        && FVector::Dist2D(Unit(R, TEXT("wolf_1"))->Location, FVector(-400, 0, 0)) >= 60.0
        && Unit(R, TEXT("wolf_1"))->Order == EAkUGCRpgUnitOrder::None);

    // Attack order: approach to range, hit on cooldown, UnitKilled fires inside AdvanceTime, then idle.
    D.Triggers = { OnStart({ Action(EAT::OrderAttack, TEXT("hero"), 0, TEXT("wolf_2")) }),
        Trigger(TEXT("kill"), EAkUGCRpgEventType::UnitKilled, TEXT("gnoll"), { Action(EAT::AddVariable, TEXT("kills"), 1) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Approach"), Run(R, 1.0, Error));
    TestEqual(TEXT("No hit before reaching range"), Unit(R, TEXT("wolf_2"))->CurrentHealth, 90.0);
    TestTrue(TEXT("Reach range"), Run(R, 0.5, Error));
    TestEqual(TEXT("One hit after reaching range"), Unit(R, TEXT("wolf_2"))->CurrentHealth, 45.0);
    TestTrue(TEXT("Stops inside range"), FVector::Dist2D(Unit(R, TEXT("hero"))->Location, FVector(900, 0, 0)) <= 500.0);
    TestTrue(TEXT("Cooldown"), Run(R, 1.0, Error));
    TestEqual(TEXT("Second hit kills; trigger ran"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 1);
    TestEqual(TEXT("Attacker idles after kill"), Unit(R, TEXT("hero"))->Order, EAkUGCRpgUnitOrder::None);

    // Acquisition AI with leash.
    D = Base(); D.Units[2].AcquireRange = 600; D.Units[2].bAutoAcquireIdle = true;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Out of acquire range"), Run(R, 1.0, Error));
    TestEqual(TEXT("Idle while far"), Unit(R, TEXT("wolf_2"))->Order, EAkUGCRpgUnitOrder::None);
    TestTrue(TEXT("Hero walks close"), R.Move(TEXT("hero"), FVector(400, 0, 0), &Error));
    TestTrue(TEXT("Wolves engage"), Run(R, 3.0, Error));
    TestTrue(TEXT("Auto attack order"), Unit(R, TEXT("wolf_2"))->Order == EAkUGCRpgUnitOrder::Attack && Unit(R, TEXT("wolf_2"))->bAutoOrder);
    TestTrue(TEXT("Hero takes damage"), Unit(R, TEXT("hero"))->CurrentHealth < 300.0);
    const FVector Anchor = Unit(R, TEXT("wolf_2"))->LeashAnchor;
    TestTrue(TEXT("Hero flees"), R.Move(TEXT("hero"), FVector(-4000, 0, 0), &Error));
    TestTrue(TEXT("Chase then give up"), Run(R, 12.0, Error));
    // Bodies no longer share a spot: the wolf stands at its anchor unless a neighbour already occupies it.
    TestTrue(TEXT("Leashed back to anchor"), FVector::Dist2D(Unit(R, TEXT("wolf_2"))->Location, Anchor) <= 90.0
        && Unit(R, TEXT("wolf_2"))->Order == EAkUGCRpgUnitOrder::None);

    // Attack-move fights on the way, then resumes toward its goal; Neutral units are not enemies.
    D = Base(); D.Units[2].AcquireRange = 600; D.Units[2].bAutoAcquireIdle = true;
    D.Triggers = { OnStart({ Action(EAT::OrderMove, TEXT("wolf_2"), 1, TEXT("quest_giver")) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("March"), Run(R, 2.0, Error));
    TestTrue(TEXT("Engages hero on the way"), Unit(R, TEXT("wolf_2"))->Order == EAkUGCRpgUnitOrder::Attack && Unit(R, TEXT("wolf_2"))->bAttackMove);
    TestTrue(TEXT("Hero dies"), R.Damage(TEXT("quest_giver"), TEXT("hero"), 300, &Error));
    TestTrue(TEXT("Resume"), Run(R, 6.0, Error));
    TestTrue(TEXT("Resumed and arrived; neutral goal not attacked"),
        FVector::Dist2D(Unit(R, TEXT("wolf_2"))->Location, FVector(-400, 0, 0)) <= 90.0
        && Unit(R, TEXT("quest_giver"))->CurrentHealth == 300.0);

    // Stop clears orders; orders to dead units are no-ops.
    D.Triggers = { OnStart({ Action(EAT::OrderMove, TEXT("wolf_1"), 0, TEXT("quest_giver")) }),
        Trigger(TEXT("halt"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::OrderStop, TEXT("wolf_1")), Action(EAT::OrderMove, TEXT("wolf_3"), 0, TEXT("hero")) }) };
    D.Units[2].AcquireRange = 0;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    R.Damage(TEXT("hero"), TEXT("wolf_3"), 90, &Error);
    TestTrue(TEXT("Halt"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    const FVector Stopped = Unit(R, TEXT("wolf_1"))->Location;
    TestTrue(TEXT("Idle"), Run(R, 1.0, Error));
    TestTrue(TEXT("Stopped unit stays"), Unit(R, TEXT("wolf_1"))->Location == Stopped);
    TestEqual(TEXT("Dead unit ignores order"), Unit(R, TEXT("wolf_3"))->Order, EAkUGCRpgUnitOrder::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAttackCommandTest, "AkUGC.Core.Rpg.AttackCommand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAttackCommandTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUnitAITestsPrivate;
    // A right-click swing is a command, not a client gesture: the rules below are what every peer replays.
    FString Error;
    auto D = Base();
    FAkUGCRpgDoodadDefinition Oak; Oak.Id = TEXT("oak"); Oak.Kind = EAkUGCRpgDoodadKind::Tree;
    Oak.Location = FVector(300.0, 0.0, 0.0); Oak.bBlocking = true; Oak.Health = 40;
    D.Doodads = { Oak };
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }

    TestFalse(TEXT("Reach is the document's range"), R.Attack(TEXT("hero"), TEXT("wolf_2"), &Error));
    TestTrue(TEXT("Out of range is reported"), Error.Contains(TEXT("out of range")));
    TestFalse(TEXT("Neutrals are not valid victims"), R.Attack(TEXT("hero"), TEXT("quest_giver"), &Error));
    TestTrue(TEXT("Hostility is reported"), Error.Contains(TEXT("not hostile")));
    TestFalse(TEXT("Unknown victim"), R.Attack(TEXT("hero"), TEXT("nobody"), &Error));

    const double Swing = R.EffectiveAttackDamage(TEXT("hero"));
    TestTrue(TEXT("Prop in reach is hit"), R.Attack(TEXT("hero"), TEXT("oak"), &Error));
    TestTrue(TEXT("A prop at 40 hp dies to one player swing"), R.GetSnapshot().Doodads.FindByPredicate(
        [](const FAkUGCRpgDoodadState& S) { return S.Id == FName(TEXT("oak")); })->bDestroyed);
    TestFalse(TEXT("Cooldown blocks an immediate second swing"), R.Attack(TEXT("hero"), TEXT("oak"), &Error));
    TestTrue(TEXT("Cooldown is reported"), Error.Contains(TEXT("cooldown")));
    TestTrue(TEXT("Game time, not wall clock"), Run(R, 1.0, Error));
    TestFalse(TEXT("A destroyed prop cannot be re-hit"), R.Attack(TEXT("hero"), TEXT("oak"), &Error));
    TestTrue(TEXT("Destroyed prop is reported"), Error.Contains(TEXT("already destroyed")));

    TestTrue(TEXT("Walk into range"), R.Move(TEXT("hero"), FVector(600.0, 0.0, 0.0), &Error));
    TestTrue(TEXT("Unit hit lands"), R.Attack(TEXT("hero"), TEXT("wolf_2"), &Error));
    TestEqual(TEXT("Damage is the effective attack damage"), Unit(R, TEXT("wolf_2"))->CurrentHealth, 90.0 - Swing);
    TestTrue(TEXT("Half a cooldown"), Run(R, 0.5, Error));
    TestFalse(TEXT("Still cooling"), R.Attack(TEXT("hero"), TEXT("wolf_2"), &Error));
    TestTrue(TEXT("Cooldown expires in 1.0s"), Run(R, 0.5, Error));
    TestTrue(TEXT("Second hit"), R.Attack(TEXT("hero"), TEXT("wolf_2"), &Error));
    TestTrue(TEXT("Two swings kill a 90 hp gnoll"), Unit(R, TEXT("wolf_2"))->CurrentHealth <= 0.0 && !Unit(R, TEXT("wolf_2"))->bAlive);

    TestTrue(TEXT("Kill the hero"), R.Damage(TEXT("quest_giver"), TEXT("hero"), 1000.0, &Error));
    TestFalse(TEXT("Corpses cannot swing"), R.Attack(TEXT("hero"), TEXT("wolf_2"), &Error));
    TestTrue(TEXT("Live attacker is required"), Error.Contains(TEXT("live attacker")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgGnollRaidExampleTest, "AkUGC.Core.Rpg.GnollRaidExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgGnollRaidExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUnitAITestsPrivate;
    FString Error, Json;
    FAkUGCRpgDocument D;
    if (!AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples/GnollRaid.json"), AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG example"), Json, &Error)
        || !FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error)) { AddError(Error); return false; }
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto Var = [&R](const TCHAR* Id) { return R.GetSnapshot().Variables.FindRef(Id); };
    const auto Alive = [&R](FName Type) { return R.GetSnapshot().Units.FilterByPredicate([Type](const auto& U) { return U.bAlive && U.UnitId == Type; }).Num(); };
    TestTrue(TEXT("Wave 1 spawns"), Run(R, 15.0, Error));
    TestEqual(TEXT("Wave counter"), Var(TEXT("wave")), 1);
    TestEqual(TEXT("Two raiders"), Alive(TEXT("raider")), 2);
    TestTrue(TEXT("Raiders attack-move to the village"), Unit(R, TEXT("raider#1"))->Order == EAkUGCRpgUnitOrder::Move && Unit(R, TEXT("raider#1"))->bAttackMove);
    TestTrue(TEXT("Hero recruits nothing without gold"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("elder"), TEXT("hero"), &Error));
    TestEqual(TEXT("No recruit"), R.GetSnapshot().SpawnSerial, 2);
    // The hero waits far west, out of every raider's reach; guards defend through acquisition AI alone.
    TestTrue(TEXT("Hero stays clear"), R.Move(TEXT("hero"), FVector(-2500, 0, 0), &Error));
    TestTrue(TEXT("Three waves sent"), Run(R, 31.0, Error));
    for (int32 Second = 0; Second < 60 && Var(TEXT("reward")) == 0; ++Second) { if (!Run(R, 1.0, Error)) { AddError(Error); return false; } }
    AddInfo(FString::Printf(TEXT("Raid repelled at %.1f game seconds; guards alive: %d"), R.GetSnapshot().ElapsedGameSeconds, Alive(TEXT("guard_unit"))));
    TestTrue(TEXT("Repelled within 106 game seconds"), R.GetSnapshot().ElapsedGameSeconds <= 106.0);
    TestTrue(TEXT("Hero survived"), Unit(R, TEXT("hero"))->bAlive);
    TestEqual(TEXT("All waves sent"), Var(TEXT("wave")), 3);
    TestEqual(TEXT("Nine raiders created"), R.GetSnapshot().SpawnSerial, 9);
    TestEqual(TEXT("Guards repelled every raider"), Var(TEXT("slain")), 9);
    TestEqual(TEXT("Victory state"), Var(TEXT("reward")), 1);
    TestEqual(TEXT("Bounty per kill"), Var(TEXT("gold")), 90);
    TestTrue(TEXT("Claim reward"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("elder"), TEXT("hero"), &Error));
    TestEqual(TEXT("Reward paid"), Var(TEXT("gold")), 190);
    TestTrue(TEXT("Recruit a guard"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("elder"), TEXT("hero"), &Error));
    TestTrue(TEXT("Recruited guard created in village"), Unit(R, TEXT("guard_unit#10")) && Unit(R, TEXT("guard_unit#10"))->bAlive);
    TestEqual(TEXT("Recruit cost"), Var(TEXT("gold")), 160);
    return true;
}
#endif
