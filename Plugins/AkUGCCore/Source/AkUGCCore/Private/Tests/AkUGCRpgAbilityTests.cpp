#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgAbilityTestsPrivate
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
    FAkUGCRpgBuffDefinition Buff(FName Id, double Duration, double Dps = 0, double Speed = 1, double Attack = 0, bool bStun = false)
    {
        FAkUGCRpgBuffDefinition B; B.Id = Id; B.DisplayName = Id.ToString(); B.Duration = Duration; B.DamagePerSecond = Dps;
        B.MoveSpeedMultiplier = Speed; B.AttackDamageBonus = Attack; B.bStun = bStun; return B;
    }
    FAkUGCRpgAbilityDefinition Ability(FName Id, EAkUGCRpgAbilityTarget Target, double Range, double Radius, double Mana, double Cooldown,
        double Damage, double Heal = 0, FName BuffId = NAME_None)
    {
        FAkUGCRpgAbilityDefinition A; A.Id = Id; A.DisplayName = Id.ToString(); A.Target = Target; A.Range = Range; A.Radius = Radius;
        A.ManaCost = Mana; A.Cooldown = Cooldown; A.Damage = Damage; A.Heal = Heal; A.Buff = BuffId; return A;
    }
    /** Example world plus spells: hero (mana 100, +10/s) owns bolt/nova/heal/bash; gnolls own rage. */
    FAkUGCRpgDocument Arcane()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset();
        D.Buffs = { Buff(TEXT("slow"), 4, 0, 0.5), Buff(TEXT("poison"), 3, 10), Buff(TEXT("stun"), 2, 0, 1, 0, true), Buff(TEXT("fury"), 5, 0, 1, 20) };
        D.Abilities = {
            Ability(TEXT("bolt"), EAkUGCRpgAbilityTarget::Enemy, 600, 0, 20, 2, 30, 0, TEXT("poison")),
            Ability(TEXT("nova"), EAkUGCRpgAbilityTarget::NoTarget, 0, 400, 30, 5, 10, 0, TEXT("slow")),
            Ability(TEXT("heal"), EAkUGCRpgAbilityTarget::Ally, 500, 0, 10, 1, 0, 50),
            Ability(TEXT("bash"), EAkUGCRpgAbilityTarget::Enemy, 300, 0, 0, 4, 0, 0, TEXT("stun")),
            Ability(TEXT("rage"), EAkUGCRpgAbilityTarget::Self, 0, 0, 0, 10, 0, 0, TEXT("fury")) };
        D.Units[0].MaxMana = 100; D.Units[0].ManaRegen = 10;
        D.Units[0].Abilities = { TEXT("bolt"), TEXT("nova"), TEXT("heal"), TEXT("bash") };
        D.Units[2].Abilities = { TEXT("rage") };
        return D;
    }
    FAkUGCRpgUnitState Unit(const FAkUGCRpgRuntime& R, FName Id)
    {
        // GetSnapshot returns a copy; keep it alive while reading from it.
        const FAkUGCRpgSnapshot Snapshot = R.GetSnapshot();
        const auto* Found = Snapshot.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == Id; });
        return Found ? *Found : FAkUGCRpgUnitState();
    }
    bool Has(const FAkUGCRpgUnitState& U, FName Buff)
    {
        return U.Buffs.ContainsByPredicate([Buff](const FAkUGCRpgBuffState& B) { return B.BuffId == Buff; });
    }
    bool Run(FAkUGCRpgRuntime& R, double Seconds, FString& Error)
    {
        for (double T = 0.0; T < Seconds - 1e-9; T += 0.05) { if (!R.AdvanceTime(0.05, &Error)) { return false; } }
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAbilityCodecTest, "AkUGC.Core.Rpg.AbilityValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAbilityCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgAbilityTestsPrivate;
    FString Error, Json, Again, Classic;
    FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
    TestFalse(TEXT("Classic documents omit ability fields"), Classic.Contains(TEXT("abilities")) || Classic.Contains(TEXT("buffs")) || Classic.Contains(TEXT("maxMana")));
    FAkUGCRpgDocument Example, Read;
    if (!AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples/ArcaneSkirmish.json"), AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG example"), Json, &Error)
        || !FAkUGCRpgDocumentCodec::FromJson(Json, Example, &Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Example round trip is byte stable"), FAkUGCRpgDocumentCodec::ToJson(Example, Json, &Error)
        && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestEqual(TEXT("Unit ability list persisted"), Read.Units[0].Abilities.Num(), 3);
    FAkUGCRpgDocument Out;
    TestFalse(TEXT("Explicit empty ability list rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Classic.Replace(TEXT("\"triggers\""), TEXT("\"abilities\": [], \"triggers\""), ESearchCase::CaseSensitive), Out, &Error));
    const auto D = Arcane();
    TestTrue(TEXT("Arcane document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = D; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Unknown owned ability"), [](auto& X) { X.Units[0].Abilities[0] = TEXT("ghost"); });
    Rejects(TEXT("Unknown owned ability in last slot"), [](auto& X) { X.Units[0].Abilities[3] = TEXT("ghost"); });
    Rejects(TEXT("Duplicate owned ability"), [](auto& X) { X.Units[0].Abilities[1] = TEXT("bolt"); });
    Rejects(TEXT("Five abilities"), [](auto& X) { X.Units[0].Abilities.Add(TEXT("rage")); });
    Rejects(TEXT("Self ability with range"), [](auto& X) { X.Abilities[4].Range = 100; });
    Rejects(TEXT("Missing ability buff"), [](auto& X) { X.Abilities[0].Buff = TEXT("ghost"); });
    Rejects(TEXT("Zero buff duration"), [](auto& X) { X.Buffs[0].Duration = 0; });
    Rejects(TEXT("Negative mana"), [](auto& X) { X.Units[0].MaxMana = -1; });
    Rejects(TEXT("Ability ID collides with other kinds"), [](auto& X) { X.Abilities[0].Id = TEXT("hero"); });
    Rejects(TEXT("AbilityCast key kind"), [](auto& X) { X.Triggers = { Trigger(TEXT("c"), EAkUGCRpgEventType::AbilityCast, TEXT("slow"), {}) }; });
    Rejects(TEXT("CastAbility target kind"), [](auto& X) { X.Triggers = { Trigger(TEXT("c"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::CastAbility, TEXT("hero"), 0, TEXT("slow")) }) }; });
    Rejects(TEXT("Buff action target kind"), [](auto& X) { X.Triggers = { Trigger(TEXT("c"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::ApplyBuff, TEXT("hero"), 0, TEXT("bolt")) }) }; });
    auto HasBuff = Trigger(TEXT("c"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::If), Action(EAT::End) });
    HasBuff.Actions[0].Condition.LeftExpression.Left.Type = EAkUGCRpgOperandType::UnitHasBuff;
    HasBuff.Actions[0].Condition.LeftExpression.Left.Key = TEXT("slow");
    Rejects(TEXT("Buff check needs a current unit"), [&HasBuff](auto& X) { X.Triggers = { HasBuff }; });
    HasBuff.Event = EAkUGCRpgEventType::AbilityCast; HasBuff.EventKey = TEXT("bolt");
    auto Good = D; Good.Triggers = { HasBuff };
    TestTrue(TEXT("Ability cast provides the caster as current unit"), FAkUGCRpgDocumentCodec::Validate(Good, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAbilityRuntimeTest, "AkUGC.Core.Rpg.AbilitiesAndBuffs",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAbilityRuntimeTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgAbilityTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    auto D = Arcane();
    D.Triggers = {
        Trigger(TEXT("count_nova"), EAkUGCRpgEventType::AbilityCast, TEXT("nova"), { Action(EAT::AddVariable, TEXT("kills"), 1) }),
        Trigger(TEXT("march"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
            Action(EAT::OrderMove, TEXT("wolf_1"), 0, TEXT("quest_giver")), Action(EAT::OrderMove, TEXT("wolf_2"), 0, TEXT("quest_giver")) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Starts with full mana"), Unit(R, TEXT("hero")).Mana, 100.0);
    TestFalse(TEXT("No enemy in range"), R.CastAbility(TEXT("hero"), TEXT("bolt"), NAME_None, &Error));
    TestEqual(TEXT("Failed cast costs nothing"), Unit(R, TEXT("hero")).Mana, 100.0);
    TestFalse(TEXT("Unowned ability"), R.CastAbility(TEXT("hero"), TEXT("rage"), NAME_None, &Error));
    R.Move(TEXT("hero"), FVector(400, 0, 0), &Error);
    TestTrue(TEXT("Auto-targeted bolt"), R.CastAbility(TEXT("hero"), TEXT("bolt"), NAME_None, &Error));
    TestEqual(TEXT("Nearest enemy hit"), Unit(R, TEXT("wolf_2")).CurrentHealth, 60.0);
    TestTrue(TEXT("Bolt applies poison"), Has(Unit(R, TEXT("wolf_2")), TEXT("poison")));
    TestEqual(TEXT("Mana spent"), Unit(R, TEXT("hero")).Mana, 80.0);
    TestFalse(TEXT("Cooldown blocks recast"), R.CastAbility(TEXT("hero"), TEXT("bolt"), NAME_None, &Error));
    TestTrue(TEXT("Cooldown diagnosis"), Error.Contains(TEXT("cooldown")));
    TestTrue(TEXT("One second"), Run(R, 1.0, Error));
    TestTrue(TEXT("Poison ticks"), FMath::IsNearlyEqual(Unit(R, TEXT("wolf_2")).CurrentHealth, 50.0, 0.01));
    TestTrue(TEXT("Mana regenerates"), FMath::IsNearlyEqual(Unit(R, TEXT("hero")).Mana, 90.0, 0.01));
    TestTrue(TEXT("Rest of poison"), Run(R, 2.5, Error));
    TestTrue(TEXT("Poison deals exactly duration x dps"), FMath::IsNearlyEqual(Unit(R, TEXT("wolf_2")).CurrentHealth, 30.0, 0.01));
    TestFalse(TEXT("Poison expired"), Has(Unit(R, TEXT("wolf_2")), TEXT("poison")));
    TestFalse(TEXT("Explicit target out of range"), R.CastAbility(TEXT("hero"), TEXT("bash"), TEXT("wolf_2"), &Error));
    R.Move(TEXT("hero"), FVector(800, 0, 0), &Error);
    TestTrue(TEXT("Nova around caster"), R.CastAbility(TEXT("hero"), TEXT("nova"), NAME_None, &Error));
    TestTrue(TEXT("Nova hits every enemy in radius"), Unit(R, TEXT("wolf_1")).CurrentHealth == 80.0 && Unit(R, TEXT("wolf_3")).CurrentHealth == 80.0
        && FMath::IsNearlyEqual(Unit(R, TEXT("wolf_2")).CurrentHealth, 20.0, 0.01));
    TestEqual(TEXT("AbilityCast event"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 1);
    TestFalse(TEXT("Explicit target must be an enemy"), R.CastAbility(TEXT("hero"), TEXT("bash"), TEXT("quest_giver"), &Error));
    TestTrue(TEXT("Bash stuns explicit target"), R.CastAbility(TEXT("hero"), TEXT("bash"), TEXT("wolf_2"), &Error));
    const FVector Wolf1 = Unit(R, TEXT("wolf_1")).Location, Wolf2 = Unit(R, TEXT("wolf_2")).Location;
    TestTrue(TEXT("March"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("One second of marching"), Run(R, 1.0, Error));
    TestTrue(TEXT("Slow halves speed"), FMath::IsNearlyEqual(FVector::Dist(Unit(R, TEXT("wolf_1")).Location, Wolf1), 150.0, 1.0));
    TestTrue(TEXT("Stunned unit does not move"), Unit(R, TEXT("wolf_2")).Location == Wolf2);
    TestTrue(TEXT("Stun ends"), Run(R, 1.5, Error));
    TestTrue(TEXT("Moves after stun"), Unit(R, TEXT("wolf_2")).Location != Wolf2);
    R.Damage(TEXT("quest_giver"), TEXT("hero"), 100, &Error);
    TestTrue(TEXT("Ally heal picks the wounded"), R.CastAbility(TEXT("hero"), TEXT("heal"), NAME_None, &Error));
    TestEqual(TEXT("Healed"), Unit(R, TEXT("hero")).CurrentHealth, 250.0);

    // Buff actions, UnitHasBuff, and death clearing buffs.
    auto Check = Action(EAT::If);
    Check.Condition.Operator = EAkUGCRpgConditionOperator::Equal; Check.Condition.Value = 1;
    Check.Condition.LeftExpression.Left.Type = EAkUGCRpgOperandType::UnitHasBuff; Check.Condition.LeftExpression.Left.Key = TEXT("fury");
    D.Triggers = { Trigger(TEXT("buffs"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
        Action(EAT::ApplyBuff, NAME_None, 0, TEXT("fury")), Check, Action(EAT::AddVariable, TEXT("gold"), 1), Action(EAT::End),
        Action(EAT::RemoveBuff, NAME_None, 0, TEXT("fury")), Action(EAT::ApplyBuff, TEXT("wolf_1"), 0, TEXT("slow")),
        Action(EAT::CastAbility, TEXT("hero"), 0, TEXT("bolt")) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Buff trigger"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestEqual(TEXT("UnitHasBuff saw the applied buff"), R.GetSnapshot().Variables.FindRef(TEXT("gold")), 1);
    TestFalse(TEXT("RemoveBuff"), Has(Unit(R, TEXT("quest_giver")), TEXT("fury")));
    TestEqual(TEXT("CastAbility action without a target is a no-op"), Unit(R, TEXT("hero")).Mana, 100.0);
    R.Damage(TEXT("hero"), TEXT("wolf_1"), 90, &Error);
    TestEqual(TEXT("Death clears buffs"), Unit(R, TEXT("wolf_1")).Buffs.Num(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAbilityAITest, "AkUGC.Core.Rpg.AbilityAI",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAbilityAITest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgAbilityTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R;
    auto D = Arcane();
    D.Units[2].AcquireRange = 600; D.Units[2].bAutoAcquireIdle = true;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Idle far away"), Run(R, 0.5, Error));
    TestFalse(TEXT("No reason to rage"), Has(Unit(R, TEXT("wolf_2")), TEXT("fury")));
    R.Move(TEXT("hero"), FVector(400, 0, 0), &Error);
    TestTrue(TEXT("Enemy in range"), Run(R, 0.1, Error));
    TestTrue(TEXT("AI self-buffs when an enemy is near"), Has(Unit(R, TEXT("wolf_2")), TEXT("fury")));
    TestTrue(TEXT("Cast went on cooldown"), Unit(R, TEXT("wolf_2")).AbilityCooldowns.FindRef(TEXT("rage")) > 9.0);
    // Gnolls hit for 10 + 20 rage; three of them reach the hero.
    TestTrue(TEXT("Fight"), Run(R, 2.0, Error));
    const double Taken = 300.0 - Unit(R, TEXT("hero")).CurrentHealth;
    TestTrue(TEXT("Rage bonus applies to attacks"), Taken > 0.0 && FMath::Fmod(Taken, 30.0) == 0.0);

    // Ally heals target the most wounded ally within range.
    D = Arcane();
    D.Units[1].Abilities = { TEXT("heal") }; D.Units[1].AcquireRange = 600; D.Units[1].bAutoAcquireIdle = true; D.Units[1].Faction = EAkUGCRpgFaction::Friendly; D.Units[1].MaxMana = 50;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    R.Damage(TEXT("wolf_1"), TEXT("hero"), 200, &Error);
    TestTrue(TEXT("Healer reacts"), Run(R, 0.1, Error));
    TestEqual(TEXT("AI heal on wounded ally"), Unit(R, TEXT("hero")).CurrentHealth, 150.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgArcaneExampleTest, "AkUGC.Core.Rpg.ArcaneSkirmishExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgArcaneExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgAbilityTestsPrivate;
    FString Error, Json;
    FAkUGCRpgDocument D;
    if (!AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples/ArcaneSkirmish.json"), AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG example"), Json, &Error)
        || !FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error)) { AddError(Error); return false; }
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    // A scripted player: walk in, then heal when hurt, nova when surrounded, fireball, and attack every 0.6 s like PIE.
    R.Move(TEXT("hero"), FVector(550, 0, 0), &Error);
    bool bPoisoned = false, bEnraged = false, bVictory = false;
    double NextAttack = 0.0;
    for (int32 Tick = 0; Tick < 1200 && !bVictory; ++Tick)
    {
        if (!R.AdvanceTime(0.05, &Error)) { AddError(Error); return false; }
        const auto S = R.GetSnapshot();
        const auto Hero = Unit(R, TEXT("hero"));
        if (!Hero.bAlive) { break; }
        bPoisoned |= Has(Hero, TEXT("poisoned"));
        bEnraged |= S.Units.ContainsByPredicate([](const FAkUGCRpgUnitState& U) { return Has(U, TEXT("enraged")); });
        if (Hero.CurrentHealth < 200.0) { R.CastAbility(TEXT("hero"), TEXT("mend"), NAME_None, &Error); }
        R.CastAbility(TEXT("hero"), TEXT("frost_nova"), NAME_None, &Error);
        R.CastAbility(TEXT("hero"), TEXT("fireball"), NAME_None, &Error);
        if (S.ElapsedGameSeconds >= NextAttack)
        {
            FName Nearest; double Best = 450.0 * 450.0;
            for (const auto& U : S.Units)
            {
                const double D2 = FVector::DistSquared2D(U.Location, Hero.Location);
                if (U.bAlive && U.Id != TEXT("hero") && D2 <= Best) { Best = D2; Nearest = U.Id; }
            }
            if (!Nearest.IsNone() && R.Damage(TEXT("hero"), Nearest, 30, &Error)) { NextAttack = S.ElapsedGameSeconds + 0.6; }
        }
        // Nothing in reach: walk toward the closest enemy at hero speed, like a PIE player clicking ahead.
        const FAkUGCRpgUnitState* Closest = nullptr;
        double ClosestD2 = TNumericLimits<double>::Max();
        for (const auto& U : S.Units)
        {
            const double D2 = FVector::DistSquared2D(U.Location, Hero.Location);
            if (U.bAlive && U.Id != TEXT("hero") && D2 < ClosestD2) { ClosestD2 = D2; Closest = &U; }
        }
        if (Closest && ClosestD2 > 400.0 * 400.0)
        {
            R.Move(TEXT("hero"), Hero.Location + (Closest->Location - Hero.Location).GetSafeNormal2D() * 15.0, &Error);
        }
        bVictory = S.Messages.ContainsByPredicate([](const FString& M) { return M.StartsWith(TEXT("竞技场清空")); });
    }
    AddInfo(FString::Printf(TEXT("Skirmish ended at %.1f s; hero health %.0f"), R.GetSnapshot().ElapsedGameSeconds, Unit(R, TEXT("hero")).CurrentHealth));
    TestTrue(TEXT("Scripted player wins"), bVictory);
    TestTrue(TEXT("Hero survives"), Unit(R, TEXT("hero")).bAlive);
    TestEqual(TEXT("Three kills"), R.GetSnapshot().Variables.FindRef(TEXT("kills")), 3);
    TestTrue(TEXT("Nova cast event counted"), R.GetSnapshot().Variables.FindRef(TEXT("novas")) >= 1);
    TestTrue(TEXT("Shaman AI cast poison"), bPoisoned);
    TestTrue(TEXT("Brute AI cast war cry"), bEnraged);
    return true;
}
#endif
