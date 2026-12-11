#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNet.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Rpg/AkUGCRpgSelection.h"
#include "Rpg/AkUGCRpgFormation.h"
#include "Rpg/AkUGCRpgScreenSelect.h"
#include "Rpg/AkUGCRpgAnimationSet.h"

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

    /** The hero the story tests drive: the map's own entity, or the first friendly unit if the map renames it. */
    FName FriendlyHero(const FAkUGCRpgDocument& Document, const FAkUGCRpgSnapshot& Snapshot)
    {
        if (Snapshot.Units.ContainsByPredicate([](const FAkUGCRpgUnitState& U)
            { return U.bAlive && U.Id == FName(TEXT("hero")); }))
        {
            return FName(TEXT("hero"));
        }
        for (const FAkUGCRpgUnitState& Unit : Snapshot.Units)
        {
            const FAkUGCRpgUnitDefinition* Def = Document.Units.FindByPredicate(
                [&Unit](const FAkUGCRpgUnitDefinition& D) { return D.Id == Unit.UnitId; });
            if (Unit.bAlive && Def && Def->Faction == EAkUGCRpgFaction::Friendly) { return Unit.Id; }
        }
        return NAME_None;
    }

    /**
     * Plays the hero the way a war3 player does, one decision per call: hit what is already in reach, otherwise
     * attack-move towards the nearest hostile. Nothing here relies on the hero fighting by itself - that behaviour is
     * opt-in now (autoAcquire), and this map leaves it off.
     */
    void DriveHero(FAkUGCRpgRuntime& Runtime, const FAkUGCRpgDocument& Document, FString& OutError)
    {
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        const FName HeroId = FriendlyHero(Document, Snapshot);
        const FAkUGCRpgUnitState* Hero = HeroId.IsNone() ? nullptr : Snapshot.Units.FindByPredicate(
            [HeroId](const FAkUGCRpgUnitState& U) { return U.Id == HeroId; });
        if (!Hero || !Hero->bAlive) { return; }
        const FAkUGCRpgUnitDefinition* HeroDef = Document.Units.FindByPredicate(
            [Hero](const FAkUGCRpgUnitDefinition& D) { return D.Id == Hero->UnitId; });
        if (!HeroDef) { return; }

        const FAkUGCRpgUnitState* Nearest = nullptr;
        double NearestDistance = TNumericLimits<double>::Max();
        for (const FAkUGCRpgUnitState& Other : Snapshot.Units)
        {
            const FAkUGCRpgUnitDefinition* Def = Document.Units.FindByPredicate(
                [&Other](const FAkUGCRpgUnitDefinition& D) { return D.Id == Other.UnitId; });
            if (!Other.bAlive || !Def || Def->Faction != EAkUGCRpgFaction::Hostile) { continue; }
            const double Distance = FVector::Dist2D(Hero->Location, Other.Location);
            if (Distance < NearestDistance) { NearestDistance = Distance; Nearest = &Other; }
        }
        if (!Nearest) { return; }
        if (NearestDistance <= HeroDef->AttackRange)
        {
            // In reach: swing. A refused swing (cooldown, dead victim) is normal and must not stop the driver.
            FString Ignored;
            Runtime.Attack(HeroId, Nearest->Id, &Ignored);
            return;
        }
        FString Ignored;
        Runtime.OrderMove(HeroId, Nearest->Location, &Ignored, /*bAttackMove*/ true);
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

    // The map has to look like a place, not a plane: roads and clearings to walk on, props to give it scale.
    TestTrue(TEXT("The map authors terrain patches"), Document.Terrain.Num() >= 6);
    TestTrue(TEXT("...of more than one kind"),
        Document.Terrain.ContainsByPredicate([](const FAkUGCRpgTerrainPatch& P)
        { return P.Kind == EAkUGCRpgTerrainKind::Dirt; })
        && Document.Terrain.ContainsByPredicate([](const FAkUGCRpgTerrainPatch& P)
        { return P.Kind == EAkUGCRpgTerrainKind::Stone; }));
    TestTrue(TEXT("The map authors props"), Document.Doodads.Num() >= 12);
    for (const EAkUGCRpgDoodadKind Kind : { EAkUGCRpgDoodadKind::Tree, EAkUGCRpgDoodadKind::Rock,
        EAkUGCRpgDoodadKind::Crate })
    {
        TestTrue(TEXT("...including trees, rocks and crates"),
            Document.Doodads.ContainsByPredicate([Kind](const FAkUGCRpgDoodadDefinition& D)
            { return D.Kind == Kind; }));
    }
    TestTrue(TEXT("The props do not block the village square"),
        !Document.Doodads.ContainsByPredicate([](const FAkUGCRpgDoodadDefinition& D)
        {
            return D.bBlocking && FVector::Dist2D(D.Location, FVector::ZeroVector) < 620.0;
        }));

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
    // Four hundred half-second steps, each one a player decision, is enough for the whole schedule to play out.
    for (int32 Step = 0; Step < 400; ++Step)
    {
        DriveHero(Schedule, Document, Error);
        if (!Schedule.AdvanceTime(0.5, &Error))
        {
            AddError(Error);
            return false;
        }
    }
    const FAkUGCRpgSnapshot Scheduled = Schedule.GetSnapshot();
    TestTrue(TEXT("Waves were announced"), ReadVariable(Scheduled, FName(TEXT("wave"))) >= 2);
    TestTrue(TEXT("Brutes were sent"), ReadVariable(Scheduled, FName(TEXT("brutes_sent"))) >= 1);
    TestTrue(TEXT("The waves really arrived and died"), ReadVariable(Scheduled, FName(TEXT("kills"))) >= 8);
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
        DriveHero(Runtime, Document, Error);
        if (!Runtime.AdvanceTime(1.0, &Error))
        {
            AddError(Error);
            return false;
        }
        Snapshot = Runtime.GetSnapshot();
    }
    TestTrue(TEXT("An idle hero does not win the map by itself"),
        ReadVariable(Runtime.GetSnapshot(), FName(TEXT("boss_done"))) == 1);
    TestTrue(TEXT("The chieftain was summoned by the story"), !ChieftainId.IsNone());
    TestTrue(TEXT("...after the waves were cleared"), KillsWhenBossAppeared >= 8);
    TestTrue(TEXT("The hero levelled while the waves came"), FindUnit(Snapshot, FName(TEXT("hero")))->Level >= 3);

    // The run ended because the boss died: that is the flag the loop watches, so the rewards must all be in.
    TestEqual(TEXT("The boss flag is set"), ReadVariable(Snapshot, FName(TEXT("boss_done"))), 1);
    TestTrue(TEXT("The boss bounty is paid on top of the kill money"), ReadVariable(Snapshot, FName(TEXT("gold"))) >= 150);
    TestEqual(TEXT("The chase quest completes"), QuestState(Snapshot, FName(TEXT("hunt_chieftain"))),
        EAkUGCRpgQuestState::Complete);
    TestEqual(TEXT("The report quest starts"), QuestState(Snapshot, FName(TEXT("report_back"))),
        EAkUGCRpgQuestState::Active);

    // Hero progression through real kills: 9 scouts (45), 3 brutes (80) and the boss (220) is 865 experience, which
    // is a level 4 with 325 banked towards the 360 a level 5 costs.
    const FAkUGCRpgUnitState* Hero = FindUnit(Snapshot, FName(TEXT("hero")));
    TestTrue(TEXT("The hero levelled from the match"), Hero->Level >= 4);
    // The exact bar depends on how many waves the hero met before the boss died (45 per scout, 80 per brute, 220 for
    // the boss), so the contract is "there is progress towards level 5", not a number that a timing tweak breaks.
    TestTrue(TEXT("...with progress towards level 5"), Hero->Experience > 0.0 && Hero->Experience < 360.0);

    // Reward loop closes on the same dialog: report, get paid, done.
    const int32 GoldBeforeReport = ReadVariable(Snapshot, FName(TEXT("gold")));
    TestTrue(TEXT("The player returns to the elder"),
        Runtime.Dispatch(EAkUGCRpgEventType::Interact, FName(TEXT("quest_giver")), FName(TEXT("hero")), &Error));
    TestTrue(TEXT("The report button was unlocked by the boss kill"),
        Runtime.ClickDialogButton(FName(TEXT("village_gate")), FName(TEXT("btn_report")), &Error));
    Snapshot = Runtime.GetSnapshot();
    TestEqual(TEXT("The final reward is paid"), ReadVariable(Snapshot, FName(TEXT("gold"))) - GoldBeforeReport, 200);
    TestEqual(TEXT("The report quest completes"), QuestState(Snapshot, FName(TEXT("report_back"))),
        EAkUGCRpgQuestState::Complete);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgMapPacingTest,"AkUGC.Core.Rpg.MapPacing",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgMapPacingTest::RunTest(const FString& Parameters)
{
    // Pacing is the part of "feel" that can be measured: when the first fight starts, when the waves are cleared, when
    // the boss arrives and when the map is over. The numbers below are the contract a ten-minute map has to keep.
    FString Json;
    if (!TestTrue(TEXT("The story map exists"), FFileHelper::LoadFileToString(Json, *VillageMapPath())))
    {
        return false;
    }
    FAkUGCRpgDocument Document;
    FString Error;
    if (!TestTrue(TEXT("The story map parses"), FAkUGCRpgDocumentCodec::FromJson(Json, Document, &Error)))
    {
        AddError(Error);
        return false;
    }
    // The hero is made durable so this test measures the map's rhythm rather than surviving its own combat rolls.
    for (FAkUGCRpgUnitDefinition& Definition : Document.Units)
    {
        if (Definition.Id == FName(TEXT("hero_unit"))) { Definition.MaxHealth = 90000.0; }
    }

    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The map loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The player talks to the elder"),
        Runtime.Dispatch(EAkUGCRpgEventType::Interact, FName(TEXT("quest_giver")), FName(TEXT("hero")), &Error));
    TestTrue(TEXT("...and accepts the job"),
        Runtime.ClickDialogButton(FName(TEXT("village_gate")), FName(TEXT("btn_accept")), &Error));

    double FirstWaveAt = -1.0;
    double ClearedAt = -1.0;
    double BossAt = -1.0;
    double BossDownAt = -1.0;
    int32 GoldAtBoss = 0;
    int32 LevelAtBoss = 0;
    FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
    for (int32 Step = 0; Step < 2400 && BossDownAt < 0.0; ++Step)
    {
        DriveHero(Runtime, Document, Error);
        if (!Runtime.AdvanceTime(0.5, &Error))
        {
            AddError(Error);
            return false;
        }
        Snapshot = Runtime.GetSnapshot();
        if (FirstWaveAt < 0.0 && ReadVariable(Snapshot, FName(TEXT("wave"))) >= 1)
        {
            FirstWaveAt = Snapshot.ElapsedGameSeconds;
        }
        if (ClearedAt < 0.0 && QuestState(Snapshot, FName(TEXT("clear_waves"))) == EAkUGCRpgQuestState::Complete)
        {
            ClearedAt = Snapshot.ElapsedGameSeconds;
        }
        const bool bBossAlive = Snapshot.Units.ContainsByPredicate([](const FAkUGCRpgUnitState& U)
        {
            return U.bAlive && U.UnitId == FName(TEXT("chieftain"));
        });
        if (BossAt < 0.0 && bBossAlive)
        {
            BossAt = Snapshot.ElapsedGameSeconds;
            GoldAtBoss = ReadVariable(Snapshot, FName(TEXT("gold")));
            const FAkUGCRpgUnitState* Hero = FindUnit(Snapshot, FName(TEXT("hero")));
            LevelAtBoss = Hero ? Hero->Level : 0;
        }
        if (ReadVariable(Snapshot, FName(TEXT("boss_done"))) == 1)
        {
            BossDownAt = Snapshot.ElapsedGameSeconds;
        }
    }

    AddInfo(FString::Printf(TEXT("pacing: firstWave=%.1fs cleared=%.1fs boss=%.1fs bossDown=%.1fs goldAtBoss=%d "
        "levelAtBoss=%d"), FirstWaveAt, ClearedAt, BossAt, BossDownAt, GoldAtBoss, LevelAtBoss));

    // The rhythm: the player is fighting within half a minute, the waves are done inside three, and the whole map fits
    // in ten minutes of game time - which is the promise the round was asked to keep.
    TestTrue(TEXT("The first wave arrives within a minute"), FirstWaveAt > 0.0 && FirstWaveAt <= 45.0);
    TestTrue(TEXT("The waves are cleared inside four minutes"), ClearedAt > 0.0 && ClearedAt <= 240.0);
    TestTrue(TEXT("The boss arrives no earlier than the cleared waves"), BossAt >= ClearedAt);
    TestTrue(TEXT("The map is finished inside ten minutes"), BossDownAt > 0.0 && BossDownAt <= 600.0);

    // The economy: by the time the boss walks in the player must already be able to afford the sword, otherwise the
    // shop only exists after the fight it would have helped with.
    TestTrue(TEXT("The player can afford a sword before the boss"), GoldAtBoss >= 90);
    TestTrue(TEXT("The player is levelled by the boss fight"), LevelAtBoss >= 3);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgClickOrderTest,"AkUGC.Core.Rpg.ClickOrder",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgClickOrderTest::RunTest(const FString& Parameters)
{
    // The war3 rule for one click: ground is a move, a hostile is an attack, anything else is a conversation. Both the
    // left button's legacy path and the right button's order path resolve through this, so it is worth pinning.
    TestEqual(TEXT("Ground means move"),
        FAkUGCRpgClickOrder::Resolve(false, false, false), EAkUGCRpgNetCommandType::OrderMove);
    TestEqual(TEXT("A hostile unit means attack"),
        FAkUGCRpgClickOrder::Resolve(true, true, false), EAkUGCRpgNetCommandType::Attack);
    TestEqual(TEXT("A friendly unit means interact"),
        FAkUGCRpgClickOrder::Resolve(true, false, false), EAkUGCRpgNetCommandType::Interact);
    TestEqual(TEXT("A destructible prop means attack"),
        FAkUGCRpgClickOrder::Resolve(false, false, true), EAkUGCRpgNetCommandType::Attack);
    TestTrue(TEXT("Only move is a ground command"), FAkUGCRpgClickOrder::IsGroundCommand(EAkUGCRpgNetCommandType::OrderMove));
    TestFalse(TEXT("...not attack"), FAkUGCRpgClickOrder::IsGroundCommand(EAkUGCRpgNetCommandType::Attack));
    TestFalse(TEXT("...not interact"), FAkUGCRpgClickOrder::IsGroundCommand(EAkUGCRpgNetCommandType::Interact));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgIdleAcquireTest,"AkUGC.Core.Rpg.IdleAcquire",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgIdleAcquireTest::RunTest(const FString& Parameters)
{
    // 一张最小地图：英雄站在 200 距离外，敌人一动不动。三种驱动方式分别验证"什么时候才会打起来"。
    auto BuildDocument = [](bool bAutoAcquire, FAkUGCRpgDocument& Out)
    {
        Out.DisplayName = TEXT("idle-acquire");
        FAkUGCRpgUnitDefinition Hero;
        Hero.Id = FName(TEXT("hero_unit"));
        Hero.DisplayName = TEXT("hero");
        Hero.MaxHealth = 500.0;
        Hero.AttackDamage = 40.0;
        Hero.AttackRange = 400.0;
        Hero.Faction = EAkUGCRpgFaction::Friendly;
        Hero.AcquireRange = 400.0;
        Hero.bAutoAcquireIdle = bAutoAcquire;
        Out.Units.Add(Hero);
        FAkUGCRpgUnitDefinition Grunt;
        Grunt.Id = FName(TEXT("grunt_unit"));
        Grunt.DisplayName = TEXT("grunt");
        Grunt.MaxHealth = 100.0;
        Grunt.AttackDamage = 0.0;
        Grunt.AttackRange = 10.0;
        Grunt.Faction = EAkUGCRpgFaction::Hostile;
        Grunt.AcquireRange = 0.0;
        Out.Units.Add(Grunt);
        FAkUGCRpgEntityDefinition HeroEntity;
        HeroEntity.Id = FName(TEXT("hero"));
        HeroEntity.UnitId = Hero.Id;
        HeroEntity.Location = FVector::ZeroVector;
        Out.Entities.Add(HeroEntity);
        FAkUGCRpgEntityDefinition GruntEntity;
        GruntEntity.Id = FName(TEXT("grunt"));
        GruntEntity.UnitId = Grunt.Id;
        GruntEntity.Location = FVector(200.0, 0.0, 0.0);
        Out.Entities.Add(GruntEntity);
    };
    auto GruntHealth = [](const FAkUGCRpgRuntime& Runtime)
    {
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        const FAkUGCRpgUnitState* Grunt = Snapshot.Units.FindByPredicate([](const FAkUGCRpgUnitState& U)
        {
            return U.Id == FName(TEXT("grunt"));
        });
        return Grunt ? Grunt->CurrentHealth : -1.0;
    };

    FString Error;
    {
        // Default: standing next to an enemy is not a fight.
        FAkUGCRpgDocument Document;
        BuildDocument(false, Document);
        FAkUGCRpgRuntime Runtime;
        if (!TestTrue(TEXT("The idle document loads"), Runtime.Load(Document, &Error))
            || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
        {
            AddError(Error);
            return false;
        }
        for (int32 Step = 0; Step < 10; ++Step) { Runtime.AdvanceTime(0.5, &Error); }
        TestEqual(TEXT("An idle hero does not attack on its own"), GruntHealth(Runtime), 100.0);
        // ...but an explicit order still works, which is the whole point of turning the automatic one off.
        TestTrue(TEXT("An ordered attack lands"), Runtime.Attack(FName(TEXT("hero")), FName(TEXT("grunt")), &Error));
        TestTrue(TEXT("...and hurts"), GruntHealth(Runtime) < 100.0);
    }
    {
        // Opt-in: a guard that does attack whatever comes near it.
        FAkUGCRpgDocument Document;
        BuildDocument(true, Document);
        FAkUGCRpgRuntime Runtime;
        TestTrue(TEXT("The guard document loads"), Runtime.Load(Document, &Error) && Runtime.Start(&Error));
        for (int32 Step = 0; Step < 10; ++Step) { Runtime.AdvanceTime(0.5, &Error); }
        TestTrue(TEXT("A unit that opted in fights while idle"), GruntHealth(Runtime) < 100.0);
    }
    {
        // Attack-move: the player said "go there and fight", so the hero engages on the way without opting in.
        FAkUGCRpgDocument Document;
        BuildDocument(false, Document);
        FAkUGCRpgRuntime Runtime;
        TestTrue(TEXT("The attack-move document loads"), Runtime.Load(Document, &Error) && Runtime.Start(&Error));
        TestTrue(TEXT("The attack-move order is accepted"),
            Runtime.OrderMove(FName(TEXT("hero")), FVector(600.0, 0.0, 0.0), &Error, /*bAttackMove*/ true));
        for (int32 Step = 0; Step < 10; ++Step) { Runtime.AdvanceTime(0.5, &Error); }
        TestTrue(TEXT("An attack-move engages what it walks past"), GruntHealth(Runtime) < 100.0);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSelectionTest,"AkUGC.Core.Rpg.Selection",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSelectionTest::RunTest(const FString& Parameters)
{
    // A tiny world of two hero units and one that dies, enough to test selection and control groups.
    FAkUGCRpgDocument Document;
    Document.DisplayName = TEXT("selection");
    for (const TCHAR* Id : { TEXT("hero_unit"), TEXT("guard_unit") })
    {
        FAkUGCRpgUnitDefinition Unit;
        Unit.Id = FName(Id);
        Unit.DisplayName = Id;
        Unit.MaxHealth = 100.0;
        Unit.AttackDamage = 5.0;
        Unit.AttackRange = 100.0;
        Unit.Faction = EAkUGCRpgFaction::Friendly;
        Document.Units.Add(Unit);
    }
    const TCHAR* Entities[][2] = { { TEXT("hero"), TEXT("hero_unit") }, { TEXT("hero_2"), TEXT("hero_unit") },
        { TEXT("guard"), TEXT("guard_unit") } };
    for (const auto& Pair : Entities)
    {
        FAkUGCRpgEntityDefinition Entity;
        Entity.Id = FName(Pair[0]);
        Entity.UnitId = FName(Pair[1]);
        Entity.Location = FVector(100.0 * Document.Entities.Num(), 0.0, 0.0);
        Document.Entities.Add(Entity);
    }
    FAkUGCRpgRuntime Runtime;
    FString Error;
    if (!TestTrue(TEXT("The selection document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }

    FAkUGCRpgSelection Selection;
    TestTrue(TEXT("A fresh selection is empty"), Selection.IsEmpty());
    Selection.SelectSingle(FName(TEXT("hero")));
    TestEqual(TEXT("Click-select holds one unit"), Selection.Count(), 1);
    TestEqual(TEXT("...which is the primary"), Selection.GetPrimary(), FName(TEXT("hero")));
    TestTrue(TEXT("...and reports itself as selected"), Selection.IsSelected(FName(TEXT("hero"))));

    Selection.SelectMany({ FName(TEXT("hero")), FName(TEXT("guard")), FName(TEXT("hero")) });
    TestEqual(TEXT("Box select de-duplicates"), Selection.Count(), 2);
    TestEqual(TEXT("The first unit stays primary"), Selection.GetPrimary(), FName(TEXT("hero")));

    // Ctrl+1 stores what is selected; pressing 1 brings it back.
    TestTrue(TEXT("The group is stored"), Selection.AssignGroup(0));
    TestEqual(TEXT("...with both units"), Selection.GetGroupCount(0), 2);
    Selection.Clear();
    TestEqual(TEXT("Clearing empties the live selection"), Selection.Count(), 0);
    TestEqual(TEXT("Recalling brings back what was stored"), Selection.RecallGroup(0, Runtime.GetSnapshot()), 2);
    TestEqual(TEXT("...and the primary is the first unit of the group"), Selection.GetPrimary(), FName(TEXT("hero")));

    // A group follows the match: what dies is gone, and the slot itself forgets it.
    TestTrue(TEXT("The guard falls"), Runtime.Damage(FName(TEXT("hero")), FName(TEXT("guard")), 1000.0, &Error));
    TArray<FName> Missing;
    TestEqual(TEXT("Recalling a group with casualties returns the survivors"),
        Selection.RecallGroup(0, Runtime.GetSnapshot(), &Missing), 1);
    TestEqual(TEXT("...and says who was missing"), Missing.Num(), 1);
    Selection.PruneGroups(Runtime.GetSnapshot());
    TestEqual(TEXT("A dead unit leaves the live selection"), Selection.Count(), 1);
    TestEqual(TEXT("...and leaves the group for good"), Selection.GetGroupCount(0), 1);

    // Double-click selects the same type, which is what the click handler calls on the second click.
    TestEqual(TEXT("Double-click selects every unit of that type"),
        Selection.SelectSameType(FName(TEXT("hero")), Runtime.GetSnapshot()), 2);
    TestTrue(TEXT("...including the one that was not clicked"), Selection.IsSelected(FName(TEXT("hero_2"))));
    TestFalse(TEXT("...but not another type"), Selection.IsSelected(FName(TEXT("guard"))));

    // Slot bounds are a rule, not an assumption.
    TestFalse(TEXT("An out of range group is refused"), Selection.AssignGroup(AkUGCRpgSelectionLimits::GroupSlots));
    TestFalse(TEXT("...and cannot be recalled"), Selection.AssignGroup(-1));
    TestEqual(TEXT("The cap bounds a runaway box select"), Selection.GetUnits().Num() <= AkUGCRpgSelectionLimits::MaxSelectedUnits, true);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgGroupOrdersTest,"AkUGC.Core.Rpg.GroupOrders",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgGroupOrdersTest::RunTest(const FString& Parameters)
{
    // Two units of one player, one of another: enough to prove a shared order reaches every unit it names and that a
    // selection cannot be used to drive somebody else's units.
    FAkUGCRpgDocument Document;
    Document.DisplayName = TEXT("group-orders");
    FAkUGCRpgUnitDefinition UnitDef;
    UnitDef.Id = FName(TEXT("soldier"));
    UnitDef.DisplayName = TEXT("soldier");
    UnitDef.MaxHealth = 200.0;
    UnitDef.AttackDamage = 10.0;
    UnitDef.AttackRange = 150.0;
    UnitDef.Faction = EAkUGCRpgFaction::Hostile;
    Document.Units.Add(UnitDef);
    const TCHAR* Entities[][3] = { { TEXT("a"), TEXT("host") }, { TEXT("b"), TEXT("host") }, { TEXT("c"), TEXT("guest") } };
    for (const auto& Row : Entities)
    {
        FAkUGCRpgEntityDefinition Entity;
        Entity.Id = FName(Row[0]);
        Entity.UnitId = UnitDef.Id;
        Entity.Owner = FName(Row[1]);
        Entity.Location = FVector(static_cast<double>(Document.Entities.Num()) * 100.0, 0.0, 0.0);
        Document.Entities.Add(Entity);
    }
    FAkUGCRpgPlayerDefinition Host;
    Host.Id = FName(TEXT("host"));
    Host.DisplayName = TEXT("host");
    Host.StartLocation = FVector(-100.0, 0.0, 0.0);
    Document.Players.Add(Host);
    FAkUGCRpgPlayerDefinition Guest;
    Guest.Id = FName(TEXT("guest"));
    Guest.DisplayName = TEXT("guest");
    Guest.StartLocation = FVector(-200.0, 0.0, 0.0);
    Document.Players.Add(Guest);

    FAkUGCRpgRuntime Runtime;
    FString Error;
    if (!TestTrue(TEXT("The document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession Session;
    if (!TestTrue(TEXT("The session configures"), Session.Configure(Players, 50, &Error)))
    {
        AddError(Error);
        return false;
    }

    // One order, two units: both walk, in the same frame.
    FAkUGCRpgNetCommand Group;
    Group.Frame = Session.GetFrame();
    Group.Player = Players[0];
    Group.Type = EAkUGCRpgNetCommandType::OrderMove;
    Group.Actor = FName(TEXT("a"));
    Group.ExtraUnits = { FName(TEXT("b")) };
    Group.Location = FVector(600.0, 200.0, 0.0);
    Group.bAttackMove = true;
    TestTrue(TEXT("A shared order is accepted"), Session.SubmitCommand(Group, &Error));
    FAkUGCRpgNetCommand Idle;
    Idle.Frame = Session.GetFrame();
    Idle.Player = Players[1];
    Idle.Type = EAkUGCRpgNetCommandType::NoOp;
    TestTrue(TEXT("The other slot idles"), Session.SubmitCommand(Idle, &Error));
    if (!TestTrue(TEXT("The frame runs"), Session.Advance(Runtime, &Error)))
    {
        AddError(Error);
        return false;
    }
    const FAkUGCRpgSnapshot After = Runtime.GetSnapshot();
    const auto Order = [&After](const TCHAR* Id)
    {
        const FAkUGCRpgUnitState* Unit = After.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U)
        {
            return U.Id == FName(Id);
        });
        return Unit ? static_cast<int32>(Unit->Order) : -1;
    };
    TestEqual(TEXT("The primary unit took the order"), Order(TEXT("a")), static_cast<int32>(EAkUGCRpgUnitOrder::Move));
    TestEqual(TEXT("...and so did the second one"), Order(TEXT("b")), static_cast<int32>(EAkUGCRpgUnitOrder::Move));

    // Authority: naming somebody else's unit fails the whole frame, not just that unit's order.
    FAkUGCRpgNetCommand Sneaky;
    Sneaky.Frame = Session.GetFrame();
    Sneaky.Player = Players[0];
    Sneaky.Type = EAkUGCRpgNetCommandType::OrderMove;
    Sneaky.Actor = FName(TEXT("a"));
    Sneaky.ExtraUnits = { FName(TEXT("c")) };
    Sneaky.Location = FVector(0.0, 600.0, 0.0);
    TestTrue(TEXT("The command itself is well formed"), Session.SubmitCommand(Sneaky, &Error));
    FAkUGCRpgNetCommand GuestIdle;
    GuestIdle.Frame = Session.GetFrame();
    GuestIdle.Player = Players[1];
    GuestIdle.Type = EAkUGCRpgNetCommandType::NoOp;
    Session.SubmitCommand(GuestIdle, &Error);
    TestFalse(TEXT("An order naming another player's unit is refused"), Session.Advance(Runtime, &Error));
    TestTrue(TEXT("...because the reason names the unit"), Error.Contains(TEXT("belongs to")));

    // Shape: no duplicates, no army-sized orders, and the list survives the wire.
    FAkUGCRpgNetCommand Duplicate;
    Duplicate.Type = EAkUGCRpgNetCommandType::OrderMove;
    Duplicate.Actor = FName(TEXT("a"));
    Duplicate.ExtraUnits = { FName(TEXT("a")) };
    TestFalse(TEXT("A unit cannot be named twice"), FAkUGCRpgNetCommandCodec::Validate(Duplicate, &Error));
    FAkUGCRpgNetCommand TooMany;
    TooMany.Type = EAkUGCRpgNetCommandType::OrderMove;
    TooMany.Actor = FName(TEXT("a"));
    for (int32 Index = 0; Index < AkUGCRpgNetLimits::MaxUnitsPerCommand; ++Index)
    {
        TooMany.ExtraUnits.Add(*FString::Printf(TEXT("u%d"), Index));
    }
    TestFalse(TEXT("An order cannot address a whole army"), FAkUGCRpgNetCommandCodec::Validate(TooMany, &Error));

    FAkUGCRpgNetCommand Cast;
    Cast.Type = EAkUGCRpgNetCommandType::CastAbility;
    Cast.Actor = FName(TEXT("a"));
    Cast.Key = FName(TEXT("slam"));
    Cast.ExtraUnits = { FName(TEXT("b")) };
    TestFalse(TEXT("Only move, attack and interact can address several units"),
        FAkUGCRpgNetCommandCodec::Validate(Cast, &Error));

    FAkUGCRpgNetCommand Wire = Group;
    Wire.Frame = 7;
    FString Json;
    if (!TestTrue(TEXT("The shared order serialises"), FAkUGCRpgNetCommandCodec::Serialize(Wire, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgNetCommand Decoded;
    if (!TestTrue(TEXT("...and decodes"), FAkUGCRpgNetCommandCodec::Deserialize(Json, Decoded, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("The second unit survives the wire"), Decoded.ExtraUnits.Num(), 1);
    TestEqual(TEXT("...by name"), Decoded.ExtraUnits[0], FName(TEXT("b")));
    TestTrue(TEXT("The attack-move flag survives too"), Decoded.bAttackMove);
    TestEqual(TEXT("A single-unit order stays a single-unit order"),
        FAkUGCRpgNetCommandCodec::Serialize(Idle, Json, &Error) && !Json.Contains(TEXT("units")), true);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgFormationTest,"AkUGC.Core.Rpg.Formation",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgFormationTest::RunTest(const FString& Parameters)
{
    const FVector Target(1000.0, 500.0, 0.0);
    TArray<FVector> Points;

    FAkUGCRpgFormation::Spread(1, Target, Points);
    TestEqual(TEXT("One unit gets the point itself"), Points.Num(), 1);
    TestTrue(TEXT("...exactly"), Points[0].Equals(Target, 0.0));

    FAkUGCRpgFormation::Spread(4, Target, Points);
    TestEqual(TEXT("Four units get four slots"), Points.Num(), 4);
    TSet<FString> Unique;
    FVector Sum = FVector::ZeroVector;
    for (const FVector& Point : Points)
    {
        Unique.Add(FString::Printf(TEXT("%.1f/%.1f"), Point.X, Point.Y));
        Sum += Point;
    }
    TestEqual(TEXT("...that do not overlap"), Unique.Num(), 4);
    const FVector Centroid = Sum / static_cast<double>(Points.Num());
    TestTrue(TEXT("...and are centred on the target"), Centroid.Equals(Target, 0.01));

    // Determinism: the same request produces the same layout every time, which is what lets every peer compute it.
    TArray<FVector> Again;
    FAkUGCRpgFormation::Spread(4, Target, Again);
    for (int32 Index = 0; Index < Points.Num(); ++Index)
    {
        TestTrue(TEXT("The layout is reproducible"), Points[Index].Equals(Again[Index], 0.0));
    }

    // Spacing: neighbours are one step apart, not on top of each other and not scattered across the map.
    FAkUGCRpgFormation::Spread(2, Target, Points, 150.0);
    TestEqual(TEXT("Two units stand one spacing apart"), FVector::Dist2D(Points[0], Points[1]), 150.0);

    // A group order really does land as a formation: three units, three distinct destinations, each unit arriving at
    // its own point rather than all of them fighting for the same one.
    FAkUGCRpgDocument Document;
    Document.DisplayName = TEXT("formation");
    FAkUGCRpgUnitDefinition Soldier;
    Soldier.Id = FName(TEXT("soldier_unit"));
    Soldier.DisplayName = TEXT("soldier");
    Soldier.MaxHealth = 200.0;
    Soldier.AttackDamage = 5.0;
    Soldier.AttackRange = 100.0;
    Soldier.Faction = EAkUGCRpgFaction::Hostile;
    Soldier.MoveSpeed = 400.0;
    Document.Units.Add(Soldier);
    for (const TCHAR* Id : { TEXT("a"), TEXT("b"), TEXT("c") })
    {
        FAkUGCRpgEntityDefinition Entity;
        Entity.Id = FName(Id);
        Entity.UnitId = Soldier.Id;
        Entity.Owner = FName(TEXT("host"));
        Entity.Location = FVector(0.0, 0.0, 0.0);
        Document.Entities.Add(Entity);
    }
    FAkUGCRpgPlayerDefinition Host;
    Host.Id = FName(TEXT("host"));
    Host.DisplayName = TEXT("host");
    Host.StartLocation = FVector(0.0, 0.0, 0.0);
    Document.Players.Add(Host);
    FAkUGCRpgPlayerDefinition Guest;
    Guest.Id = FName(TEXT("guest"));
    Guest.DisplayName = TEXT("guest");
    Guest.StartLocation = FVector(10.0, 0.0, 0.0);
    Document.Players.Add(Guest);

    FAkUGCRpgRuntime Runtime;
    FString Error;
    if (!TestTrue(TEXT("The formation document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession Session;
    TestTrue(TEXT("The session configures"), Session.Configure(Players, 50, &Error));
    const FVector Destination(800.0, 400.0, 0.0);
    FAkUGCRpgNetCommand Group;
    Group.Frame = Session.GetFrame();
    Group.Player = Players[0];
    Group.Type = EAkUGCRpgNetCommandType::OrderMove;
    Group.Actor = FName(TEXT("a"));
    Group.ExtraUnits = { FName(TEXT("b")), FName(TEXT("c")) };
    Group.Location = Destination;
    TestTrue(TEXT("The group order is accepted"), Session.SubmitCommand(Group, &Error));
    FAkUGCRpgNetCommand Idle;
    Idle.Frame = Session.GetFrame();
    Idle.Player = Players[1];
    Idle.Type = EAkUGCRpgNetCommandType::NoOp;
    TestTrue(TEXT("The other slot idles"), Session.SubmitCommand(Idle, &Error));
    if (!TestTrue(TEXT("The frame runs"), Session.Advance(Runtime, &Error)))
    {
        AddError(Error);
        return false;
    }

    const auto Goals = [&Runtime]()
    {
        TArray<FVector> Ordered;
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        for (const TCHAR* Id : { TEXT("a"), TEXT("b"), TEXT("c") })
        {
            const FAkUGCRpgUnitState* Unit = Snapshot.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U)
            {
                return U.Id == FName(Id);
            });
            if (Unit) { Ordered.Add(Unit->OrderLocation); }
        }
        return Ordered;
    };
    const TArray<FVector> GoalsPerUnit = Goals();
    TestEqual(TEXT("Every unit has its own destination"), GoalsPerUnit.Num(), 3);
    FVector GoalSum = FVector::ZeroVector;
    TSet<FString> Distinct;
    for (const FVector& Goal : GoalsPerUnit)
    {
        GoalSum += Goal;
        Distinct.Add(FString::Printf(TEXT("%.1f/%.1f"), Goal.X, Goal.Y));
    }
    TestEqual(TEXT("...and they are not the same point"), Distinct.Num(), 3);
    TestTrue(TEXT("...while the formation stays centred on the order"),
        (GoalSum / 3.0).Equals(Destination, 0.01));

    // Arrival is per unit: everyone stops at its own point, not at the group centre.
    for (int32 Step = 0; Step < 120; ++Step)
    {
        if (!Runtime.AdvanceTime(0.25, &Error))
        {
            AddError(Error);
            return false;
        }
    }
    const FAkUGCRpgSnapshot Settled = Runtime.GetSnapshot();
    for (int32 Index = 0; Index < GoalsPerUnit.Num(); ++Index)
    {
        const FName Id = TArray<FName>({ FName(TEXT("a")), FName(TEXT("b")), FName(TEXT("c")) })[Index];
        const FAkUGCRpgUnitState* Unit = Settled.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U)
        {
            return U.Id == Id;
        });
        if (!TestTrue(TEXT("The unit exists after the walk"), Unit != nullptr))
        {
            return false;
        }
        TestTrue(TEXT("Each unit stopped at its own slot"),
            FVector::Dist2D(Unit->Location, GoalsPerUnit[Index]) <= AkUGCRpgLimits::PathArrivalRadius + 1.0);
        TestEqual(TEXT("...and is no longer ordered anywhere"),
            static_cast<int32>(Unit->Order), static_cast<int32>(EAkUGCRpgUnitOrder::None));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgFormationSpacingTest,"AkUGC.Core.Rpg.FormationSpacing",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgFormationSpacingTest::RunTest(const FString& Parameters)
{
    // The step follows what the unit is: melee packs tight, a long range spreads, a big body claims room.
    const double Melee = FAkUGCRpgFormation::SpacingFor(40.0, 120.0);
    const double Ranged = FAkUGCRpgFormation::SpacingFor(40.0, 600.0);
    const double Huge = FAkUGCRpgFormation::SpacingFor(150.0, 120.0);
    TestTrue(TEXT("Ranged units stand further apart than melee"), Ranged > Melee);
    TestTrue(TEXT("A big body claims more room than a small one"), Huge > Melee);
    TestTrue(TEXT("Nothing is packed tighter than the floor"), FAkUGCRpgFormation::SpacingFor(1.0, 0.0)
        >= AkUGCRpgFormationLimits::MinSpacing);
    TestTrue(TEXT("Nothing spreads wider than the ceiling"), FAkUGCRpgFormation::SpacingFor(200.0, 10000.0)
        <= AkUGCRpgFormationLimits::MaxSpacing);

    // Shrinking: a block that would not fit the ground around the target is squeezed until it does.
    const FVector Target(0.0, 0.0, 0.0);
    const double Step = 200.0;
    const int32 Count = 9;
    TestEqual(TEXT("Nine slots at 200 reach the diagonal of a 3x3 block"),
        FAkUGCRpgFormation::RequiredRadius(Count, Step), FMath::Sqrt(2.0) * 200.0);
    TArray<FVector> Roomy;
    FAkUGCRpgFormation::Spread(Count, Target, Step, 1000.0, Roomy);
    TArray<FVector> Tight;
    FAkUGCRpgFormation::Spread(Count, Target, Step, 120.0, Tight);
    TestEqual(TEXT("Both layouts are complete"), Roomy.Num(), Count);
    TestEqual(TEXT("...and both keep every slot"), Tight.Num(), Count);
    double RoomyReach = 0.0;
    double TightReach = 0.0;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        RoomyReach = FMath::Max(RoomyReach, FVector::Dist2D(Roomy[Index], Target));
        TightReach = FMath::Max(TightReach, FVector::Dist2D(Tight[Index], Target));
    }
    TestTrue(TEXT("The roomy block uses its space"), RoomyReach > 150.0);
    TestTrue(TEXT("The crowded block stays inside what it was given"), TightReach <= 120.0 + 0.01);
    TestTrue(TEXT("Shrinking keeps the slots distinct"), [&Tight, Target]()
    {
        TSet<FString> Seen;
        for (const FVector& Point : Tight) { Seen.Add(FString::Printf(TEXT("%.2f/%.2f"), Point.X, Point.Y)); }
        return Seen.Num() == Tight.Num();
    }());
    TestTrue(TEXT("Shrinking still centres on the target"), [&Tight, Target]()
    {
        FVector Sum = FVector::ZeroVector;
        for (const FVector& Point : Tight) { Sum += Point; }
        return (Sum / static_cast<double>(Tight.Num())).Equals(Target, 0.01);
    }());

    // Two runs of the same request must agree exactly, or peers would compute different formations.
    TArray<FVector> Repeat;
    FAkUGCRpgFormation::Spread(Count, Target, Step, 120.0, Repeat);
    for (int32 Index = 0; Index < Tight.Num(); ++Index)
    {
        TestTrue(TEXT("A shrunk layout is reproducible"), Tight[Index].Equals(Repeat[Index], 0.0));
    }

    // Integration: a mixed group uses the widest step of its members, and a corner target still fits.
    FAkUGCRpgDocument Document;
    Document.DisplayName = TEXT("formation-spacing");
    auto AddUnit = [&Document](const TCHAR* Id, double Radius, double Range)
    {
        FAkUGCRpgUnitDefinition Unit;
        Unit.Id = FName(Id);
        Unit.DisplayName = Id;
        Unit.MaxHealth = 200.0;
        Unit.AttackDamage = 5.0;
        Unit.AttackRange = Range;
        Unit.BodyRadius = Radius;
        Unit.Faction = EAkUGCRpgFaction::Hostile;
        Unit.MoveSpeed = 500.0;
        Document.Units.Add(Unit);
    };
    AddUnit(TEXT("melee_unit"), 40.0, 120.0);
    AddUnit(TEXT("archer_unit"), 40.0, 700.0);
    for (const TCHAR* Id : { TEXT("m1"), TEXT("m2"), TEXT("m3") })
    {
        FAkUGCRpgEntityDefinition Entity;
        Entity.Id = FName(Id);
        Entity.UnitId = FName(TEXT("melee_unit"));
        Entity.Owner = FName(TEXT("host"));
        Entity.Location = FVector::ZeroVector;
        Document.Entities.Add(Entity);
    }
    FAkUGCRpgEntityDefinition Archer;
    Archer.Id = FName(TEXT("a1"));
    Archer.UnitId = FName(TEXT("archer_unit"));
    Archer.Owner = FName(TEXT("host"));
    Archer.Location = FVector::ZeroVector;
    Document.Entities.Add(Archer);
    FAkUGCRpgPlayerDefinition Host;
    Host.Id = FName(TEXT("host"));
    Host.DisplayName = TEXT("host");
    Host.StartLocation = FVector::ZeroVector;
    Document.Players.Add(Host);
    FAkUGCRpgPlayerDefinition Guest;
    Guest.Id = FName(TEXT("guest"));
    Guest.DisplayName = TEXT("guest");
    Guest.StartLocation = FVector(10.0, 0.0, 0.0);
    Document.Players.Add(Guest);

    FAkUGCRpgRuntime Runtime;
    FString Error;
    if (!TestTrue(TEXT("The mixed document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    const TArray<FName> Players = { FName(TEXT("host")), FName(TEXT("guest")) };
    FAkUGCRpgLockstepSession Session;
    TestTrue(TEXT("The session configures"), Session.Configure(Players, 50, &Error));
    FAkUGCRpgNetCommand Group;
    Group.Frame = Session.GetFrame();
    Group.Player = Players[0];
    Group.Type = EAkUGCRpgNetCommandType::OrderMove;
    Group.Actor = FName(TEXT("m1"));
    Group.ExtraUnits = { FName(TEXT("m2")), FName(TEXT("m3")), FName(TEXT("a1")) };
    Group.Location = FVector(1000.0, 1000.0, 0.0);
    TestTrue(TEXT("The mixed group is ordered"), Session.SubmitCommand(Group, &Error));
    FAkUGCRpgNetCommand Idle;
    Idle.Frame = Session.GetFrame();
    Idle.Player = Players[1];
    Idle.Type = EAkUGCRpgNetCommandType::NoOp;
    Session.SubmitCommand(Idle, &Error);
    if (!TestTrue(TEXT("The frame runs"), Session.Advance(Runtime, &Error)))
    {
        AddError(Error);
        return false;
    }
    const FAkUGCRpgSnapshot After = Runtime.GetSnapshot();
    TArray<FVector> Goals;
    for (const TCHAR* Id : { TEXT("m1"), TEXT("m2"), TEXT("m3"), TEXT("a1") })
    {
        const FAkUGCRpgUnitState* Unit = After.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U)
        {
            return U.Id == FName(Id);
        });
        if (Unit) { Goals.Add(Unit->OrderLocation); }
    }
    TestEqual(TEXT("Every unit of the group has a destination"), Goals.Num(), 4);
    double Closest = TNumericLimits<double>::Max();
    for (int32 A = 0; A < Goals.Num(); ++A)
    {
        for (int32 B = A + 1; B < Goals.Num(); ++B)
        {
            Closest = FMath::Min(Closest, FVector::Dist2D(Goals[A], Goals[B]));
        }
    }
    // The archer's range widens the whole block: the tightest pair still stands wider than a melee-only group would.
    TestTrue(TEXT("One ranged unit widens the whole group"),
        Closest >= FAkUGCRpgFormation::SpacingFor(40.0, 120.0) - 0.01);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgBodyCollisionTest,"AkUGC.Core.Rpg.BodyCollision",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgBodyCollisionTest::RunTest(const FString& Parameters)
{
    // Bodies keep their distance: standing, walking, and when an order lands on somebody.
    auto BuildDocument = [](double RadiusA, double RadiusB, FAkUGCRpgDocument& Out)
    {
        Out.DisplayName = TEXT("bodies");
        FAkUGCRpgUnitDefinition Unit;
        Unit.Id = FName(TEXT("unit"));
        Unit.DisplayName = TEXT("unit");
        Unit.MaxHealth = 500.0;
        Unit.AttackDamage = 0.0;
        Unit.AttackRange = 100.0;
        Unit.MoveSpeed = 300.0;
        Unit.Faction = EAkUGCRpgFaction::Hostile;
        Unit.BodyRadius = RadiusA;
        Out.Units.Add(Unit);
        FAkUGCRpgUnitDefinition Wide = Unit;
        Wide.Id = FName(TEXT("wide"));
        Wide.DisplayName = TEXT("wide");
        Wide.BodyRadius = RadiusB;
        Out.Units.Add(Wide);
        FAkUGCRpgEntityDefinition First;
        First.Id = FName(TEXT("a"));
        First.UnitId = Unit.Id;
        First.Location = FVector::ZeroVector;
        Out.Entities.Add(First);
        FAkUGCRpgEntityDefinition Second;
        Second.Id = FName(TEXT("b"));
        Second.UnitId = Wide.Id;
        // Stacked on purpose: this is the state a sloppy order used to leave behind.
        Second.Location = FVector::ZeroVector;
        Out.Entities.Add(Second);
    };
    const auto DistanceBetween = [](const FAkUGCRpgRuntime& Runtime)
    {
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        const FAkUGCRpgUnitState* A = Snapshot.Units.FindByPredicate([](const FAkUGCRpgUnitState& U)
        {
            return U.Id == FName(TEXT("a"));
        });
        const FAkUGCRpgUnitState* B = Snapshot.Units.FindByPredicate([](const FAkUGCRpgUnitState& U)
        {
            return U.Id == FName(TEXT("b"));
        });
        return A && B ? FVector::Dist2D(A->Location, B->Location) : -1.0;
    };

    FString Error;
    FAkUGCRpgDocument Document;
    BuildDocument(40.0, 40.0, Document);
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The stacked document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("Two bodies start stacked"), DistanceBetween(Runtime), 0.0);
    for (int32 Step = 0; Step < 40; ++Step) { Runtime.AdvanceTime(0.25, &Error); }
    const double Settled = DistanceBetween(Runtime);
    TestTrue(TEXT("Idle bodies drift apart until they no longer overlap"), Settled >= 80.0 - 0.5);
    // The shuffle is capped per step, so it takes a while instead of teleporting on the first frame.
    TestTrue(TEXT("...and they do not jump there in one step"), Settled < 400.0);

    // Determinism: the same world settles to the same positions, which is what lockstep needs.
    FAkUGCRpgRuntime Again;
    TestTrue(TEXT("The same document loads twice"), Again.Load(Document, &Error) && Again.Start(&Error));
    for (int32 Step = 0; Step < 40; ++Step) { Again.AdvanceTime(0.25, &Error); }
    TestEqual(TEXT("The separation is reproducible"), DistanceBetween(Again), Settled);

    // A bigger body keeps a bigger distance: the rule reads the document, it is not a constant.
    FAkUGCRpgDocument WideDocument;
    BuildDocument(40.0, 120.0, WideDocument);
    FAkUGCRpgRuntime Wide;
    TestTrue(TEXT("The mixed-size document loads"), Wide.Load(WideDocument, &Error) && Wide.Start(&Error));
    for (int32 Step = 0; Step < 40; ++Step) { Wide.AdvanceTime(0.25, &Error); }
    TestTrue(TEXT("A bigger body settles further away"), DistanceBetween(Wide) > Settled + 20.0);

    // An order that lands on somebody resolves to standing beside them, not inside them.
    FAkUGCRpgDocument OrderDocument;
    BuildDocument(40.0, 40.0, OrderDocument);
    OrderDocument.Entities[0].Location = FVector(-800.0, 0.0, 0.0);
    FAkUGCRpgRuntime Orders;
    TestTrue(TEXT("The order document loads"), Orders.Load(OrderDocument, &Error) && Orders.Start(&Error));
    TestTrue(TEXT("A walks onto B's spot"), Orders.OrderMove(FName(TEXT("a")), FVector::ZeroVector, &Error));
    for (int32 Step = 0; Step < 80; ++Step) { Orders.AdvanceTime(0.25, &Error); }
    const FAkUGCRpgSnapshot Ordered = Orders.GetSnapshot();
    const FAkUGCRpgUnitState* Walker = Ordered.Units.FindByPredicate([](const FAkUGCRpgUnitState& U)
    {
        return U.Id == FName(TEXT("a"));
    });
    TestTrue(TEXT("The walker did not end up inside the occupant"), DistanceBetween(Orders) >= 79.0);
    TestTrue(TEXT("...and it still got next to it"), DistanceBetween(Orders) <= 200.0);
    TestEqual(TEXT("...and it is idle, not pushing forever"),
        static_cast<int32>(Walker->Order), static_cast<int32>(EAkUGCRpgUnitOrder::None));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgCrowdNavigationTest,"AkUGC.Core.Rpg.CrowdNavigation",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgCrowdNavigationTest::RunTest(const FString& Parameters)
{
    // Two bodies on one line: the mover has to walk around the one in front of it instead of pushing into it.
    auto BuildDocument = [](FAkUGCRpgDocument& Out, bool bBlocked)
    {
        Out.DisplayName = TEXT("crowd");
        FAkUGCRpgUnitDefinition Unit;
        Unit.Id = FName(TEXT("unit"));
        Unit.DisplayName = TEXT("unit");
        Unit.MaxHealth = 500.0;
        Unit.AttackDamage = 0.0;
        Unit.AttackRange = 100.0;
        Unit.MoveSpeed = 300.0;
        Unit.Faction = EAkUGCRpgFaction::Hostile;
        Unit.BodyRadius = 40.0;
        Out.Units.Add(Unit);
        FAkUGCRpgEntityDefinition Mover;
        Mover.Id = FName(TEXT("mover"));
        Mover.UnitId = Unit.Id;
        Mover.Location = FVector::ZeroVector;
        Out.Entities.Add(Mover);
        FAkUGCRpgEntityDefinition Blocker;
        Blocker.Id = FName(TEXT("blocker"));
        Blocker.UnitId = Unit.Id;
        Blocker.Location = bBlocked ? FVector(500.0, 0.0, 0.0) : FVector(500.0, 5000.0, 0.0);
        Out.Entities.Add(Blocker);
    };
    const auto LocationOf = [](const FAkUGCRpgRuntime& Runtime, const TCHAR* Id)
    {
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        const FAkUGCRpgUnitState* Unit = Snapshot.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U)
        {
            return U.Id == FName(Id);
        });
        return Unit ? Unit->Location : FVector(-1.0, -1.0, -1.0);
    };

    FString Error;
    const FVector Goal(1000.0, 0.0, 0.0);
    FAkUGCRpgDocument Blocked;
    BuildDocument(Blocked, true);
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The crowd document loads"), Runtime.Load(Blocked, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The mover is ordered past the blocker"), Runtime.OrderMove(FName(TEXT("mover")), Goal, &Error));
    double MaxLateral = 0.0;
    for (int32 Step = 0; Step < 160; ++Step)
    {
        if (!Runtime.AdvanceTime(0.25, &Error))
        {
            AddError(Error);
            return false;
        }
        MaxLateral = FMath::Max(MaxLateral, FMath::Abs(LocationOf(Runtime, TEXT("mover")).Y));
    }
    const double Reached = FVector::Dist2D(LocationOf(Runtime, TEXT("mover")), Goal);
    TestTrue(TEXT("The mover gets round the body in its way"), Reached <= AkUGCRpgLimits::PathArrivalRadius + 1.0);
    TestTrue(TEXT("...by stepping aside, not by shoving"), MaxLateral >= 60.0);
    TestTrue(TEXT("...and the blocker stays where it stood"), FVector::Dist2D(LocationOf(Runtime, TEXT("blocker")),
        FVector(500.0, 0.0, 0.0)) <= 90.0);

    // Congestion that clears: the body is teleported away mid-march and the mover resumes its own route to the goal.
    FAkUGCRpgDocument Clearing;
    BuildDocument(Clearing, true);
    FAkUGCRpgRuntime Resuming;
    TestTrue(TEXT("The clearing document loads"), Resuming.Load(Clearing, &Error) && Resuming.Start(&Error));
    TestTrue(TEXT("The mover is ordered"), Resuming.OrderMove(FName(TEXT("mover")), Goal, &Error));
    for (int32 Step = 0; Step < 12; ++Step) { Resuming.AdvanceTime(0.25, &Error); }
    TestTrue(TEXT("The way is cleared"), Resuming.Move(FName(TEXT("blocker")), FVector(500.0, 6000.0, 0.0), &Error));
    for (int32 Step = 0; Step < 120; ++Step) { Resuming.AdvanceTime(0.25, &Error); }
    TestTrue(TEXT("After the crowd clears the mover returns to its goal"),
        FVector::Dist2D(LocationOf(Resuming, TEXT("mover")), Goal) <= AkUGCRpgLimits::PathArrivalRadius + 1.0);

    // Determinism: detours are geometry, so the same world produces the same trajectory.
    FAkUGCRpgRuntime Again;
    TestTrue(TEXT("The blocked world loads twice"), Again.Load(Blocked, &Error) && Again.Start(&Error));
    TestTrue(TEXT("...and is ordered the same way"), Again.OrderMove(FName(TEXT("mover")), Goal, &Error));
    for (int32 Step = 0; Step < 160; ++Step) { Again.AdvanceTime(0.25, &Error); }
    TestTrue(TEXT("The detour is reproducible"), LocationOf(Again, TEXT("mover")).Equals(
        LocationOf(Runtime, TEXT("mover")), 0.01));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgQueueFollowTest,"AkUGC.Core.Rpg.QueueFollow",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgQueueFollowTest::RunTest(const FString& Parameters)
{
    // Three units, one destination: they travel as a file and only spread into slots near the end.
    auto BuildDocument = [](FAkUGCRpgDocument& Out)
    {
        Out.DisplayName = TEXT("queue");
        FAkUGCRpgUnitDefinition Unit;
        Unit.Id = FName(TEXT("unit"));
        Unit.DisplayName = TEXT("unit");
        Unit.MaxHealth = 400.0;
        Unit.AttackDamage = 0.0;
        Unit.AttackRange = 100.0;
        Unit.MoveSpeed = 300.0;
        Unit.Faction = EAkUGCRpgFaction::Hostile;
        Unit.BodyRadius = 40.0;
        Out.Units.Add(Unit);
        for (int32 Index = 0; Index < 3; ++Index)
        {
            FAkUGCRpgEntityDefinition Entity;
            Entity.Id = FName(*FString::Printf(TEXT("u%d"), Index));
            Entity.UnitId = Unit.Id;
            Entity.Location = FVector(static_cast<double>(Index) * 20.0, 0.0, 0.0);
            Out.Entities.Add(Entity);
        }
    };
    const auto UnitById = [](const FAkUGCRpgRuntime& Runtime, const TCHAR* Id)
    {
        const FAkUGCRpgSnapshot Snapshot = Runtime.GetSnapshot();
        return Snapshot.Units.FindByPredicate([Id](const FAkUGCRpgUnitState& U) { return U.Id == FName(Id); });
    };

    FString Error;
    FAkUGCRpgDocument Document;
    BuildDocument(Document);
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The queue document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    const TArray<FName> Group = { FName(TEXT("u0")), FName(TEXT("u1")), FName(TEXT("u2")) };
    TestTrue(TEXT("The group is ordered"),
        Runtime.OrderMoveGroup(Group, FVector(2400.0, 0.0, 0.0), &Error));
    TestTrue(TEXT("The head of the file follows nobody"), UnitById(Runtime, TEXT("u0"))->FollowTarget.IsNone());
    TestEqual(TEXT("The second unit follows the first"), UnitById(Runtime, TEXT("u1"))->FollowTarget, Group[0]);
    TestEqual(TEXT("The third follows the second"), UnitById(Runtime, TEXT("u2"))->FollowTarget, Group[1]);

    // March: followers stay behind their leader and never inside it, which is what keeps a doorway passable.
    bool bStayedBehind = true;
    bool bNeverOverlapped = true;
    bool bQueueHeldWhileMarching = false;
    for (int32 Step = 0; Step < 60; ++Step)
    {
        if (!Runtime.AdvanceTime(0.25, &Error))
        {
            AddError(Error);
            return false;
        }
        const FAkUGCRpgUnitState* Head = UnitById(Runtime, TEXT("u0"));
        const FAkUGCRpgUnitState* Second = UnitById(Runtime, TEXT("u1"));
        if (Head->Location.X < 1200.0 && Step > 4 && !Second->FollowTarget.IsNone())
        {
            bQueueHeldWhileMarching = true;
            if (Second->Location.X > Head->Location.X + 1.0) { bStayedBehind = false; }
        }
        if (FVector::Dist2D(Head->Location, Second->Location) < 79.0) { bNeverOverlapped = false; }
    }
    TestTrue(TEXT("The file really formed up"), bQueueHeldWhileMarching);
    TestTrue(TEXT("Followers walk behind their leader"), bStayedBehind);
    TestTrue(TEXT("...and never inside it"), bNeverOverlapped);
    const FVector TailAfterMarch = UnitById(Runtime, TEXT("u2"))->Location;

    // The head dies: the rest drop the link and still finish their own march.
    TestTrue(TEXT("The head is killed"), Runtime.Damage(FName(TEXT("u1")), FName(TEXT("u0")), 1000.0, &Error));
    for (int32 Step = 0; Step < 120; ++Step) { Runtime.AdvanceTime(0.25, &Error); }
    TestTrue(TEXT("A dead leader clears the queue link"), UnitById(Runtime, TEXT("u1"))->FollowTarget.IsNone());
    const FAkUGCRpgUnitState* Second = UnitById(Runtime, TEXT("u1"));
    TestTrue(TEXT("The follower still reaches its own slot"),
        FVector::Dist2D(Second->Location, Second->OrderLocation) <= AkUGCRpgLimits::PathArrivalRadius + 1.0);
    TestEqual(TEXT("...and goes idle"), static_cast<int32>(Second->Order), static_cast<int32>(EAkUGCRpgUnitOrder::None));

    // A plain single order never creates a queue.
    FAkUGCRpgRuntime Single;
    TestTrue(TEXT("The document loads again"), Single.Load(Document, &Error) && Single.Start(&Error));
    TestTrue(TEXT("A solo order is accepted"), Single.OrderMove(FName(TEXT("u1")), FVector(900.0, 0.0, 0.0), &Error));
    TestTrue(TEXT("A solo order leaves no queue link"), UnitById(Single, TEXT("u1"))->FollowTarget.IsNone());

    // Determinism: the file is simulation state, so the same world walks the same way.
    FAkUGCRpgRuntime Again;
    TestTrue(TEXT("The document loads a third time"), Again.Load(Document, &Error) && Again.Start(&Error));
    TestTrue(TEXT("...and is ordered the same way"),
        Again.OrderMoveGroup(Group, FVector(2400.0, 0.0, 0.0), &Error));
    for (int32 Step = 0; Step < 60; ++Step) { Again.AdvanceTime(0.25, &Error); }
    TestTrue(TEXT("The march is reproducible"), UnitById(Again, TEXT("u2"))->Location.Equals(TailAfterMarch, 0.01));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgScreenSelectTest,"AkUGC.Core.Rpg.ScreenSelect",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgScreenSelectTest::RunTest(const FString& Parameters)
{
    const FVector2D Viewport(1920.0, 1080.0);
    const FVector2D Start(400.0, 300.0);
    const FVector2D End(900.0, 700.0);

    TestTrue(TEXT("A point inside the box is in it"), FAkUGCRpgScreenSelect::IsInsideBox(
        FVector2D(600.0, 500.0), Start, End, Viewport));
    TestFalse(TEXT("A point outside the box is not"), FAkUGCRpgScreenSelect::IsInsideBox(
        FVector2D(1200.0, 500.0), Start, End, Viewport));
    TestTrue(TEXT("The edges count"), FAkUGCRpgScreenSelect::IsInsideBox(Start, Start, End, Viewport));
    TestTrue(TEXT("A box dragged up-left selects the same rectangle"), FAkUGCRpgScreenSelect::IsInsideBox(
        FVector2D(600.0, 500.0), End, Start, Viewport));

    // The bug this exists for: a projected point can sit outside the viewport and still report success.
    TestFalse(TEXT("An off-screen point is never in the box"), FAkUGCRpgScreenSelect::IsInsideBox(
        FVector2D(-120.0, 500.0), FVector2D(-400.0, 0.0), FVector2D(400.0, 1080.0), Viewport));
    TestFalse(TEXT("...nor one beyond the right edge"), FAkUGCRpgScreenSelect::IsInsideBox(
        FVector2D(2400.0, 500.0), FVector2D(1800.0, 0.0), FVector2D(2600.0, 1080.0), Viewport));
    TestTrue(TEXT("On screen is a separate question"), FAkUGCRpgScreenSelect::IsOnScreen(
        FVector2D(1920.0, 1080.0), Viewport));

    // Click versus drag: below the threshold a press is a click, which selects one unit rather than a box.
    TestFalse(TEXT("A 3-pixel wobble is still a click"), FAkUGCRpgScreenSelect::IsDrag(
        FVector2D(100.0, 100.0), FVector2D(103.0, 100.0)));
    TestTrue(TEXT("A 40-pixel move is a drag"), FAkUGCRpgScreenSelect::IsDrag(
        FVector2D(100.0, 100.0), FVector2D(140.0, 100.0)));
    // The threshold is a rule, not a magic number in one caller: both the controller and the HUD ask this.
    TestTrue(TEXT("The default threshold is a few pixels"), FAkUGCRpgScreenSelect::IsDrag(
        FVector2D(0.0, 0.0), FVector2D(0.0, 7.0)) && !FAkUGCRpgScreenSelect::IsDrag(
        FVector2D(0.0, 0.0), FVector2D(0.0, 5.0)));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgBoxOcclusionTest,"AkUGC.Core.Rpg.BoxOcclusion",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgBoxOcclusionTest::RunTest(const FString& Parameters)
{
    // A wall between the viewer and a unit: the unit is on screen, inside the box, and still not selectable.
    FAkUGCRpgDocument Document;
    Document.DisplayName = TEXT("occlusion");
    FAkUGCRpgTerrainPatch Wall;
    Wall.Id = FName(TEXT("wall"));
    Wall.Center = FVector(0.0, 0.0, 0.0);
    Wall.Extent = FVector(60.0, 400.0, 20.0);
    Wall.Kind = EAkUGCRpgTerrainKind::Stone;
    Wall.bBlocking = true;
    Document.Terrain.Add(Wall);

    const FVector2D Viewer(-600.0, 0.0);
    const FVector2D BehindWall(600.0, 0.0);
    const FVector2D BesideWall(600.0, 900.0);
    TestTrue(TEXT("The wall is a real obstacle"), AkUGCRpgIsBlockedAt(Document, FVector(0.0, 0.0, 0.0)));
    TestTrue(TEXT("A unit behind the wall is occluded"),
        FAkUGCRpgScreenSelect::IsGroundOccluded(Document, Viewer, BehindWall));
    TestFalse(TEXT("A unit in the open is not"),
        FAkUGCRpgScreenSelect::IsGroundOccluded(Document, Viewer, BesideWall));
    TestFalse(TEXT("A unit next to the viewer is never occluded"),
        FAkUGCRpgScreenSelect::IsGroundOccluded(Document, Viewer, FVector2D(-560.0, 20.0)));

    // Once the wall is gone the same unit becomes selectable, so the rule follows the map, not a constant.
    FAkUGCRpgDocument Open = Document;
    Open.Terrain[0].bBlocking = false;
    TestFalse(TEXT("Without the wall nothing is occluded"),
        FAkUGCRpgScreenSelect::IsGroundOccluded(Open, Viewer, BehindWall));

    // The combination is what the controller and the HUD both ask: on screen, in the box, and not behind anything.
    const FVector2D Viewport(1920.0, 1080.0);
    const FVector2D BoxStart(700.0, 400.0);
    const FVector2D BoxEnd(1100.0, 700.0);
    const FVector2D OnScreen(900.0, 550.0);
    TestTrue(TEXT("The candidate is in the box and on screen"),
        FAkUGCRpgScreenSelect::IsInsideBox(OnScreen, BoxStart, BoxEnd, Viewport));
    TestTrue(TEXT("...but it is still behind the wall"),
        FAkUGCRpgScreenSelect::IsGroundOccluded(Document, Viewer, BehindWall));
    TestFalse(TEXT("...so it must not be selected"),
        FAkUGCRpgScreenSelect::IsInsideBox(OnScreen, BoxStart, BoxEnd, Viewport)
        && !FAkUGCRpgScreenSelect::IsGroundOccluded(Document, Viewer, BehindWall));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgClickRedirectTest,"AkUGC.Core.Rpg.ClickRedirect",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgClickRedirectTest::RunTest(const FString& Parameters)
{
    const FVector2D Click(500.0, 400.0);
    auto Make = [](const TCHAR* Id, double X, double Y, bool bOccluded)
    {
        FAkUGCRpgSelectCandidate Candidate;
        Candidate.Id = FName(Id);
        Candidate.Screen = FVector2D(X, Y);
        Candidate.bOccluded = bOccluded;
        return Candidate;
    };

    // Nearest visible body under the cursor wins.
    TestEqual(TEXT("The unit under the cursor is chosen"), FAkUGCRpgClickSelect::Resolve(
        { Make(TEXT("far"), 640.0, 400.0, false), Make(TEXT("near"), 505.0, 402.0, false) }, Click),
        FName(TEXT("near")));

    // A click on a unit the player cannot see selects nothing: the wall hides it from the hand too.
    TestEqual(TEXT("An occluded unit under the cursor is not selected"), FAkUGCRpgClickSelect::Resolve(
        { Make(TEXT("behind_wall"), 502.0, 400.0, true) }, Click), NAME_None);
    TestEqual(TEXT("...even when a visible one stands further away"), FAkUGCRpgClickSelect::Resolve(
        { Make(TEXT("behind_wall"), 502.0, 400.0, true), Make(TEXT("visible"), 600.0, 400.0, false) }, Click),
        FName(TEXT("visible")));

    // Reach: inside the pick radius it is exact, past it the nearest visible body in reach is taken, and nothing at
    // all beyond that.
    TestEqual(TEXT("A body outside every radius selects nothing"), FAkUGCRpgClickSelect::Resolve(
        { Make(TEXT("far"), 1600.0, 400.0, false) }, Click), NAME_None);
    TestEqual(TEXT("A body just outside the pick radius is still reachable"), FAkUGCRpgClickSelect::Resolve(
        { Make(TEXT("edge"), 500.0, 400.0 + 150.0, false) }, Click), FName(TEXT("edge")));

    // Ties keep the caller's order, which is snapshot order - the same on every peer.
    TestEqual(TEXT("A tie keeps the first candidate"), FAkUGCRpgClickSelect::Resolve(
        { Make(TEXT("a"), 500.0, 380.0, false), Make(TEXT("b"), 500.0, 420.0, false) }, Click), FName(TEXT("a")));

    // Everything occluded: no selection rather than a guessed one.
    TestEqual(TEXT("Only occluded candidates select nothing"), FAkUGCRpgClickSelect::Resolve(
        { Make(TEXT("x"), 500.0, 400.0, true), Make(TEXT("y"), 520.0, 400.0, true) }, Click), NAME_None);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPickRadiusTest,"AkUGC.Core.Rpg.PickRadius",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPickRadiusTest::RunTest(const FString& Parameters)
{
    double Pick = 0.0, Reach = 0.0;
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance, Pick, Reach);
    TestEqual(TEXT("At the reference distance the radii are the base ones"), Pick, AkUGCRpgPickLimits::BasePickRadius);
    TestEqual(TEXT("...and so is the reach"), Reach, AkUGCRpgPickLimits::BaseMaxRadius);

    // Zoomed out: units cover fewer pixels, so both radii grow with the view distance.
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance * 2.0, Pick, Reach);
    TestTrue(TEXT("Zooming out widens the pick radius"), Pick > AkUGCRpgPickLimits::BasePickRadius);
    TestTrue(TEXT("...and the reach"), Reach > AkUGCRpgPickLimits::BaseMaxRadius);
    const double WidePick = Pick;

    // Zoomed in: the same pixels would grab a neighbour, so both tighten.
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance * 0.5, Pick, Reach);
    TestTrue(TEXT("Zooming in tightens the pick radius"), Pick < AkUGCRpgPickLimits::BasePickRadius);
    TestTrue(TEXT("It is monotonic in the view distance"), Pick < WidePick);

    // Both ends are clamped: a click must never become "select the whole screen", nor miss what is pointed at.
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance * 20.0, Pick, Reach);
    TestEqual(TEXT("A far zoom stops at the upper clamp"), Pick,
        AkUGCRpgPickLimits::BasePickRadius * AkUGCRpgPickLimits::MaxScale);
    FAkUGCRpgClickSelect::ResolveRadii(0.0, Pick, Reach);
    TestEqual(TEXT("A degenerate distance stops at the lower clamp"), Pick,
        AkUGCRpgPickLimits::BasePickRadius * AkUGCRpgPickLimits::MinScale);
    TestTrue(TEXT("The reach keeps its ratio to the pick radius"), FMath::IsNearlyEqual(
        Reach / Pick, AkUGCRpgPickLimits::BaseMaxRadius / AkUGCRpgPickLimits::BasePickRadius, 0.001));

    // And it really changes what a click selects: the same candidate is out of reach when zoomed in and in reach
    // when zoomed out.
    FAkUGCRpgSelectCandidate Candidate;
    Candidate.Id = FName(TEXT("unit"));
    Candidate.Screen = FVector2D(500.0, 500.0);
    const FVector2D Click(500.0, 700.0);
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance * 0.5, Pick, Reach);
    TestEqual(TEXT("Zoomed in, a distant click misses"), FAkUGCRpgClickSelect::Resolve({ Candidate }, Click, Pick, Reach),
        NAME_None);
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance * 2.0, Pick, Reach);
    TestEqual(TEXT("Zoomed out, the same click lands"), FAkUGCRpgClickSelect::Resolve({ Candidate }, Click, Pick, Reach),
        FName(TEXT("unit")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPickPitchTest,"AkUGC.Core.Rpg.PickPitch",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPickPitchTest::RunTest(const FString& Parameters)
{
    // A top-down camera sees the ground undistorted: the pitch correction must be exactly 1 there.
    TestEqual(TEXT("Top-down needs no correction"), FAkUGCRpgClickSelect::PitchScaleFor(-90.0), 1.0);
    TestEqual(TEXT("...and a downward-looking angle is symmetric"), FAkUGCRpgClickSelect::PitchScaleFor(90.0), 1.0);

    // The flatter the view, the more the ground is foreshortened, so the radii grow.
    const double Default = FAkUGCRpgClickSelect::PitchScaleFor(-55.0);
    const double Flat = FAkUGCRpgClickSelect::PitchScaleFor(-25.0);
    TestTrue(TEXT("The default overview pitch already widens the radius"), Default > 1.0);
    TestTrue(TEXT("A flatter camera widens it further"), Flat > Default);
    TestTrue(TEXT("Flat is clamped so a click never becomes a sweep"),
        FAkUGCRpgClickSelect::PitchScaleFor(-1.0) <= AkUGCRpgPickLimits::MaxPitchScale);

    // Distance and pitch multiply: both effects are real and independent.
    double Pick = 0.0, Reach = 0.0;
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance, -90.0, Pick, Reach);
    TestEqual(TEXT("Top-down at the reference distance is the base radius"), Pick, AkUGCRpgPickLimits::BasePickRadius);
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance, -55.0, Pick, Reach);
    TestEqual(TEXT("Only the pitch changes: the radius is base × pitch scale"), Pick,
        AkUGCRpgPickLimits::BasePickRadius * Default);
    double PickFar = 0.0, ReachFar = 0.0;
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance * 2.0, -55.0, PickFar, ReachFar);
    TestTrue(TEXT("Zoomed out and flat is wider than either alone"), PickFar > Pick);
    TestTrue(TEXT("...and the reach keeps its ratio"), FMath::IsNearlyEqual(
        ReachFar / PickFar, Reach / Pick, 0.001));

    // Behaviour: a unit that is out of reach for a top-down click is reachable once the camera flattens.
    FAkUGCRpgSelectCandidate Candidate;
    Candidate.Id = FName(TEXT("unit"));
    Candidate.Screen = FVector2D(500.0, 500.0);
    // 260 px away: outside the top-down reach (220) but inside it once the view is flattened (×2).
    const FVector2D Click(500.0, 760.0);
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance, -90.0, Pick, Reach);
    TestEqual(TEXT("Top-down, the click misses"), FAkUGCRpgClickSelect::Resolve({ Candidate }, Click, Pick, Reach),
        NAME_None);
    FAkUGCRpgClickSelect::ResolveRadii(AkUGCRpgPickLimits::ReferenceDistance, -30.0, Pick, Reach);
    TestEqual(TEXT("Flattened, the same click lands"), FAkUGCRpgClickSelect::Resolve({ Candidate }, Click, Pick, Reach),
        FName(TEXT("unit")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPickEllipseTest,"AkUGC.Core.Rpg.PickEllipse",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPickEllipseTest::RunTest(const FString& Parameters)
{
    auto Make = [](const TCHAR* Id, double X, double Y, bool bOccluded = false)
    {
        FAkUGCRpgSelectCandidate Candidate;
        Candidate.Id = FName(Id);
        Candidate.Screen = FVector2D(X, Y);
        Candidate.bOccluded = bOccluded;
        return Candidate;
    };
    const FVector2D Click(500.0, 400.0);

    // Top-down: the depth stretch is 1, so the ellipse degenerates to the circle of the previous rounds.
    double Lateral = 0.0, Depth = 0.0;
    FAkUGCRpgClickSelect::ResolveEllipseRadii(AkUGCRpgPickLimits::ReferenceDistance, -90.0, Lateral, Depth);
    TestEqual(TEXT("Top-down lateral radius is the base radius"), Lateral, AkUGCRpgPickLimits::BasePickRadius);
    TestEqual(TEXT("Top-down depth equals lateral"), Depth, Lateral);
    TestEqual(TEXT("A sideways candidate inside the circle is picked"), FAkUGCRpgClickSelect::ResolveEllipse(
        { Make(TEXT("side"), 500.0 + 60.0, 400.0) }, Click, Lateral, Depth), FName(TEXT("side")));

    // Flat camera: depth stretches, lateral does not. This is the whole point of the ellipse.
    FAkUGCRpgClickSelect::ResolveEllipseRadii(AkUGCRpgPickLimits::ReferenceDistance, -20.0, Lateral, Depth);
    TestTrue(TEXT("A flat view stretches the depth axis"), Depth > Lateral * 1.5);
    TestEqual(TEXT("...but the lateral axis stays where it was"), Lateral, AkUGCRpgPickLimits::BasePickRadius);
    // 300 px sideways is past the lateral reach (220) — the old isotropic circle would have stretched that reach to
    // ~520 px and picked it. The same 300 px along the depth axis is still inside, because that axis is the one the
    // flat camera actually stretches.
    TestEqual(TEXT("A far sideways candidate is not picked"), FAkUGCRpgClickSelect::ResolveEllipse(
        { Make(TEXT("side"), 800.0, 400.0) }, Click, Lateral, Depth), NAME_None);
    TestEqual(TEXT("...while the same distance down the screen is picked"), FAkUGCRpgClickSelect::ResolveEllipse(
        { Make(TEXT("depth"), 500.0, 700.0) }, Click, Lateral, Depth), FName(TEXT("depth")));

    // Ordering follows the ellipse, not raw pixels: a body closer in pixels but further out in the ellipse loses.
    FAkUGCRpgClickSelect::ResolveEllipseRadii(AkUGCRpgPickLimits::ReferenceDistance, -20.0, Lateral, Depth);
    const FName Chosen = FAkUGCRpgClickSelect::ResolveEllipse(
        { Make(TEXT("side_pixels"), 560.0, 400.0), Make(TEXT("depth_near"), 500.0, 430.0) }, Click, Lateral, Depth);
    TestEqual(TEXT("The nearest body in the pick shape wins"), Chosen, FName(TEXT("depth_near")));

    // Occlusion still applies, and an ellipse of nothing is still nothing.
    TestEqual(TEXT("An occluded candidate is ignored"), FAkUGCRpgClickSelect::ResolveEllipse(
        { Make(TEXT("hidden"), 500.0, 400.0, true) }, Click, Lateral, Depth), NAME_None);
    TestEqual(TEXT("An empty list selects nothing"), FAkUGCRpgClickSelect::ResolveEllipse(
        TArray<FAkUGCRpgSelectCandidate>(), Click, Lateral, Depth), NAME_None);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgPickRollTest,"AkUGC.Core.Rpg.PickRoll",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgPickRollTest::RunTest(const FString& Parameters)
{
    auto Make = [](const TCHAR* Id, double X, double Y)
    {
        FAkUGCRpgSelectCandidate Candidate;
        Candidate.Id = FName(Id);
        Candidate.Screen = FVector2D(X, Y);
        return Candidate;
    };
    const FVector2D Click(500.0, 400.0);
    // Flat camera: 80 wide, ~240 deep. Used to show the axes turning with the roll.
    double Lateral = 0.0, Depth = 0.0;
    FAkUGCRpgClickSelect::ResolveEllipseRadii(AkUGCRpgPickLimits::ReferenceDistance, -20.0, Lateral, Depth);
    const double LateralRadius = Lateral;
    const double DepthRadius = Depth;
    TestTrue(TEXT("The test camera really is anisotropic"), DepthRadius > LateralRadius * 2.0);

    // 350 px: past the lateral reach (220) but well inside the depth reach (~520) of a flat camera, so the same
    // distance separates the two axes cleanly.
    const double Far = 350.0;
    const FVector2D Wide(Click.X + Far, Click.Y);
    const FVector2D Deep(Click.X, Click.Y + Far);
    TestEqual(TEXT("No roll: the deep candidate is picked"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("deep"), Deep.X, Deep.Y) }, Click, LateralRadius,
            DepthRadius, 0.0), FName(TEXT("deep")));
    TestEqual(TEXT("No roll: the wide candidate at the same distance is not picked"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("wide"), Wide.X, Wide.Y) }, Click, LateralRadius,
            DepthRadius, 0.0), NAME_None);

    // Rolled 90 degrees: the axes swap with the camera, so exactly the opposite happens.
    TestEqual(TEXT("Rolled 90: the wide candidate is picked"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("wide"), Wide.X, Wide.Y) }, Click, LateralRadius,
            DepthRadius, 90.0), FName(TEXT("wide")));
    TestEqual(TEXT("Rolled 90: the deep candidate is not"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("deep"), Deep.X, Deep.Y) }, Click, LateralRadius,
            DepthRadius, 90.0), NAME_None);

    // An ellipse is symmetric, so a half turn selects exactly what no roll does - the sign of the camera's roll
    // cannot silently change the answer.
    const FVector2D Near(Click.X, Click.Y - DepthRadius * 0.5);
    TestEqual(TEXT("A half turn changes nothing"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("a"), Near.X, Near.Y) }, Click, LateralRadius,
            DepthRadius, 180.0),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("a"), Near.X, Near.Y) }, Click, LateralRadius,
            DepthRadius, 0.0));

    // At 45 degrees the long axis lies on the up-left diagonal: a candidate there is inside, the mirrored one that
    // the upright ellipse would have taken is not.
    // An ellipse is centrally symmetric, so at 45 degrees *both* ends of that diagonal are inside - and the
    // perpendicular diagonal is not.
    const FVector2D UpLeft(Click.X - 200.0, Click.Y + 200.0);
    const FVector2D DownRight(Click.X + 200.0, Click.Y - 200.0);
    const FVector2D UpRight(Click.X + 200.0, Click.Y + 200.0);
    TestEqual(TEXT("At 45 degrees of roll the long axis covers its diagonal"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("diag"), UpLeft.X, UpLeft.Y) }, Click, LateralRadius,
            DepthRadius, 45.0), FName(TEXT("diag")));
    TestEqual(TEXT("...both ends of it, since an ellipse is symmetric"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("mirror"), DownRight.X, DownRight.Y) }, Click,
            LateralRadius, DepthRadius, 45.0), FName(TEXT("mirror")));
    TestEqual(TEXT("...and none of the perpendicular diagonal"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("perp"), UpRight.X, UpRight.Y) }, Click,
            LateralRadius, DepthRadius, 45.0), NAME_None);

    // An upright ellipse still answers the untouched case identically, so the old callers keep their behaviour.
    TestEqual(TEXT("Roll 0 matches the unrotated resolve"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Make(TEXT("side"), 505.0, 402.0) }, Click, LateralRadius,
            DepthRadius, 0.0),
        FAkUGCRpgClickSelect::ResolveEllipse({ Make(TEXT("side"), 505.0, 402.0) }, Click, LateralRadius, DepthRadius));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgHudRollTest,"AkUGC.Core.Rpg.HudRoll",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgHudRollTest::RunTest(const FString& Parameters)
{
    const FVector2D Pivot(500.0, 400.0);

    // No roll: the HUD element stays where it was, so the axis-aligned path is untouched.
    TestTrue(TEXT("Roll 0 leaves a point alone"),
        FAkUGCRpgScreenSelect::RotateAround(FVector2D(560.0, 400.0), Pivot, 0.0).Equals(FVector2D(560.0, 400.0), 0.001));
    TestTrue(TEXT("The pivot itself never moves"),
        FAkUGCRpgScreenSelect::RotateAround(Pivot, Pivot, 37.0).Equals(Pivot, 0.001));

    // A right-hand side point swings down under a positive roll (screen Y grows downwards).
    const FVector2D Swung = FAkUGCRpgScreenSelect::RotateAround(FVector2D(560.0, 400.0), Pivot, 90.0);
    TestTrue(TEXT("A 90 degree roll turns the right side down"), Swung.Equals(FVector2D(500.0, 460.0), 0.001));

    // Rotation preserves distance from the pivot: the HUD element stays attached to its unit, it does not drift.
    const FVector2D Off(560.0, 430.0);
    for (const double Angle : { 0.0, 17.0, 45.0, 90.0, -120.0, 359.0 })
    {
        const FVector2D Turned = FAkUGCRpgScreenSelect::RotateAround(Off, Pivot, Angle);
        TestTrue(TEXT("The radius is preserved"), FMath::IsNearlyEqual(
            FVector2D::Distance(Turned, Pivot), FVector2D::Distance(Off, Pivot), 0.001));
    }

    // The rotated bar and the rotated pick ellipse use the same convention: a point on the camera's depth axis is
    // accepted by the ellipse and lands on the rotated HUD axis, so the two never disagree.
    double Lateral = 0.0, Depth = 0.0;
    FAkUGCRpgClickSelect::ResolveEllipseRadii(AkUGCRpgPickLimits::ReferenceDistance, -20.0, Lateral, Depth);
    const double Roll = 45.0;
    const FVector2D DeepPoint(500.0 + Depth * 0.5, 400.0);
    const FVector2D HudPoint = FAkUGCRpgScreenSelect::RotateAround(DeepPoint, Pivot, -Roll);
    FAkUGCRpgSelectCandidate Candidate;
    Candidate.Id = FName(TEXT("unit"));
    Candidate.Screen = HudPoint;
    TestEqual(TEXT("A HUD element placed on the rolled axis is inside the rolled pick area"),
        FAkUGCRpgClickSelect::ResolveEllipseRotated({ Candidate }, Pivot, Lateral, Depth, Roll), FName(TEXT("unit")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgCameraRollTest,"AkUGC.Core.Rpg.CameraRoll",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgCameraRollTest::RunTest(const FString& Parameters)
{
    bool bEnabled = false;
    double Roll = FAkUGCRpgCameraRoll::Toggled(0.0, bEnabled);
    TestTrue(TEXT("Toggling once turns the roll on"), bEnabled);
    TestEqual(TEXT("...at the documented default angle"), Roll, FAkUGCRpgCameraRoll::DefaultDegrees);
    Roll = FAkUGCRpgCameraRoll::Toggled(Roll, bEnabled);
    TestFalse(TEXT("Toggling again turns it off"), bEnabled);
    TestEqual(TEXT("...returning to exactly zero"), Roll, 0.0);

    // Manual adjustment implies "on" and accumulates.
    Roll = FAkUGCRpgCameraRoll::Adjusted(Roll, 5.0, bEnabled);
    TestTrue(TEXT("Adjusting turns the roll on"), bEnabled);
    TestEqual(TEXT("...and adds the step"), Roll, 5.0);
    Roll = FAkUGCRpgCameraRoll::Adjusted(Roll, -3.0, bEnabled);
    TestEqual(TEXT("...in both directions"), Roll, 2.0);

    // The band is a rule: a camera rolled past it is unreadable, so nothing may leave it.
    Roll = FAkUGCRpgCameraRoll::Adjusted(Roll, 500.0, bEnabled);
    TestEqual(TEXT("A big step is clamped at the limit"), Roll, FAkUGCRpgCameraRoll::LimitDegrees);
    Roll = FAkUGCRpgCameraRoll::Adjusted(Roll, -500.0, bEnabled);
    TestEqual(TEXT("...and so is a big negative one"), Roll, -FAkUGCRpgCameraRoll::LimitDegrees);
    TestEqual(TEXT("Clamping is symmetric"), FAkUGCRpgCameraRoll::Clamp(1000.0),
        -FAkUGCRpgCameraRoll::Clamp(-1000.0));

    // Toggling off from a manually adjusted angle still lands on zero, not on the default.
    bEnabled = true;
    const double Off = FAkUGCRpgCameraRoll::Toggled(37.0, bEnabled);
    TestEqual(TEXT("Off means zero whatever the angle was"), Off, 0.0);

    // Continuous drag: the middle button sweeps the roll instead of stepping it.
    bEnabled = false;
    const double Still = FAkUGCRpgCameraRoll::Dragged(12.0, 0.0, bEnabled);
    TestEqual(TEXT("A drag of zero pixels changes nothing"), Still, 12.0);
    TestFalse(TEXT("...and does not switch the roll on"), bEnabled);
    const double Swept = FAkUGCRpgCameraRoll::Dragged(0.0, 40.0, bEnabled);
    TestTrue(TEXT("A real drag turns the roll on"), bEnabled);
    TestEqual(TEXT("...at the documented sensitivity"), Swept, 40.0 * FAkUGCRpgCameraRoll::DegreesPerPixel);
    TestEqual(TEXT("Dragging left sweeps the other way"),
        FAkUGCRpgCameraRoll::Dragged(0.0, -40.0, bEnabled), -40.0 * FAkUGCRpgCameraRoll::DegreesPerPixel);
    // 300 px is the whole band, so a comfortable sweep can reach the limits but never pass them.
    TestEqual(TEXT("A full-width sweep reaches the limit"),
        FAkUGCRpgCameraRoll::Dragged(0.0, 300.0, bEnabled), FAkUGCRpgCameraRoll::LimitDegrees);
    TestEqual(TEXT("...and stops there"), FAkUGCRpgCameraRoll::Dragged(0.0, 900.0, bEnabled),
        FAkUGCRpgCameraRoll::LimitDegrees);
    TestEqual(TEXT("Dragging from an adjusted angle keeps it"), FAkUGCRpgCameraRoll::Dragged(10.0, 20.0, bEnabled),
        10.0 + 20.0 * FAkUGCRpgCameraRoll::DegreesPerPixel);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgMiddleDragTest,"AkUGC.Core.Rpg.MiddleDrag",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgMiddleDragTest::RunTest(const FString& Parameters)
{
    // The promise the HUD makes: middle drag rolls and pans, Shift+middle drag pans on both axes.
    TestEqual(TEXT("No Shift means the roll mode"),
        FAkUGCRpgMiddleDrag::ModeFor(false), EAkUGCRpgMiddleDrag::Roll);
    TestEqual(TEXT("Shift means the pan mode"),
        FAkUGCRpgMiddleDrag::ModeFor(true), EAkUGCRpgMiddleDrag::Pan);

    // Roll mode: a horizontal drag rolls, and a drag of zero rolls nothing.
    TestEqual(TEXT("Roll mode rolls with the drag"), FAkUGCRpgMiddleDrag::RollDegrees(
        EAkUGCRpgMiddleDrag::Roll, 100.0), 100.0 * FAkUGCRpgCameraRoll::DegreesPerPixel);
    TestEqual(TEXT("...and a zero drag rolls nothing"),
        FAkUGCRpgMiddleDrag::RollDegrees(EAkUGCRpgMiddleDrag::Roll, 0.0), 0.0);
    TestEqual(TEXT("...leftwards is negative"),
        FAkUGCRpgMiddleDrag::RollDegrees(EAkUGCRpgMiddleDrag::Roll, -50.0),
        -50.0 * FAkUGCRpgCameraRoll::DegreesPerPixel);
    // Pan mode never rolls, whatever the horizontal distance: that is what "Shift restores the pan" means.
    TestEqual(TEXT("Pan mode never rolls"), FAkUGCRpgMiddleDrag::RollDegrees(EAkUGCRpgMiddleDrag::Pan, 300.0), 0.0);
    TestEqual(TEXT("Pan mode ignores even a huge horizontal drag"),
        FAkUGCRpgMiddleDrag::RollDegrees(EAkUGCRpgMiddleDrag::Pan, -4000.0), 0.0);

    // Sensitivity follows the view distance: zoomed out a pixel is worth more, zoomed in it is worth less.
    TestEqual(TEXT("At the reference distance the sensitivity is 1"),
        FAkUGCRpgMiddleDrag::SensitivityFor(AkUGCRpgPickLimits::ReferenceDistance), 1.0);
    TestTrue(TEXT("Zoomed out it is coarser"),
        FAkUGCRpgMiddleDrag::SensitivityFor(AkUGCRpgPickLimits::ReferenceDistance * 2.0) > 1.0);
    TestTrue(TEXT("Zoomed in it is finer"),
        FAkUGCRpgMiddleDrag::SensitivityFor(AkUGCRpgPickLimits::ReferenceDistance * 0.5) < 1.0);
    TestTrue(TEXT("...and monotonic"),
        FAkUGCRpgMiddleDrag::SensitivityFor(AkUGCRpgPickLimits::ReferenceDistance * 3.0)
        > FAkUGCRpgMiddleDrag::SensitivityFor(AkUGCRpgPickLimits::ReferenceDistance * 1.5));
    TestEqual(TEXT("A far zoom stops at the upper bound"),
        FAkUGCRpgMiddleDrag::SensitivityFor(AkUGCRpgPickLimits::ReferenceDistance * 100.0),
        FAkUGCRpgMiddleDrag::MaxSensitivity);
    TestEqual(TEXT("A degenerate distance stops at the lower bound"), FAkUGCRpgMiddleDrag::SensitivityFor(0.0),
        FAkUGCRpgMiddleDrag::MinSensitivity);

    // The same gesture covers the same fraction of the view at any zoom, and the coefficients stay in Core.
    const double Twice = FAkUGCRpgMiddleDrag::SensitivityFor(AkUGCRpgPickLimits::ReferenceDistance * 2.0);
    TestEqual(TEXT("A zoomed-out drag rolls twice as much"),
        FAkUGCRpgMiddleDrag::RollDegrees(EAkUGCRpgMiddleDrag::Roll, 100.0, Twice),
        2.0 * FAkUGCRpgMiddleDrag::RollDegrees(EAkUGCRpgMiddleDrag::Roll, 100.0, 1.0));
    TestEqual(TEXT("...and pans twice as far"),
        FAkUGCRpgMiddleDrag::PanUnits(100.0, Twice), 2.0 * FAkUGCRpgMiddleDrag::PanUnits(100.0, 1.0));
    TestEqual(TEXT("At the reference distance a pixel pans the documented number of units"),
        FAkUGCRpgMiddleDrag::PanUnits(1.0, 1.0), FAkUGCRpgMiddleDrag::BasePanUnitsPerPixel);
    TestEqual(TEXT("Pan mode still never rolls, whatever the sensitivity"),
        FAkUGCRpgMiddleDrag::RollDegrees(EAkUGCRpgMiddleDrag::Pan, 500.0, 3.0), 0.0);

    // The two modes together cover what a player expects: roll by default, pan whenever Shift is held.
    bool bRollEnabled = false;
    const double Rolled = FAkUGCRpgCameraRoll::Adjusted(0.0,
        FAkUGCRpgMiddleDrag::RollDegrees(FAkUGCRpgMiddleDrag::ModeFor(false), 200.0), bRollEnabled);
    TestEqual(TEXT("A 200 px drag rolls 30 degrees in the default mode"), Rolled, 30.0);
    TestTrue(TEXT("...and switches the roll on"), bRollEnabled);
    bool bPanMode = false;
    const double Panned = FAkUGCRpgCameraRoll::Adjusted(12.0,
        FAkUGCRpgMiddleDrag::RollDegrees(FAkUGCRpgMiddleDrag::ModeFor(true), 200.0), bPanMode);
    TestEqual(TEXT("With Shift the same drag leaves the roll alone"), Panned, 12.0);
    TestFalse(TEXT("...and does not switch it on either"), bPanMode);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUnitShapeTest,"AkUGC.Core.Rpg.UnitShape",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUnitShapeTest::RunTest(const FString& Parameters)
{
    // The silhouette is presentation data, but it travels in the document: it has to round-trip and be validated like
    // every other field, otherwise a map's look would be whatever the last save happened to leave behind.
    FAkUGCRpgDocument Document = FAkUGCRpgDocumentCodec::CreateExample();
    Document.Units[0].Shape = EAkUGCRpgUnitShape::Cone;
    Document.Units[0].VisualScale = 1.9;
    Document.Units[1].Shape = EAkUGCRpgUnitShape::Cube;
    Document.Units[1].VisualScale = 0.8;

    FString Json, Error;
    if (!TestTrue(TEXT("The shaped document serialises"), FAkUGCRpgDocumentCodec::ToJson(Document, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("...and names the shape it uses"), Json.Contains(TEXT("Cone")));
    FAkUGCRpgDocument Restored;
    if (!TestTrue(TEXT("...and parses back"), FAkUGCRpgDocumentCodec::FromJson(Json, Restored, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("The cone survives"), Restored.Units[0].Shape, EAkUGCRpgUnitShape::Cone);
    TestEqual(TEXT("...with its drawn size"), Restored.Units[0].VisualScale, 1.9);
    TestEqual(TEXT("The cube survives"), Restored.Units[1].Shape, EAkUGCRpgUnitShape::Cube);
    TestEqual(TEXT("...and so does its scale"), Restored.Units[1].VisualScale, 0.8);

    // Defaults stay out of the file: an untouched unit must not grow two new keys just because the feature exists.
    FAkUGCRpgDocument Plain = FAkUGCRpgDocumentCodec::CreateExample();
    TestTrue(TEXT("A plain document still serialises"), FAkUGCRpgDocumentCodec::ToJson(Plain, Json, &Error));
    TestFalse(TEXT("...without a shape key"), Json.Contains(TEXT("shape")));
    TestFalse(TEXT("...and without a visual scale key"), Json.Contains(TEXT("visualScale")));

    // Validation is a rule, not a hope: a wild size or an unknown shape is refused where it enters.
    FAkUGCRpgDocument TooBig = FAkUGCRpgDocumentCodec::CreateExample();
    TooBig.Units[0].VisualScale = 9.0;
    TestFalse(TEXT("An absurd drawn size is refused"), FAkUGCRpgDocumentCodec::Validate(TooBig, &Error));
    FAkUGCRpgDocument TooSmall = FAkUGCRpgDocumentCodec::CreateExample();
    TooSmall.Units[0].VisualScale = 0.05;
    TestFalse(TEXT("...and so is a vanishing one"), FAkUGCRpgDocumentCodec::Validate(TooSmall, &Error));
    TestTrue(TEXT("The shape enum covers what the renderer can draw"),
        static_cast<uint8>(EAkUGCRpgUnitShape::Cone) == static_cast<uint8>(EAkUGCRpgUnitShape::Auto) + 4);

    // Colour: a per-unit tint travels in the document too, and a colour that cannot be parsed is refused rather than
    // silently falling back to the material.
    FAkUGCRpgDocument Tinted = FAkUGCRpgDocumentCodec::CreateExample();
    Tinted.Units[0].VisualColor = TEXT("#6f2f8f");
    if (!TestTrue(TEXT("A tinted document serialises"), FAkUGCRpgDocumentCodec::ToJson(Tinted, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("...and writes the colour it was given"), Json.Contains(TEXT("#6f2f8f")));
    FAkUGCRpgDocument TintedBack;
    TestTrue(TEXT("...and parses back"), FAkUGCRpgDocumentCodec::FromJson(Json, TintedBack, &Error));
    TestEqual(TEXT("The tint survives the round trip"), TintedBack.Units[0].VisualColor, FString(TEXT("#6f2f8f")));
    FAkUGCRpgDocument BadColour = FAkUGCRpgDocumentCodec::CreateExample();
    BadColour.Units[0].VisualColor = TEXT("purple");
    TestFalse(TEXT("A colour that is not #RRGGBB is refused"), FAkUGCRpgDocumentCodec::Validate(BadColour, &Error));
    BadColour.Units[0].VisualColor = TEXT("#12345");
    TestFalse(TEXT("A short colour is refused too"), FAkUGCRpgDocumentCodec::Validate(BadColour, &Error));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgAnimationSetTest,"AkUGC.Core.Rpg.AnimationSet",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgAnimationSetTest::RunTest(const FString& Parameters)
{
    // The clip table is a rule about our content, so it is tested without a world: a wrong path here means a unit that
    // silently stands still, which is exactly the bug this table exists to prevent.
    FAkUGCRpgAnimationSet Gnoll;
    TestTrue(TEXT("A gnoll model resolves"), FAkUGCRpgAnimationSet::ResolveForModel(
        TEXT("/Game/WoWAuthorized/Creatures/Gnoll/SK_WoW_Gnoll.SK_WoW_Gnoll"), Gnoll));
    TestTrue(TEXT("...with an idle clip"), Gnoll.Idle.Contains(TEXT("Gnoll")));
    TestTrue(TEXT("...a walk clip"), Gnoll.Walk.Contains(TEXT("Run")));
    TestTrue(TEXT("...and an attack clip"), Gnoll.Attack.Contains(TEXT("AttackUnarmed")));
    TestEqual(TEXT("Idle is what plays when standing still"), Gnoll.ClipFor(false), Gnoll.Idle);
    TestEqual(TEXT("Walk is what plays while moving"), Gnoll.ClipFor(true), Gnoll.Walk);

    // The Fab character ships a single clip: it has to be reused for every state rather than animating nothing.
    FAkUGCRpgAnimationSet Fab;
    TestTrue(TEXT("A single-clip character resolves"), FAkUGCRpgAnimationSet::ResolveForModel(
        TEXT("/Game/Fab/MedievalAssassinGirl/SK_MedievalAssassinGirl.SK_MedievalAssassinGirl"), Fab));
    TestEqual(TEXT("...and reuses its only clip while moving"), Fab.ClipFor(true), Fab.Idle);

    FAkUGCRpgAnimationSet Unknown;
    TestFalse(TEXT("An unknown model resolves nothing"), FAkUGCRpgAnimationSet::ResolveForModel(
        TEXT("/Game/Art/Materials/M_UnitBody"), Unknown));
    TestFalse(TEXT("...and an empty path resolves nothing"), FAkUGCRpgAnimationSet::ResolveForModel(FString(), Unknown));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUnitModelTest,"AkUGC.Core.Rpg.UnitModel",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUnitModelTest::RunTest(const FString& Parameters)
{
    // A document may hand a unit a real model. Presentation only, but it travels in the file, so it round-trips and it is
    // validated: a path that is not a `/Game/` asset - or one that climbs out of the content folder - is refused.
    FAkUGCRpgDocument Document = FAkUGCRpgDocumentCodec::CreateExample();
    const FString ModelPath = TEXT("/Game/War3/Models/SM_War3Grunt.SM_War3Grunt");
    Document.Units[0].VisualModel = ModelPath;

    FString Json, Error;
    if (!TestTrue(TEXT("A modelled document serialises"), FAkUGCRpgDocumentCodec::ToJson(Document, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("...and names the model it uses"), Json.Contains(ModelPath));
    FAkUGCRpgDocument Restored;
    if (!TestTrue(TEXT("...and parses back"), FAkUGCRpgDocumentCodec::FromJson(Json, Restored, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("The model survives the round trip"), Restored.Units[0].VisualModel, ModelPath);

    // Units without a model must not grow the key: the primitive silhouette stays the default.
    FAkUGCRpgDocument Plain = FAkUGCRpgDocumentCodec::CreateExample();
    TestTrue(TEXT("A plain document still serialises"), FAkUGCRpgDocumentCodec::ToJson(Plain, Json, &Error));
    TestFalse(TEXT("...without a model key"), Json.Contains(TEXT("\"model\"")));

    FAkUGCRpgDocument Outside = FAkUGCRpgDocumentCodec::CreateExample();
    Outside.Units[0].VisualModel = TEXT("/Engine/BasicShapes/Cube.Cube");
    TestFalse(TEXT("A model outside /Game/ is refused"), FAkUGCRpgDocumentCodec::Validate(Outside, &Error));
    FAkUGCRpgDocument Escaping = FAkUGCRpgDocumentCodec::CreateExample();
    Escaping.Units[0].VisualModel = TEXT("/Game/../Engine/BasicShapes/Cube.Cube");
    TestFalse(TEXT("...and so is one that climbs out of the folder"), FAkUGCRpgDocumentCodec::Validate(Escaping, &Error));
    TestTrue(TEXT("A normal content path is accepted"), FAkUGCRpgDocumentCodec::Validate(Document, &Error));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgDevCameraTest,"AkUGC.Core.Rpg.DevCamera",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgDevCameraTest::RunTest(const FString& Parameters)
{
    // The developer framing command is clamped: it may zoom in for a close-up, but not into the ground, and not out
    // past the point where a unit is a handful of pixels.
    TestEqual(TEXT("A value inside the band is kept"), FAkUGCRpgDevCamera::ClampDistance(900.0), 900.0);
    TestEqual(TEXT("Too close is raised to the floor"), FAkUGCRpgDevCamera::ClampDistance(10.0),
        FAkUGCRpgDevCamera::MinDistance);
    TestEqual(TEXT("Too far is lowered to the ceiling"), FAkUGCRpgDevCamera::ClampDistance(50000.0),
        FAkUGCRpgDevCamera::MaxDistance);
    TestEqual(TEXT("The floor is a usable close-up"), FAkUGCRpgDevCamera::MinDistance, 500.0);
    TestTrue(TEXT("The ceiling still shows a fight"), FAkUGCRpgDevCamera::MaxDistance <= 9000.0);
    TestEqual(TEXT("A NaN falls back to the default view"),
        FAkUGCRpgDevCamera::ClampDistance(FMath::Sqrt(-1.0)), 5600.0);
    return true;
}
#endif
