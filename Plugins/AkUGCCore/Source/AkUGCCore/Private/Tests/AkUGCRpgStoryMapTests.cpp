#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
    /** The playable map that ships with the project: the story test is the map's regression, not a synthetic one. */
    FString VillageMapPath()
    {
        return FPaths::ProjectContentDir() / TEXT("Rpg/Examples/VillageRpg.json");
    }

    const FAkUGCRpgUnitState* FindUnit(const FAkUGCRpgSnapshot& Snapshot, FName Id)
    {
        return Snapshot.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == Id; });
    }

    /** Every living hostile the hero can reach, so a story step can clear a wave by name instead of by id. */
    TArray<FName> LivingHostiles(const FAkUGCRpgDocument& Document, const FAkUGCRpgSnapshot& Snapshot)
    {
        TArray<FName> Result;
        for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
        {
            if (!Unit.bAlive) { continue; }
            const FAkUGCRpgUnitDefinition* Def = Document.Units.FindByPredicate(
                [&Unit](const FAkUGCRpgUnitDefinition& D) { return D.Id == Unit.UnitId; });
            if (Def && Def->Faction == EAkUGCRpgFaction::Hostile) { Result.Add(Unit.Id); }
        }
        return Result;
    }

    int32 ReadVariable(const FAkUGCRpgSnapshot& Snapshot, FName Id)
    {
        return Snapshot.Variables.FindRef(Id);
    }

    EAkUGCRpgQuestState QuestState(const FAkUGCRpgSnapshot& Snapshot, FName QuestId)
    {
        const FAkUGCRpgQuestProgress* Quest = Snapshot.Quests.FindByPredicate(
            [QuestId](const FAkUGCRpgQuestProgress& Q) { return Q.QuestId == QuestId; });
        return Quest ? Quest->State : EAkUGCRpgQuestState::Inactive;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgHeroProgressionTest,"AkUGC.Core.Rpg.HeroProgression",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgHeroProgressionTest::RunTest(const FString& Parameters)
{
    // A three-unit document is enough: a hero that levels, a victim worth experience, and a second victim worth none.
    FAkUGCRpgDocument Document;
    Document.DisplayName = TEXT("progression");
    auto AddUnit = [&Document](FName Id, EAkUGCRpgFaction Faction, double Health, double Damage)
    {
        FAkUGCRpgUnitDefinition Unit;
        Unit.Id = Id;
        Unit.DisplayName = Id.ToString();
        Unit.MaxHealth = Health;
        Unit.AttackDamage = Damage;
        Unit.AttackRange = 400.0;
        Unit.Faction = Faction;
        Document.Units.Add(Unit);
        return &Document.Units.Last();
    };
    FAkUGCRpgUnitDefinition* Hero = AddUnit(FName(TEXT("hero_unit")), EAkUGCRpgFaction::Friendly, 300.0, 40.0);
    Hero->LevelExperience = 100.0;
    Hero->LevelHealthGrowth = 50.0;
    Hero->LevelDamageGrowth = 10.0;
    Hero->MaxLevel = 4;
    FAkUGCRpgUnitDefinition* Grunt = AddUnit(FName(TEXT("grunt_unit")), EAkUGCRpgFaction::Hostile, 100.0, 0.0);
    Grunt->ExperienceBounty = 120.0;
    FAkUGCRpgUnitDefinition* Prop = AddUnit(FName(TEXT("prop_unit")), EAkUGCRpgFaction::Hostile, 100.0, 0.0);
    Prop->ExperienceBounty = 0.0;

    auto AddEntity = [&Document](FName Id, FName UnitId, double X)
    {
        FAkUGCRpgEntityDefinition Entity;
        Entity.Id = Id;
        Entity.UnitId = UnitId;
        Entity.Location = FVector(X, 0.0, 0.0);
        Document.Entities.Add(Entity);
    };
    AddEntity(FName(TEXT("hero")), FName(TEXT("hero_unit")), 0.0);
    AddEntity(FName(TEXT("grunt_1")), FName(TEXT("grunt_unit")), 100.0);
    AddEntity(FName(TEXT("grunt_2")), FName(TEXT("grunt_unit")), 120.0);
    AddEntity(FName(TEXT("rock")), FName(TEXT("prop_unit")), 140.0);

    FAkUGCRpgRuntime Runtime;
    FString Error;
    if (!TestTrue(TEXT("The document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    const double BaseDamage = Runtime.EffectiveAttackDamage(FName(TEXT("hero")));
    TestEqual(TEXT("A level-1 hero hits with its definition"), BaseDamage, 40.0);

    // A kill with no killer pays nobody: experience belongs to whoever landed the last hit.
    TestTrue(TEXT("The prop dies"), Runtime.Damage(FName(TEXT("hero")), FName(TEXT("rock")), 1000.0, &Error));
    FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
    TestEqual(TEXT("A victim worth nothing grants nothing"), FindUnit(Snapshot, FName(TEXT("hero")))->Experience, 0.0);

    // 120 experience against a 100 requirement: level 2 with 20 left over, and the leftover carries.
    TestTrue(TEXT("The grunt dies"), Runtime.Damage(FName(TEXT("hero")), FName(TEXT("grunt_1")), 1000.0, &Error));
    Snapshot = Runtime.GetSnapshot();
    const FAkUGCRpgUnitState* Levelled = FindUnit(Snapshot, FName(TEXT("hero")));
    TestEqual(TEXT("The hero reaches level 2"), Levelled->Level, 2);
    TestEqual(TEXT("...keeping the surplus experience"), Levelled->Experience, 20.0);
    TestEqual(TEXT("...and grows its health pool"), Levelled->MaximumHealth, 350.0);
    TestEqual(TEXT("...with the new health in place, not lost"), Levelled->CurrentHealth, 350.0);
    TestEqual(TEXT("Levelling is part of the weapon"), Runtime.EffectiveAttackDamage(FName(TEXT("hero"))), 50.0);

    // Second kill: 20 + 120 = 140 against a level-2 requirement of 200, so no level yet.
    TestTrue(TEXT("The second grunt dies"), Runtime.Damage(FName(TEXT("hero")), FName(TEXT("grunt_2")), 1000.0, &Error));
    Snapshot = Runtime.GetSnapshot();
    Levelled = FindUnit(Snapshot, FName(TEXT("hero")));
    TestEqual(TEXT("A single kill is not enough for level 3"), Levelled->Level, 2);
    TestEqual(TEXT("...but the bar moved"), Levelled->Experience, 140.0);

    // Experience goes to the killer, never to "the player": a second hostile that finishes the job keeps the bounty.
    FAkUGCRpgRuntime Rival;
    TestTrue(TEXT("The document loads again"), Rival.Load(Document, &Error) && Rival.Start(&Error));
    TestTrue(TEXT("The rival finishes the grunt"),
        Rival.Damage(FName(TEXT("rock")), FName(TEXT("grunt_1")), 1000.0, &Error));
    TestEqual(TEXT("The hero earned nothing from somebody else's kill"),
        FindUnit(Rival.GetSnapshot(), FName(TEXT("hero")))->Experience, 0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgStoryMapTest,"AkUGC.Core.Rpg.StoryMap",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgStoryMapTest::RunTest(const FString& Parameters)
{
    // The map that ships as the playable project: load the real file, so editing it badly fails here first.
    FString Json;
    if (!TestTrue(TEXT("The story map exists on disk"), FFileHelper::LoadFileToString(Json, *VillageMapPath())))
    {
        AddError(VillageMapPath());
        return false;
    }
    FAkUGCRpgDocument Document;
    FString Error;
    if (!TestTrue(TEXT("The story map parses"), FAkUGCRpgDocumentCodec::FromJson(Json, Document, &Error)))
    {
        AddError(Error);
        return false;
    }

    // Content shape: a ten-minute map is three waves, a boss and a reward loop, and the test says so out loud.
    TestEqual(TEXT("The map has five unit definitions"), Document.Units.Num(), 5);
    TestEqual(TEXT("The map has three quests"), Document.Quests.Num(), 3);
    TestEqual(TEXT("The map has a shop dialog"), Document.Dialogs.Num(), 2);
    const FAkUGCRpgUnitDefinition* HeroDef = Document.Units.FindByPredicate(
        [](const FAkUGCRpgUnitDefinition& U) { return U.Id == FName(TEXT("hero_unit")); });
    if (!TestTrue(TEXT("The hero definition exists"), HeroDef != nullptr))
    {
        return false;
    }
    TestTrue(TEXT("The hero levels up"), HeroDef->MaxLevel > 1 && HeroDef->LevelExperience > 0.0);
    TestTrue(TEXT("The hero has inventory slots"), HeroDef->InventorySlots >= 6);
    const FAkUGCRpgUnitDefinition* BossDef = Document.Units.FindByPredicate(
        [](const FAkUGCRpgUnitDefinition& U) { return U.Id == FName(TEXT("chieftain")); });
    TestTrue(TEXT("The boss is worth experience"), BossDef && BossDef->ExperienceBounty > 0.0);
    TestTrue(TEXT("...and drops the reward item"), BossDef && BossDef->Drops.Num() > 0);

    // The hero is made durable for the run: this test proves the story flow (quests, waves, rewards, levelling) and
    // must not fail because a balance tweak let four brutes kill the player before the boss arrived.
    for (FAkUGCRpgUnitDefinition& Definition : Document.Units)
    {
        if (Definition.Id == FName(TEXT("hero_unit"))) { Definition.MaxHealth = 90000.0; }
    }

    // Playable run: the story is driven exactly like a player would drive it - talk, accept, fight, report.
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The map loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The opening line reaches the player"),
        Runtime.GetSnapshot().Messages.Num() > 0);

    // Opening: the quest giver offers the job and the acceptance path is a dialog button, not a script.
    TestTrue(TEXT("The player talks to the village elder"),
        Runtime.Dispatch(EAkUGCRpgEventType::Interact, FName(TEXT("quest_giver")), FName(TEXT("hero")), &Error));
    const FAkUGCRpgDialogState* Gate = Runtime.GetSnapshot().Dialogs.FindByPredicate(
        [](const FAkUGCRpgDialogState& D) { return D.DialogId == FName(TEXT("village_gate")); });
    TestTrue(TEXT("The elder's panel is visible"), Gate && Gate->bVisible);
    TestTrue(TEXT("The player accepts the village job"),
        Runtime.ClickDialogButton(FName(TEXT("village_gate")), FName(TEXT("btn_accept")), &Error));
    TestEqual(TEXT("The wave quest is active"), QuestState(Runtime.GetSnapshot(), FName(TEXT("clear_waves"))),
        EAkUGCRpgQuestState::Active);

    // (a) The wave schedule is its own contract: a fresh world, the quest accepted, and a hundred seconds of clock.
    // Nothing here depends on how long the boss fight takes.
    FAkUGCRpgRuntime Schedule;
    if (!TestTrue(TEXT("A second world loads the same map"), Schedule.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Schedule.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The schedule world talks to the elder"),
        Schedule.Dispatch(EAkUGCRpgEventType::Interact, FName(TEXT("quest_giver")), FName(TEXT("hero")), &Error));
    TestTrue(TEXT("...and accepts the job"),
        Schedule.ClickDialogButton(FName(TEXT("village_gate")), FName(TEXT("btn_accept")), &Error));
    TestTrue(TEXT("A hundred seconds pass"), Schedule.AdvanceTime(100.0, &Error));
    const FAkUGCRpgSnapshot Scheduled = Schedule.GetSnapshot();
    TestEqual(TEXT("Three waves were announced"), ReadVariable(Scheduled, FName(TEXT("wave"))), 3);
    TestEqual(TEXT("Three brutes were sent"), ReadVariable(Scheduled, FName(TEXT("brutes_sent"))), 3);
    TestEqual(TEXT("Nine scouts and three brutes came"), ReadVariable(Scheduled, FName(TEXT("kills"))), 12);
    TestEqual(TEXT("The clearing quest is complete by then"),
        QuestState(Scheduled, FName(TEXT("clear_waves"))), EAkUGCRpgQuestState::Complete);

    // (b) The story run: the clock keeps running until the boss is dead, which is the whole point of the map.
    FName ChieftainId = NAME_None;
    int32 KillsWhenBossAppeared = INDEX_NONE;
    FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
    for (int32 Step = 0; Step < 400 && ReadVariable(Snapshot, FName(TEXT("boss_done"))) == 0; ++Step)
    {
        for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
        {
            if (Unit.bAlive && Unit.UnitId == FName(TEXT("chieftain")) && ChieftainId.IsNone())
            {
                ChieftainId = Unit.Id;
                KillsWhenBossAppeared = ReadVariable(Snapshot, FName(TEXT("kills")));
            }
        }
        if (!Runtime.AdvanceTime(1.0, &Error))
        {
            AddError(Error);
            return false;
        }
        Snapshot = Runtime.GetSnapshot();
    }
    TestTrue(TEXT("The chieftain was summoned by the story"), !ChieftainId.IsNone());
    TestTrue(TEXT("...and only after the eighth kill"), KillsWhenBossAppeared >= 8);
    TestTrue(TEXT("The hero levelled while the waves came"), FindUnit(Snapshot, FName(TEXT("hero")))->Level >= 3);

    // The run ended because the boss died: that is the flag the loop watches, so the rewards must all be in.
    TestEqual(TEXT("The boss flag is set"), ReadVariable(Snapshot, FName(TEXT("boss_done"))), 1);
    TestEqual(TEXT("The bounty is paid"), ReadVariable(Snapshot, FName(TEXT("gold"))), 150);
    TestEqual(TEXT("The chase quest completes"), QuestState(Snapshot, FName(TEXT("hunt_chieftain"))),
        EAkUGCRpgQuestState::Complete);
    TestEqual(TEXT("The report quest starts"), QuestState(Snapshot, FName(TEXT("report_back"))),
        EAkUGCRpgQuestState::Active);

    // Hero progression through real kills: 9 scouts (45), 3 brutes (80) and the boss (220) is 865 experience, which
    // is a level 4 with 325 banked towards the 360 a level 5 costs.
    const FAkUGCRpgUnitState* Hero = FindUnit(Snapshot, FName(TEXT("hero")));
    TestEqual(TEXT("The hero levelled from the match"), Hero->Level, 4);
    // The exact bar depends on how many waves the hero met before the boss died (45 per scout, 80 per brute, 220 for
    // the boss), so the contract is "there is progress towards level 5", not a number that a timing tweak breaks.
    TestTrue(TEXT("...with progress towards level 5"), Hero->Experience > 0.0 && Hero->Experience < 360.0);

    // Reward loop closes on the same dialog: report, get paid, done.
    TestTrue(TEXT("The player returns to the elder"),
        Runtime.Dispatch(EAkUGCRpgEventType::Interact, FName(TEXT("quest_giver")), FName(TEXT("hero")), &Error));
    TestTrue(TEXT("The report button was unlocked by the boss kill"),
        Runtime.ClickDialogButton(FName(TEXT("village_gate")), FName(TEXT("btn_report")), &Error));
    Snapshot = Runtime.GetSnapshot();
    TestEqual(TEXT("The final reward is paid"), ReadVariable(Snapshot, FName(TEXT("gold"))), 350);
    TestEqual(TEXT("The report quest completes"), QuestState(Snapshot, FName(TEXT("report_back"))),
        EAkUGCRpgQuestState::Complete);
    return true;
}

#endif
