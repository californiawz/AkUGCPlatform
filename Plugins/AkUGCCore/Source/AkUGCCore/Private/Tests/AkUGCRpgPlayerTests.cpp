#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgPlayerTestsPrivate
{
    FAkUGCRpgPlayerDefinition Player(const TCHAR* Id, const TCHAR* Label, int32 Team,
        EAkUGCRpgPlayerControl Control = EAkUGCRpgPlayerControl::Computer, double Handicap = 1.0)
    {
        FAkUGCRpgPlayerDefinition P;
        P.Id = Id; P.DisplayName = Label; P.Team = Team; P.Control = Control; P.Handicap = Handicap;
        return P;
    }

    FAkUGCRpgEntityDefinition Entity(const TCHAR* Id, const TCHAR* UnitId, FName Owner, FVector Location)
    {
        FAkUGCRpgEntityDefinition E;
        E.Id = Id; E.UnitId = UnitId; E.Owner = Owner; E.Location = Location;
        return E;
    }

    /** Example units, no authored triggers, four slots on two teams plus one closed slot. */
    FAkUGCRpgDocument PlayerDocument()
    {
        FAkUGCRpgDocument D = FAkUGCRpgDocumentCodec::CreateExample();
        D.Triggers.Reset(); D.Quests.Reset(); D.Dialogs.Reset();
        D.Players = {
            Player(TEXT("player_1"), TEXT("人类玩家"), 0, EAkUGCRpgPlayerControl::Human),
            Player(TEXT("player_2"), TEXT("兽族电脑"), 1),
            Player(TEXT("player_3"), TEXT("盟友电脑"), 0, EAkUGCRpgPlayerControl::Computer, 2.0),
            Player(TEXT("player_4"), TEXT("空槽位"), 1, EAkUGCRpgPlayerControl::None) };
        D.Entities = {
            Entity(TEXT("hero"), TEXT("hero_unit"), TEXT("player_1"), FVector::ZeroVector),
            // A second friendly hero owned by the ally slot: same faction, different team.
            Entity(TEXT("ally"), TEXT("hero_unit"), TEXT("player_3"), FVector(300.0, 0.0, 0.0)),
            Entity(TEXT("quest_giver"), TEXT("quest_npc"), NAME_None, FVector(-400.0, 0.0, 0.0)),
            Entity(TEXT("wolf_1"), TEXT("gnoll"), TEXT("player_2"), FVector(900.0, 0.0, 0.0)),
            Entity(TEXT("wolf_2"), TEXT("gnoll"), NAME_None, FVector(900.0, 300.0, 0.0)),
            Entity(TEXT("wolf_3"), TEXT("gnoll"), TEXT("player_4"), FVector(900.0, -300.0, 0.0)) };
        return D;
    }

    const FAkUGCRpgUnitState* Unit(const FAkUGCRpgRuntime& Runtime, FName Id)
    {
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        return Snapshot.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == Id; });
    }

    FAkUGCRpgUnitState Copy(const FAkUGCRpgUnitState* State)
    {
        return State ? *State : FAkUGCRpgUnitState();
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPlayerSlotCodecTest,"AkUGC.Core.Rpg.PlayerSlots",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPlayerSlotCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgPlayerTestsPrivate;
    FString Error;

    // Documents without slots stay byte-identical: the key is optional and omitted.
    const FAkUGCRpgDocument Plain = FAkUGCRpgDocumentCodec::CreateExample();
    FString PlainJson;
    TestTrue(TEXT("Encode example"), FAkUGCRpgDocumentCodec::ToJson(Plain, PlainJson, &Error));
    TestFalse(TEXT("Example has no players key"), PlainJson.Contains(TEXT("\"players\"")));

    FAkUGCRpgDocument D = PlayerDocument();
    D.Players[1].Handicap = 1.5;
    D.Players[1].StartLocation = FVector(100.0, 200.0, 0.0);
    TestTrue(TEXT("Validate slots"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    FString Json, RoundJson;
    TestTrue(TEXT("Encode slots"), FAkUGCRpgDocumentCodec::ToJson(D, Json, &Error));
    TestTrue(TEXT("Slot keys present"), Json.Contains(TEXT("\"players\"")) && Json.Contains(TEXT("\"owner\": \"player_1\"")));
    FAkUGCRpgDocument Reloaded;
    TestTrue(TEXT("Decode slots"), FAkUGCRpgDocumentCodec::FromJson(Json, Reloaded, &Error));
    TestEqual(TEXT("Slot count"), Reloaded.Players.Num(), 4);
    TestEqual(TEXT("Slot display name"), Reloaded.Players[0].DisplayName, FString(TEXT("人类玩家")));
    TestEqual(TEXT("Slot control"), static_cast<uint8>(Reloaded.Players[2].Control), static_cast<uint8>(EAkUGCRpgPlayerControl::Computer));
    TestEqual(TEXT("Slot handicap"), Reloaded.Players[1].Handicap, 1.5, 0.0001);
    TestTrue(TEXT("Slot start location"), Reloaded.Players[1].StartLocation.Equals(FVector(100.0, 200.0, 0.0)));
    TestEqual(TEXT("Entity owner survives"), Reloaded.Entities[1].Owner, FName(TEXT("player_3")));
    TestTrue(TEXT("Canonical JSON stable"), FAkUGCRpgDocumentCodec::ToJson(Reloaded, RoundJson, &Error) && RoundJson == Json);
    const auto* Found = AkUGCRpgFindPlayer(Reloaded, TEXT("player_2"));
    TestNotNull(TEXT("Find player"), Found);
    const FLinearColor Red = AkUGCRpgPlayerColorValue(EAkUGCRpgPlayerColor::Red);
    TestTrue(TEXT("Slot colour table"), AkUGCRpgPlayerColorValue(Reloaded.Players[0].Color).Equals(Red));

    FAkUGCRpgDocument Bad = D;
    Bad.Players[3].Id = TEXT("player_2");
    TestFalse(TEXT("Duplicate slot rejected"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = D;
    Bad.Players[0].Team = AkUGCRpgLimits::MaxTeams;
    TestFalse(TEXT("Team out of range rejected"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = D;
    Bad.Players[0].Handicap = AkUGCRpgLimits::MinHandicap * 0.5;
    TestFalse(TEXT("Handicap out of range rejected"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    Bad = D;
    Bad.Entities[0].Owner = TEXT("player_9");
    TestFalse(TEXT("Unknown owner rejected"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPlayerTeamTest,"AkUGC.Core.Rpg.PlayerTeams",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPlayerTeamTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgPlayerTestsPrivate;
    FString Error;
    FAkUGCRpgRuntime Runtime;
    TestTrue(TEXT("Load"), Runtime.Load(PlayerDocument(), &Error));
    TestTrue(TEXT("Start"), Runtime.Start(&Error));

    const FAkUGCRpgPlayerState* Slot = Runtime.PlayerState(TEXT("player_1"));
    if (!TestNotNull(TEXT("Local slot"), Slot)) { return false; }
    TestEqual(TEXT("Slot team"), Slot->Team, 0);
    TestTrue(TEXT("Local player is the human slot"), Runtime.GetLocalPlayer() == FName(TEXT("player_1")));
    const FAkUGCRpgPlayerState* Closed = Runtime.PlayerState(TEXT("player_4"));
    if (!TestNotNull(TEXT("Closed slot"), Closed)) { return false; }
    TestFalse(TEXT("None control deactivates the slot"), Closed->bActive);

    const FAkUGCRpgUnitState Hero = Copy(Unit(Runtime, TEXT("hero")));
    const FAkUGCRpgUnitState Ally = Copy(Unit(Runtime, TEXT("ally")));
    const FAkUGCRpgUnitState Wolf = Copy(Unit(Runtime, TEXT("wolf_1")));
    const FAkUGCRpgUnitState Wild = Copy(Unit(Runtime, TEXT("wolf_2")));
    const FAkUGCRpgUnitState Npc = Copy(Unit(Runtime, TEXT("quest_giver")));
    const FAkUGCRpgUnitState ClosedWolf = Copy(Unit(Runtime, TEXT("wolf_3")));

    TestTrue(TEXT("Owner exposed"), Runtime.GetUnitOwner(TEXT("hero")) == FName(TEXT("player_1")));
    TestEqual(TEXT("Same team is allied"), static_cast<uint8>(Runtime.RelationBetween(Hero, Ally)), static_cast<uint8>(EAkUGCRpgRelation::Allied));
    TestEqual(TEXT("Other team is hostile"), static_cast<uint8>(Runtime.RelationBetween(Hero, Wolf)), static_cast<uint8>(EAkUGCRpgRelation::Hostile));
    TestTrue(TEXT("Other team is hostile for targeting"), Runtime.IsHostile(Hero, Wolf));
    TestTrue(TEXT("Allies do not auto-attack"), !Runtime.IsHostile(Hero, Ally));
    TestEqual(TEXT("Unowned unit falls back to its faction"), static_cast<uint8>(Runtime.RelationBetween(Hero, Wild)), static_cast<uint8>(EAkUGCRpgRelation::Hostile));
    TestEqual(TEXT("Neutral faction stays neutral"), static_cast<uint8>(Runtime.RelationBetween(Hero, Npc)), static_cast<uint8>(EAkUGCRpgRelation::Neutral));
    TestEqual(TEXT("Closed slot falls back to faction"), static_cast<uint8>(Runtime.RelationBetween(Hero, ClosedWolf)), static_cast<uint8>(EAkUGCRpgRelation::Hostile));
    TestEqual(TEXT("Unowned pair keeps old semantics"), static_cast<uint8>(Runtime.RelationBetween(Npc, Npc)), static_cast<uint8>(EAkUGCRpgRelation::Allied));

    // Handicap scales base health and outgoing damage for the whole slot.
    TestEqual(TEXT("Slot handicap scales health"), Ally.MaximumHealth, 600.0, 0.001);
    TestEqual(TEXT("Default handicap keeps health"), Hero.MaximumHealth, 300.0, 0.001);
    TestEqual(TEXT("Slot handicap scales damage"), Runtime.EffectiveAttackDamage(TEXT("ally")), 90.0, 0.001);
    TestEqual(TEXT("Default damage"), Runtime.EffectiveAttackDamage(TEXT("hero")), 45.0, 0.001);

    // Reassigning ownership re-evaluates relations without reloading the document.
    TestTrue(TEXT("Reassign owner"), Runtime.SetUnitOwner(TEXT("hero"), TEXT("player_2"), &Error));
    TestEqual(TEXT("New team is hostile"), static_cast<uint8>(Runtime.RelationBetween(Copy(Unit(Runtime, TEXT("hero"))), Ally)), static_cast<uint8>(EAkUGCRpgRelation::Hostile));
    TestTrue(TEXT("Clear owner"), Runtime.SetUnitOwner(TEXT("hero"), NAME_None, &Error));
    TestTrue(TEXT("Owner cleared"), Runtime.GetUnitOwner(TEXT("hero")).IsNone());
    TestEqual(TEXT("Unowned friendly hero sees the ally team as friendly"), static_cast<uint8>(Runtime.RelationBetween(Copy(Unit(Runtime, TEXT("hero"))), Ally)), static_cast<uint8>(EAkUGCRpgRelation::Allied));
    TestFalse(TEXT("Unknown slot rejected"), Runtime.SetUnitOwner(TEXT("hero"), TEXT("player_9"), &Error));

    // Auto-attack only picks hostile targets, so the allied hero in range never takes a swing.
    Runtime.SetUnitOwner(TEXT("hero"), TEXT("player_1"), &Error);
    const double AllyHealth = Copy(Unit(Runtime, TEXT("ally"))).CurrentHealth;
    Runtime.AdvanceTime(2.0, &Error);
    TestEqual(TEXT("Allied unit out of auto-attack"), Copy(Unit(Runtime, TEXT("ally"))).CurrentHealth, AllyHealth, 0.001);
    TestTrue(TEXT("Hostile damage command still lands"), Runtime.Damage(TEXT("hero"), TEXT("wolf_1"), 50.0, &Error));
    TestTrue(TEXT("Damage applied"), Copy(Unit(Runtime, TEXT("wolf_1"))).CurrentHealth < Wolf.CurrentHealth);
    return true;
}
#endif
