#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgItemTestsPrivate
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
    FAkUGCRpgItemDefinition Item(FName Id, EAkUGCRpgItemKind Kind, double Attack = 0, double Health = 0, FName Use = NAME_None)
    {
        FAkUGCRpgItemDefinition I; I.Id = Id; I.DisplayName = Id.ToString(); I.Kind = Kind; I.AttackBonus = Attack; I.HealthBonus = Health; I.UseAbility = Use; return I;
    }
    /** Example world; hero has 2 slots; gnolls always drop a token (stash) and a sword (equipment). */
    FAkUGCRpgDocument Loot()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset();
        FAkUGCRpgAbilityDefinition Drink; Drink.Id = TEXT("drink"); Drink.DisplayName = TEXT("drink"); Drink.Target = EAkUGCRpgAbilityTarget::Self;
        Drink.Range = 0; Drink.Cooldown = 0; Drink.Heal = 120;
        D.Abilities = { Drink };
        D.Items.Add(Item(TEXT("sword"), EAkUGCRpgItemKind::Equipment, 20, 50));
        D.Items.Add(Item(TEXT("potion"), EAkUGCRpgItemKind::Consumable, 0, 0, TEXT("drink")));
        D.Units[0].InventorySlots = 2;
        FAkUGCRpgDropDefinition Token; Token.Item = TEXT("token");
        FAkUGCRpgDropDefinition Sword; Sword.Item = TEXT("sword");
        D.Units[2].Drops = { Token, Sword };
        return D;
    }
    FAkUGCRpgUnitState Unit(const FAkUGCRpgRuntime& R, FName Id)
    {
        const FAkUGCRpgSnapshot Snapshot = R.GetSnapshot();
        const auto* Found = Snapshot.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == Id; });
        return Found ? *Found : FAkUGCRpgUnitState();
    }
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name, AkUGCRpgLimits::MaxJsonBytes,
            TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgItemCodecTest, "AkUGC.Core.Rpg.ItemValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgItemCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgItemTestsPrivate;
    FString Error, Json, Again, Classic;
    FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
    TestFalse(TEXT("Classic documents omit item fields"), Classic.Contains(TEXT("\"kind\"")) || Classic.Contains(TEXT("inventorySlots")) || Classic.Contains(TEXT("drops")));
    FAkUGCRpgDocument Example, Read;
    if (!LoadExample(TEXT("LootRun.json"), Example, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Example round trip is byte stable"), FAkUGCRpgDocumentCodec::ToJson(Example, Json, &Error)
        && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestEqual(TEXT("Drops persisted"), Read.Units[2].Drops.Num(), 3);
    FAkUGCRpgDocument Out;
    TestTrue(TEXT("Pretty JSON has the item pattern"), Classic.Contains(TEXT("\"displayName\": \"守望者信物\"")));
    TestFalse(TEXT("Explicit Stash kind rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Classic.Replace(TEXT("\"displayName\": \"守望者信物\""), TEXT("\"displayName\": \"守望者信物\", \"kind\": \"Stash\""), ESearchCase::CaseSensitive), Out, &Error));
    // Every new optional field is written only when non-default, so an explicit default is non-canonical.
    for (const TCHAR* Field : { TEXT("\"attackBonus\": 0"), TEXT("\"healthBonus\": 0"), TEXT("\"manaBonus\": 0"), TEXT("\"speedBonus\": 0") })
    {
        TestFalse(*FString::Printf(TEXT("Explicit default %s rejected"), Field), FAkUGCRpgDocumentCodec::FromJson(
            Classic.Replace(TEXT("\"displayName\": \"守望者信物\""), *FString::Printf(TEXT("\"displayName\": \"守望者信物\", %s"), Field), ESearchCase::CaseSensitive), Out, &Error));
    }
    TestTrue(TEXT("Pretty JSON has the unit pattern"), Classic.Contains(TEXT("\"faction\": \"Hostile\"")));
    for (const TCHAR* Field : { TEXT("\"inventorySlots\": 0"), TEXT("\"drops\": []") })
    {
        TestFalse(*FString::Printf(TEXT("Explicit default %s rejected"), Field), FAkUGCRpgDocumentCodec::FromJson(
            Classic.Replace(TEXT("\"faction\": \"Hostile\""), *FString::Printf(TEXT("\"faction\": \"Hostile\", %s"), Field), ESearchCase::CaseSensitive), Out, &Error));
    }
    const auto D = Loot();
    TestTrue(TEXT("Loot document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = D; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Stash item with bonus"), [](auto& X) { X.Items[0].AttackBonus = 5; });
    Rejects(TEXT("Consumable without use ability"), [](auto& X) { X.Items[2].UseAbility = NAME_None; });
    Rejects(TEXT("Use ability must exist"), [](auto& X) { X.Items[2].UseAbility = TEXT("ghost"); });
    Rejects(TEXT("Negative bonus"), [](auto& X) { X.Items[1].HealthBonus = -1; });
    Rejects(TEXT("Seven slots"), [](auto& X) { X.Units[0].InventorySlots = 7; });
    Rejects(TEXT("Zero chance"), [](auto& X) { X.Units[2].Drops[0].Chance = 0; });
    Rejects(TEXT("Chance above one"), [](auto& X) { X.Units[2].Drops[0].Chance = 1.5; });
    Rejects(TEXT("Unknown drop item"), [](auto& X) { X.Units[2].Drops[0].Item = TEXT("ghost"); });
    Rejects(TEXT("GiveItem only for stash items"), [](auto& X) { X.Triggers = { Trigger(TEXT("t"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::GiveItem, TEXT("sword"), 1) }) }; });
    Rejects(TEXT("GiveUnitItem only for carried items"), [](auto& X) { X.Triggers = { Trigger(TEXT("t"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::GiveUnitItem, TEXT("hero"), 1, TEXT("token")) }) }; });
    Rejects(TEXT("GiveUnitItem count"), [](auto& X) { X.Triggers = { Trigger(TEXT("t"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::GiveUnitItem, TEXT("hero"), 7, TEXT("sword")) }) }; });
    Rejects(TEXT("Ground item needs a region"), [](auto& X) { X.Triggers = { Trigger(TEXT("t"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::CreateGroundItem, TEXT("sword"), 1, TEXT("hero")) }) }; });
    Rejects(TEXT("ItemPickedUp key kind"), [](auto& X) { X.Triggers = { Trigger(TEXT("t"), EAkUGCRpgEventType::ItemPickedUp, TEXT("forest"), {}) }; });
    auto Carry = Trigger(TEXT("t"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::If), Action(EAT::End) });
    Carry.Actions[0].Condition.LeftExpression.Left.Type = EAkUGCRpgOperandType::UnitItemCount;
    Carry.Actions[0].Condition.LeftExpression.Left.Key = TEXT("sword");
    Rejects(TEXT("Carried count needs a current unit"), [&Carry](auto& X) { X.Triggers = { Carry }; });
    Carry.Event = EAkUGCRpgEventType::ItemPickedUp; Carry.EventKey = TEXT("sword");
    auto Good = D; Good.Triggers = { Carry };
    TestTrue(TEXT("Pickup event provides the picker"), FAkUGCRpgDocumentCodec::Validate(Good, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgItemRuntimeTest, "AkUGC.Core.Rpg.InventoryAndDrops",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgItemRuntimeTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgItemTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime R, Twin;
    auto D = Loot();
    D.Triggers = {
        Trigger(TEXT("picked"), EAkUGCRpgEventType::ItemPickedUp, TEXT("sword"), { Action(EAT::AddVariable, TEXT("kills"), 1) }),
        Trigger(TEXT("stock"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), {
            Action(EAT::GiveUnitItem, TEXT("hero"), 3, TEXT("potion")), Action(EAT::CreateGroundItem, TEXT("token"), 3, TEXT("forest")) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error) || !Twin.Load(D, &Error) || !Twin.Start(&Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Kill drops loot"), R.Damage(TEXT("hero"), TEXT("wolf_1"), 90, &Error));
    Twin.Damage(TEXT("hero"), TEXT("wolf_1"), 90, &Error);
    auto S = R.GetSnapshot();
    TestEqual(TEXT("Two 100% drops"), S.GroundItems.Num(), 2);
    TestTrue(TEXT("Drops scatter around the corpse"), S.GroundItems.Num() == 2 && FVector::Dist2D(S.GroundItems[0].Location, FVector(900, -300, 0)) <= 85.0);
    TestTrue(TEXT("Seeded drops are reproducible"), S.GroundItems.Num() == 2 && Twin.GetSnapshot().GroundItems.Num() == 2
        && S.GroundItems[1].Location == Twin.GetSnapshot().GroundItems[1].Location && S.GroundItems[1].Id == Twin.GetSnapshot().GroundItems[1].Id);
    TestTrue(TEXT("Hostile movement does not pick up"), R.Move(TEXT("wolf_2"), FVector(900, -300, 0), &Error) && R.GetSnapshot().GroundItems.Num() == 2);
    TestTrue(TEXT("Hero walks over the loot"), R.Move(TEXT("hero"), FVector(900, -300, 0), &Error));
    S = R.GetSnapshot();
    TestEqual(TEXT("Loot collected"), S.GroundItems.Num(), 0);
    TestEqual(TEXT("Stash item counted globally"), S.Inventory.FindRef(TEXT("token")), 1);
    TestTrue(TEXT("Equipment in slot"), Unit(R, TEXT("hero")).Items == TArray<FName>{ TEXT("sword") });
    TestEqual(TEXT("ItemPickedUp raised"), S.Variables.FindRef(TEXT("kills")), 1);
    TestTrue(TEXT("Health bonus raises max and current"), Unit(R, TEXT("hero")).MaximumHealth == 350.0 && Unit(R, TEXT("hero")).CurrentHealth == 350.0);
    TestEqual(TEXT("Attack bonus"), R.EffectiveAttackDamage(TEXT("hero")), 65.0);
    TestTrue(TEXT("Stock"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Only free slots are filled"), Unit(R, TEXT("hero")).Items == TArray<FName>{ TEXT("sword"), TEXT("potion") });
    TestEqual(TEXT("Ground items placed"), R.GetSnapshot().GroundItems.Num(), 3);
    R.Damage(TEXT("quest_giver"), TEXT("hero"), 200, &Error);
    TestTrue(TEXT("Use potion"), R.UseItem(TEXT("hero"), 1, NAME_None, &Error));
    TestEqual(TEXT("Potion heals"), Unit(R, TEXT("hero")).CurrentHealth, 270.0);
    TestTrue(TEXT("Potion consumed"), Unit(R, TEXT("hero")).Items == TArray<FName>{ TEXT("sword") });
    const auto Before = R.GetSnapshot();
    TestFalse(TEXT("Empty slot"), R.UseItem(TEXT("hero"), 1, NAME_None, &Error));
    TestFalse(TEXT("Equipment without use ability"), R.UseItem(TEXT("hero"), 0, NAME_None, &Error));
    TestEqual(TEXT("Failed use changes nothing"), Unit(R, TEXT("hero")).CurrentHealth, Before.Units[0].CurrentHealth);

    // Removing equipment drops its bonus; dying keeps carried items for revival.
    D.Triggers = { Trigger(TEXT("strip"), EAkUGCRpgEventType::Interact, TEXT("quest_giver"), { Action(EAT::TakeUnitItem, TEXT("hero"), 1, TEXT("sword")) }),
        Trigger(TEXT("arm"), EAkUGCRpgEventType::GameStart, NAME_None, { Action(EAT::GiveUnitItem, TEXT("hero"), 1, TEXT("sword")) }),
        Trigger(TEXT("rise"), EAkUGCRpgEventType::UnitKilled, TEXT("hero_unit"), { Action(EAT::ReviveUnit) }) };
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Armed at start"), Unit(R, TEXT("hero")).MaximumHealth, 350.0);
    R.Damage(TEXT("quest_giver"), TEXT("hero"), 400, &Error);
    TestTrue(TEXT("Revived with items and item-boosted health"), Unit(R, TEXT("hero")).bAlive && Unit(R, TEXT("hero")).Items.Num() == 1 && Unit(R, TEXT("hero")).CurrentHealth == 350.0);
    R.Damage(TEXT("quest_giver"), TEXT("hero"), 100, &Error);
    TestTrue(TEXT("Strip"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("quest_giver"), TEXT("hero"), &Error));
    TestTrue(TEXT("Bonus removed and current health follows"), Unit(R, TEXT("hero")).MaximumHealth == 300.0 && Unit(R, TEXT("hero")).CurrentHealth == 200.0);
    TestEqual(TEXT("Attack back to base"), R.EffectiveAttackDamage(TEXT("hero")), 45.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgLootRunExampleTest, "AkUGC.Core.Rpg.LootRunExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgLootRunExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgItemTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D;
    if (!LoadExample(TEXT("LootRun.json"), D, Error)) { AddError(Error); return false; }
    FAkUGCRpgRuntime R;
    if (!R.Load(D, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    const auto Var = [&R](const TCHAR* Id) { return R.GetSnapshot().Variables.FindRef(Id); };
    TestEqual(TEXT("Starting potions"), Unit(R, TEXT("hero")).Items.Num(), 2);
    TestEqual(TEXT("Amulet placed in the ruins"), R.GetSnapshot().GroundItems.Num(), 1);
    // A scripted player: fetch the amulet, then fight, loot everything nearby, and drink when hurt.
    bool bDrank = false;
    double NextAttack = 0.0;
    for (int32 Tick = 0; Tick < 2400; ++Tick)
    {
        if (!R.AdvanceTime(0.05, &Error)) { AddError(Error); return false; }
        const FAkUGCRpgSnapshot S = R.GetSnapshot();
        const FAkUGCRpgUnitState Hero = Unit(R, TEXT("hero"));
        if (!Hero.bAlive) { break; }
        const bool bEnemiesLeft = S.Units.ContainsByPredicate([](const FAkUGCRpgUnitState& U) { return U.bAlive && (U.UnitId == TEXT("gnoll") || U.UnitId == TEXT("gnoll_chief")); });
        if (!bEnemiesLeft && S.GroundItems.IsEmpty()) { break; }
        if (Hero.CurrentHealth < Hero.MaximumHealth * 0.4)
        {
            const int32 Potion = Hero.Items.IndexOfByKey(FName(TEXT("healing_potion")));
            if (Potion != INDEX_NONE && R.UseItem(TEXT("hero"), Potion, NAME_None, &Error)) { bDrank = true; }
        }
        FName Nearest; double Best = 300.0 * 300.0;
        for (const auto& U : S.Units)
        {
            const double D2 = FVector::DistSquared2D(U.Location, Hero.Location);
            if (U.bAlive && (U.UnitId == TEXT("gnoll") || U.UnitId == TEXT("gnoll_chief")) && D2 <= Best) { Best = D2; Nearest = U.Id; }
        }
        if (!Nearest.IsNone())
        {
            if (S.ElapsedGameSeconds >= NextAttack && R.Damage(TEXT("hero"), Nearest, R.EffectiveAttackDamage(TEXT("hero")), &Error)) { NextAttack = S.ElapsedGameSeconds + 0.6; }
            continue;
        }
        // Loot first, then the closest enemy; walk at 350 cm/s like the PIE click-to-move.
        FVector Goal = FVector::ZeroVector; double GoalD2 = TNumericLimits<double>::Max();
        for (const auto& G : S.GroundItems) { const double D2 = FVector::DistSquared2D(G.Location, Hero.Location); if (D2 < GoalD2) { GoalD2 = D2; Goal = G.Location; } }
        if (S.GroundItems.IsEmpty())
        {
            for (const auto& U : S.Units)
            {
                const double D2 = FVector::DistSquared2D(U.Location, Hero.Location);
                if (U.bAlive && (U.UnitId == TEXT("gnoll") || U.UnitId == TEXT("gnoll_chief")) && D2 < GoalD2) { GoalD2 = D2; Goal = U.Location; }
            }
        }
        if (GoalD2 < TNumericLimits<double>::Max())
        {
            const FVector Delta = (Goal - Hero.Location) * FVector(1, 1, 0);
            R.Move(TEXT("hero"), Hero.Location + Delta.GetClampedToMaxSize(17.5), &Error);
        }
    }
    const auto Hero = Unit(R, TEXT("hero"));
    AddInfo(FString::Printf(TEXT("Loot run ended at %.1f s; hero %.0f/%.0f, items %d, attack %.0f"), R.GetSnapshot().ElapsedGameSeconds,
        Hero.CurrentHealth, Hero.MaximumHealth, Hero.Items.Num(), R.EffectiveAttackDamage(TEXT("hero"))));
    TestTrue(TEXT("Hero survives"), Hero.bAlive);
    TestTrue(TEXT("Amulet and axe equipped"), Hero.Items.Contains(TEXT("ruin_amulet")) && Hero.Items.Contains(TEXT("warlord_axe")));
    TestTrue(TEXT("Equipment bonuses stack"), Hero.MaximumHealth >= 480.0 && R.EffectiveAttackDamage(TEXT("hero")) >= 65.0);
    TestEqual(TEXT("Every enemy dropped a pelt"), R.GetSnapshot().Inventory.FindRef(TEXT("pelt")), 4);
    TestEqual(TEXT("Pickup trigger tracked pelts"), Var(TEXT("pelts")), 4);
    TestTrue(TEXT("Sell at the merchant"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("merchant"), TEXT("hero"), &Error));
    TestEqual(TEXT("Selling does not auto-buy"), Var(TEXT("gold")), 80);
    TestEqual(TEXT("Stash emptied"), R.GetSnapshot().Inventory.FindRef(TEXT("pelt")), 0);
    // With full slots a purchase is refused without taking gold; freeing a slot makes it succeed.
    const int32 Carried = Unit(R, TEXT("hero")).Items.Num();
    TestTrue(TEXT("Buy attempt"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("merchant"), TEXT("hero"), &Error));
    if (Carried >= 6)
    {
        TestEqual(TEXT("Full inventory: no gold taken"), Var(TEXT("gold")), 80);
        TestEqual(TEXT("Full inventory: nothing added"), Unit(R, TEXT("hero")).Items.Num(), 6);
        TestTrue(TEXT("Full inventory message"), R.GetSnapshot().Messages.Last().Contains(TEXT("物品栏已满")));
        const int32 Potion = Unit(R, TEXT("hero")).Items.IndexOfByKey(FName(TEXT("healing_potion")));
        TestTrue(TEXT("Drink to free a slot"), Potion != INDEX_NONE && R.UseItem(TEXT("hero"), Potion, NAME_None, &Error));
        TestTrue(TEXT("Buy with a free slot"), R.Dispatch(EAkUGCRpgEventType::Interact, TEXT("merchant"), TEXT("hero"), &Error));
        TestEqual(TEXT("Bought potion fills the freed slot"), Unit(R, TEXT("hero")).Items.Num(), 6);
    }
    else { TestEqual(TEXT("Bought potion is carried"), Unit(R, TEXT("hero")).Items.Num(), Carried + 1); }
    TestEqual(TEXT("Potion bought for 30"), Var(TEXT("gold")), 50);
    AddInfo(bDrank ? TEXT("The scripted player drank a potion.") : TEXT("The scripted player never needed a potion."));
    return true;
}
#endif
