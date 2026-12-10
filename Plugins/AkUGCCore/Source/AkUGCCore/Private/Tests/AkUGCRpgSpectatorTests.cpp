#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgSpectator.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgSpectatorTestsPrivate
{
    FAkUGCRpgSnapshot SnapshotWith(const TArray<TPair<FName, bool>>& Units)
    {
        FAkUGCRpgSnapshot Snapshot;
        for (int32 Index = 0; Index < Units.Num(); ++Index)
        {
            FAkUGCRpgUnitState State;
            State.Id = FName(*FString::Printf(TEXT("unit_%d"), Index));
            State.UnitId = Units[Index].Key;
            State.bAlive = Units[Index].Value;
            State.CurrentHealth = Units[Index].Value ? 50.0 : 0.0;
            State.MaximumHealth = 100.0;
            Snapshot.Units.Add(State);
        }
        return Snapshot;
    }

    FAkUGCRpgDocument DocumentWith(const TArray<TPair<FName, EAkUGCRpgFaction>>& Units)
    {
        FAkUGCRpgDocument Document;
        for (const TPair<FName, EAkUGCRpgFaction>& Entry : Units)
        {
            FAkUGCRpgUnitDefinition Definition;
            Definition.Id = Entry.Key;
            Definition.Faction = Entry.Value;
            Document.Units.Add(Definition);
        }
        return Document;
    }
}

/**
 * A spectator owns no seat, so the only thing it can be given is an accurate reading of the match.
 *
 * The panel numbers live here rather than in the HUD so the drag of "which side is winning" is computed once, is
 * testable, and cannot drift between what the player sees and what a probe logs.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorPanelTest,"AkUGC.Core.Rpg.SpectatorPanel",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorPanelTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSpectatorTestsPrivate;
    const FName Hero(TEXT("hero"));
    const FName Wolf(TEXT("wolf"));
    const FName Npc(TEXT("npc"));
    const FAkUGCRpgDocument Document = DocumentWith({ { Hero, EAkUGCRpgFaction::Friendly },
        { Wolf, EAkUGCRpgFaction::Hostile }, { Npc, EAkUGCRpgFaction::Neutral } });
    const FAkUGCRpgSnapshot Snapshot = SnapshotWith({ { Hero, true }, { Wolf, true }, { Wolf, false },
        { Npc, true } });

    const FAkUGCRpgSpectatorSummary All = FAkUGCRpgSpectatorPanel::Build(Snapshot, Document, 120,
        EAkUGCRpgSpectatorFollow::All);
    TestEqual(TEXT("The frame is whatever the net layer said"), All.Frame, 120);
    TestEqual(TEXT("Friendly units are counted"), All.FriendlyTotal, 1);
    TestEqual(TEXT("...and their survivors"), All.FriendlyAlive, 1);
    TestEqual(TEXT("Hostile units are counted"), All.HostileTotal, 2);
    TestEqual(TEXT("...including the dead one in the total"), All.HostileAlive, 1);
    TestEqual(TEXT("Neutral units are counted"), All.NeutralTotal, 1);

    // Following a side is the panel's only control, and it only changes what the *focus* line says.
    const FAkUGCRpgSpectatorSummary Hostile = FAkUGCRpgSpectatorPanel::Build(Snapshot, Document, 120,
        EAkUGCRpgSpectatorFollow::Hostile);
    TestEqual(TEXT("Following the hostile side counts its units"), Hostile.FocusTotal, 2);
    TestEqual(TEXT("...and its survivors"), Hostile.FocusAlive, 1);
    TestTrue(TEXT("...and reports the lowest health among them"),
        FMath::IsNearlyEqual(Hostile.FocusLowestHealth, 0.5, 0.01));
    TestEqual(TEXT("Following does not change the other counters"), Hostile.FriendlyAlive, 1);
    TestTrue(TEXT("The focus is named for the player"), Hostile.FocusName.Contains(TEXT("敌")));

    // An empty side is not a division by zero: it reads 100% because there is nothing at risk.
    const FAkUGCRpgSpectatorSummary Empty = FAkUGCRpgSpectatorPanel::Build(FAkUGCRpgSnapshot(), Document, 0,
        EAkUGCRpgSpectatorFollow::Friendly);
    TestEqual(TEXT("An empty snapshot has no units"), Empty.FocusTotal, 0);
    TestTrue(TEXT("...and no lowest health to report"), FMath::IsNearlyEqual(Empty.FocusLowestHealth, 1.0));

    // A unit with no definition still counts, as neutral: it exists in the world even if the document lost it.
    const FAkUGCRpgSnapshot Orphan = SnapshotWith({ { FName(TEXT("ghost")), true } });
    const FAkUGCRpgSpectatorSummary OrphanSummary = FAkUGCRpgSpectatorPanel::Build(Orphan, Document, 1,
        EAkUGCRpgSpectatorFollow::All);
    TestEqual(TEXT("An unknown unit is counted as neutral"), OrphanSummary.NeutralTotal, 1);

    // The one control cycles and wraps.
    TestEqual(TEXT("All cycles to Friendly"), (int32)FAkUGCRpgSpectatorPanel::NextFollow(
        EAkUGCRpgSpectatorFollow::All), (int32)EAkUGCRpgSpectatorFollow::Friendly);
    TestEqual(TEXT("Neutral wraps back to All"), (int32)FAkUGCRpgSpectatorPanel::NextFollow(
        EAkUGCRpgSpectatorFollow::Neutral), (int32)EAkUGCRpgSpectatorFollow::All);

    // The text is what a probe log and the HUD both show.
    const FString Line = FAkUGCRpgSpectatorPanel::Describe(Hostile);
    TestTrue(TEXT("The line names the frame"), Line.Contains(TEXT("120")));
    TestTrue(TEXT("...the friendly side"), Line.Contains(TEXT("友方 1/1")));
    TestTrue(TEXT("...the hostile side"), Line.Contains(TEXT("敌方 1/2")));
    TestTrue(TEXT("...and the follow state"), Line.Contains(TEXT("跟随")));
    TestTrue(TEXT("An unstarted match says so"), FAkUGCRpgSpectatorPanel::Describe(
        FAkUGCRpgSpectatorPanel::Build(FAkUGCRpgSnapshot(), Document, INDEX_NONE,
            EAkUGCRpgSpectatorFollow::All)).Contains(TEXT("未开始")));
    return true;
}
/**
 * Following a side has to move the view, and it has to move it smoothly.
 *
 * The centroid is the honest answer to "where is that side" - a fixed point would lose the fight as soon as it walks
 * away. The blend is the other half: a camera that cuts on every switch is worse than one that does not follow at all.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorCameraTest,"AkUGC.Core.Rpg.SpectatorCamera",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorCameraTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSpectatorTestsPrivate;
    const FName Hero(TEXT("hero"));
    const FName Wolf(TEXT("wolf"));
    const FAkUGCRpgDocument Document = DocumentWith({ { Hero, EAkUGCRpgFaction::Friendly },
        { Wolf, EAkUGCRpgFaction::Hostile } });

    FAkUGCRpgSnapshot Snapshot;
    FAkUGCRpgUnitState FriendlyA;
    FriendlyA.Id = TEXT("hero_1");
    FriendlyA.UnitId = Hero;
    FriendlyA.bAlive = true;
    FriendlyA.Location = FVector(100.0, 0.0, 0.0);
    FAkUGCRpgUnitState FriendlyB = FriendlyA;
    FriendlyB.Id = TEXT("hero_2");
    FriendlyB.Location = FVector(300.0, 0.0, 0.0);
    FAkUGCRpgUnitState Hostile = FriendlyA;
    Hostile.Id = TEXT("wolf_1");
    Hostile.UnitId = Wolf;
    Hostile.Location = FVector(0.0, 900.0, 0.0);
    Snapshot.Units = { FriendlyA, FriendlyB, Hostile };

    FAkUGCRpgSpectatorCamera Camera;
    Camera.SetFollow(EAkUGCRpgSpectatorFollow::Friendly);
    TestEqual(TEXT("A switch requests a retarget"), Camera.GetRetargets(), 1);
    const FVector First = Camera.Tick(0.1, Snapshot, Document);
    TestTrue(TEXT("The camera has something to look at"), Camera.HasTarget());
    TestEqual(TEXT("It averages the followed side only"), Camera.GetTargetUnits(), 2);
    TestTrue(TEXT("The target is the centroid of that side"),
        Camera.GetTarget().Equals(FVector(200.0, 0.0, 0.0), 0.01));
    TestTrue(TEXT("A fresh switch is still blending, so the view lags behind"), First.X < 200.0 - 0.01);

    for (int32 Step = 0; Step < 20; ++Step)
    {
        Camera.Tick(0.1, Snapshot, Document);
    }
    TestTrue(TEXT("The blend completes"), FMath::IsNearlyEqual(Camera.GetBlend(), 1.0, 0.001));
    TestTrue(TEXT("...and the view sits on the centroid"),
        Camera.GetFocus().Equals(FVector(200.0, 0.0, 0.0), 0.01));

    const FVector Before = Camera.GetFocus();
    Camera.SetFollow(EAkUGCRpgSpectatorFollow::Hostile);
    TestEqual(TEXT("Switching counts as a retarget"), Camera.GetRetargets(), 2);
    TestEqual(TEXT("...and restarts the blend"), Camera.GetBlend(), 0.0);
    const FVector AfterSwitch = Camera.Tick(0.1, Snapshot, Document);
    TestTrue(TEXT("The new target is the other side's centroid"),
        Camera.GetTarget().Equals(FVector(0.0, 900.0, 0.0), 0.01));
    // One tick into the blend the view has left the old point but is nowhere near the new one: that is the cut being
    // smoothed out, and it is the whole reason the blend exists.
    TestTrue(TEXT("The view has left the old side"), AfterSwitch.Y > 1.0);
    TestTrue(TEXT("...but has not jumped to the new one"), AfterSwitch.Y < 900.0 - 1.0);
    TestTrue(TEXT("...and it did not teleport through the origin"), AfterSwitch.Size() > 1.0);
    TestTrue(TEXT("The old side's coordinate is still on the way out"), AfterSwitch.X > 0.0);
    (void)Before;
    for (int32 Step = 0; Step < 20; ++Step)
    {
        Camera.Tick(0.1, Snapshot, Document);
    }
    TestTrue(TEXT("It settles on the new side"), Camera.GetFocus().Equals(FVector(0.0, 900.0, 0.0), 0.5));

    FAkUGCRpgSnapshot Dead = Snapshot;
    for (FAkUGCRpgUnitState& Unit : Dead.Units)
    {
        Unit.bAlive = false;
    }
    const FVector Held = Camera.Tick(0.1, Dead, Document);
    TestFalse(TEXT("A wiped side has no target"), Camera.HasTarget());
    TestTrue(TEXT("...and the view stays where it was"), Held.Equals(Camera.GetFocus(), 0.01));
    TestTrue(TEXT("...which is not the origin"), Held.Size() > 1.0);
    TestEqual(TEXT("No units were counted"), Camera.GetTargetUnits(), 0);
    return true;
}

/**
 * Following a hero, not a battle line.
 *
 * Centroid mode reads a fight; focus mode reads a *unit*, which is what a player usually wants when they say "follow
 * that hero". Strength is current health - the one number the document already declares - and ties break on the unit
 * id, so two spectators (or two builds) pick the same unit.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorFocusTest,"AkUGC.Core.Rpg.SpectatorFocus",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorFocusTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSpectatorTestsPrivate;
    const FName Hero(TEXT("hero"));
    const FAkUGCRpgDocument Document = DocumentWith({ { Hero, EAkUGCRpgFaction::Friendly } });
    FAkUGCRpgSnapshot Snapshot = SnapshotWith({ { Hero, true }, { Hero, true }, { Hero, true } });
    Snapshot.Units[0].Id = TEXT("hero_a");
    Snapshot.Units[0].CurrentHealth = 40.0;
    Snapshot.Units[0].Location = FVector(0.0, 0.0, 0.0);
    Snapshot.Units[1].Id = TEXT("hero_b");
    Snapshot.Units[1].CurrentHealth = 90.0;
    Snapshot.Units[1].Location = FVector(500.0, 0.0, 0.0);
    Snapshot.Units[2].Id = TEXT("hero_c");
    Snapshot.Units[2].CurrentHealth = 10.0;
    Snapshot.Units[2].Location = FVector(-500.0, 0.0, 0.0);

    FAkUGCRpgSpectatorCamera Camera;
    Camera.SetFollow(EAkUGCRpgSpectatorFollow::Friendly);
    TestEqual(TEXT("The camera starts on the centroid"), (int32)Camera.GetMode(),
        (int32)EAkUGCRpgSpectatorMode::Centroid);
    for (int32 Step = 0; Step < 12; ++Step)
    {
        Camera.Tick(0.1, Snapshot, Document);
    }
    TestTrue(TEXT("Centroid mode looks between the units"),
        Camera.GetFocus().Equals(FVector(0.0, 0.0, 0.0), 0.5));
    TestTrue(TEXT("No unit is followed in centroid mode"), Camera.GetFocusUnit().IsNone());

    // Switching to focus mode retargets onto the healthiest unit, blending from where the camera is.
    Camera.CycleMode();
    TestEqual(TEXT("The mode cycles to focus"), (int32)Camera.GetMode(),
        (int32)EAkUGCRpgSpectatorMode::FocusUnit);
    TestEqual(TEXT("Switching modes restarts the blend"), Camera.GetBlend(), 0.0);
    Camera.Tick(0.1, Snapshot, Document);
    TestEqual(TEXT("The healthiest unit is followed"), Camera.GetFocusUnit(), FName(TEXT("hero_b")));
    // The score is health x weight x distance falloff, so it is strictly below the raw health.
    TestTrue(TEXT("...its score is health times the falloff"),
        FMath::IsNearlyEqual(Camera.GetFocusScore(), 90.0 * (1.0 / (1.0 + 500.0 / FAkUGCRpgSpectatorCamera::FalloffRadius)),
            0.01));
    TestTrue(TEXT("...and the target is where it stands"),
        Camera.GetTarget().Equals(FVector(500.0, 0.0, 0.0), 0.01));
    for (int32 Step = 0; Step < 12; ++Step)
    {
        Camera.Tick(0.1, Snapshot, Document);
    }
    TestTrue(TEXT("The camera settles on that unit"),
        Camera.GetFocus().Equals(FVector(500.0, 0.0, 0.0), 0.5));
    TestTrue(TEXT("The description names the unit"), Camera.Describe().Contains(TEXT("hero_b")));

    // When the strongest unit dies the focus moves to the next one, without leaving focus mode.
    Snapshot.Units[1].bAlive = false;
    Camera.Tick(0.1, Snapshot, Document);
    TestEqual(TEXT("The focus follows the living"), Camera.GetFocusUnit(), FName(TEXT("hero_a")));
    TestEqual(TEXT("...and stays in focus mode"), (int32)Camera.GetMode(),
        (int32)EAkUGCRpgSpectatorMode::FocusUnit);

    // Everything dead: no target, keep the last view, and say so.
    for (FAkUGCRpgUnitState& Unit : Snapshot.Units)
    {
        Unit.bAlive = false;
    }
    Camera.Tick(0.1, Snapshot, Document);
    TestFalse(TEXT("A wiped side has no target in focus mode"), Camera.HasTarget());
    TestTrue(TEXT("...and the description says nothing is observable"),
        Camera.Describe().Contains(TEXT("无可观察")));

    // Cycling twice returns to centroid mode, and the description switches back with it.
    Camera.CycleMode();
    TestEqual(TEXT("Cycling twice returns to centroid"), (int32)Camera.GetMode(),
        (int32)EAkUGCRpgSpectatorMode::Centroid);
    TestTrue(TEXT("The centroid description names the mode"), Camera.Describe().Contains(TEXT("质心")));
    return true;
}

/**
 * What a spectator watches is a decision the document gets a vote in.
 *
 * Health alone cannot tell a boss from a grunt, and distance alone would ignore the fight that matters. The score is
 * health x the document's threat weight x distance falloff: the document says what is important, the geometry says
 * what is in front of the viewer, and a weight of zero says "never".
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorThreatTest,"AkUGC.Core.Rpg.SpectatorThreat",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorThreatTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSpectatorTestsPrivate;
    const FName Grunt(TEXT("grunt"));
    const FName Boss(TEXT("boss"));
    const FName Scenery(TEXT("scenery"));
    FAkUGCRpgDocument Document = DocumentWith({ { Grunt, EAkUGCRpgFaction::Hostile }, { Boss, EAkUGCRpgFaction::Hostile },
        { Scenery, EAkUGCRpgFaction::Hostile } });
    for (FAkUGCRpgUnitDefinition& Definition : Document.Units)
    {
        Definition.ThreatWeight = Definition.Id == Boss ? 5.0 : (Definition.Id == Scenery ? 0.0 : 1.0);
    }

    FAkUGCRpgSnapshot Snapshot;
    FAkUGCRpgUnitState GruntUnit;
    GruntUnit.Id = TEXT("grunt_1");
    GruntUnit.UnitId = Grunt;
    GruntUnit.bAlive = true;
    GruntUnit.CurrentHealth = 200.0;
    GruntUnit.Location = FVector(0.0, 0.0, 0.0);
    FAkUGCRpgUnitState BossUnit = GruntUnit;
    BossUnit.Id = TEXT("boss_1");
    BossUnit.UnitId = Boss;
    BossUnit.CurrentHealth = 100.0;
    BossUnit.Location = FVector(4000.0, 0.0, 0.0);
    FAkUGCRpgUnitState SceneryUnit = GruntUnit;
    SceneryUnit.Id = TEXT("scenery_1");
    SceneryUnit.UnitId = Scenery;
    SceneryUnit.CurrentHealth = 100000.0;
    SceneryUnit.Location = FVector(10.0, 0.0, 0.0);
    Snapshot.Units = { GruntUnit, BossUnit, SceneryUnit };

    FAkUGCRpgSpectatorCamera Camera;
    Camera.SetFollow(EAkUGCRpgSpectatorFollow::Hostile);
    Camera.SetMode(EAkUGCRpgSpectatorMode::FocusUnit);
    Camera.SetFocusAnchor(FVector(0.0, 0.0, 0.0));
    Camera.Tick(0.1, Snapshot, Document);
    TestEqual(TEXT("A far boss does not outrank the grunt in front of the viewer"), Camera.GetFocusUnit(),
        FName(TEXT("grunt_1")));

    // Move the viewer next to the boss and the weight decides: 100 x 5 x ~1 beats 200 x 1 x 0.5.
    Camera.SetFocusAnchor(FVector(4000.0, 0.0, 0.0));
    Camera.Tick(0.1, Snapshot, Document);
    TestEqual(TEXT("The weighted boss wins when the viewer is beside it"), Camera.GetFocusUnit(),
        FName(TEXT("boss_1")));
    TestTrue(TEXT("...and its score carries the weight"),
        Camera.GetFocusScore() > 400.0);

    // A zero weight is "never worth watching", even at zero distance and enormous health.
    Document.Units.FindByPredicate([](const FAkUGCRpgUnitDefinition& Candidate)
    {
        return Candidate.Id == FName(TEXT("scenery"));
    })->ThreatWeight = 0.0;
    TestTrue(TEXT("A zero-weight unit scores nothing"),
        FMath::IsNearlyEqual(Camera.ScoreFor(SceneryUnit, Document), 0.0, 0.001));
    Camera.SetFocusAnchor(FVector(10.0, 0.0, 0.0));
    Camera.Tick(0.1, Snapshot, Document);
    TestNotEqual(TEXT("...and is never chosen"), Camera.GetFocusUnit(), FName(TEXT("scenery_1")));

    // The weight survives a document round trip, which is what makes it authorable rather than hard-coded.
    FAkUGCRpgDocument Example = FAkUGCRpgDocumentCodec::CreateExample();
    FAkUGCRpgDocument Edited = Example;
    if (!TestTrue(TEXT("The example document has units"), Edited.Units.Num() > 0))
    {
        return false;
    }
    Edited.Units[0].ThreatWeight = 5.0;
    FString Json;
    FString Error;
    if (!TestTrue(TEXT("The document serializes"), FAkUGCRpgDocumentCodec::ToJson(Edited, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgDocument Restored;
    if (!TestTrue(TEXT("...and parses back"), FAkUGCRpgDocumentCodec::FromJson(Json, Restored, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The threat weight round-trips"), FMath::IsNearlyEqual(Restored.Units[0].ThreatWeight, 5.0, 0.001));
    TestTrue(TEXT("A document that never mentions the weight keeps the default"),
        FMath::IsNearlyEqual(Example.Units[0].ThreatWeight, 1.0, 0.001));

    // A negative weight is treated as "never" rather than trusted: the score cannot go below zero.
    FAkUGCRpgDocument Negative = Document;
    Negative.Units.FindByPredicate([](const FAkUGCRpgUnitDefinition& Candidate)
    {
        return Candidate.Id == FName(TEXT("grunt"));
    })->ThreatWeight = -1.0;
    TestTrue(TEXT("A negative weight scores nothing"),
        FMath::IsNearlyEqual(Camera.ScoreFor(GruntUnit, Negative), 0.0, 0.001));
    return true;
}

/**
 * The thing that just did something is the thing worth watching - for a few seconds.
 *
 * A static weight says "the boss matters"; it cannot say "the boss just cast its ultimate". Boosts are the temporal
 * half: an event adds weight, the weight decays on its own, and a unit crossing into near-death earns exactly one
 * boost (the crossing is the interesting part, not the state, or a unit at 1% health would be boosted forever).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorBoostTest,"AkUGC.Core.Rpg.SpectatorBoost",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorBoostTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSpectatorTestsPrivate;
    const FName Grunt(TEXT("grunt"));
    const FAkUGCRpgDocument Document = DocumentWith({ { Grunt, EAkUGCRpgFaction::Hostile } });

    FAkUGCRpgSnapshot Snapshot = SnapshotWith({ { Grunt, true }, { Grunt, true } });
    Snapshot.Units[0].Id = TEXT("weak");
    Snapshot.Units[0].CurrentHealth = 40.0;
    Snapshot.Units[0].Location = FVector(0.0, 0.0, 0.0);
    Snapshot.Units[1].Id = TEXT("strong");
    Snapshot.Units[1].CurrentHealth = 100.0;
    Snapshot.Units[1].Location = FVector(0.0, 0.0, 0.0);

    FAkUGCRpgSpectatorCamera Camera;
    Camera.SetFollow(EAkUGCRpgSpectatorFollow::Hostile);
    Camera.SetMode(EAkUGCRpgSpectatorMode::FocusUnit);
    Camera.Tick(0.1, Snapshot, Document);
    TestEqual(TEXT("Without a boost the strong unit wins"), Camera.GetFocusUnit(), FName(TEXT("strong")));
    TestTrue(TEXT("An unboosted unit has a neutral multiplier"), FMath::IsNearlyEqual(Camera.GetBoost(TEXT("weak")), 1.0));

    // An event lifts the weak unit above the strong one.
    Camera.NoteEvent(TEXT("weak"), 5.0);
    TestTrue(TEXT("The boost raises the multiplier"), Camera.GetBoost(TEXT("weak")) > 5.0);
    Camera.Tick(0.1, Snapshot, Document);
    TestEqual(TEXT("A boosted unit becomes the focus"), Camera.GetFocusUnit(), FName(TEXT("weak")));
    TestEqual(TEXT("One unit is boosted"), Camera.GetBoostedUnits(), 1);

    // It decays: a 5.0 boost needs about twelve seconds to fade under the 0.01 floor, then the map is cleaned up.
    for (int32 Step = 0; Step < 150; ++Step)
    {
        Camera.Tick(0.1, Snapshot, Document);
    }
    TestTrue(TEXT("The boost fades"), Camera.GetBoost(TEXT("weak")) < 1.05);
    TestEqual(TEXT("...and the map is cleaned up"), Camera.GetBoostedUnits(), 0);
    TestEqual(TEXT("The strong unit is back in focus"), Camera.GetFocusUnit(), FName(TEXT("strong")));

    // Crossing into near death earns a boost exactly once, not on every tick spent below the threshold.
    FAkUGCRpgSpectatorCamera Dying;
    Dying.SetFollow(EAkUGCRpgSpectatorFollow::Hostile);
    Dying.SetMode(EAkUGCRpgSpectatorMode::FocusUnit);
    FAkUGCRpgSnapshot Healthy = SnapshotWith({ { Grunt, true } });
    Healthy.Units[0].Id = TEXT("hero");
    Healthy.Units[0].CurrentHealth = 100.0;
    Healthy.Units[0].MaximumHealth = 100.0;
    Dying.Tick(0.1, Healthy, Document);
    TestTrue(TEXT("A healthy unit is not boosted"), FMath::IsNearlyEqual(Dying.GetBoost(TEXT("hero")), 1.0));
    FAkUGCRpgSnapshot Hurt = Healthy;
    Hurt.Units[0].CurrentHealth = 20.0;
    Dying.Tick(0.1, Hurt, Document);
    TestTrue(TEXT("Crossing into near death boosts the unit"), Dying.GetBoost(TEXT("hero")) > 3.0);
    const double AfterCrossing = Dying.GetBoost(TEXT("hero"));
    for (int32 Step = 0; Step < 5; ++Step)
    {
        Dying.Tick(0.1, Hurt, Document);
    }
    TestTrue(TEXT("Staying near death does not boost again"),
        Dying.GetBoost(TEXT("hero")) < AfterCrossing);
    return true;
}

/**
 * The simulation publishes what happened; the spectator decides what it is worth.
 *
 * Events carry a monotonic `Sequence`, so a consumer can ask "what is new since I last looked" instead of diffing
 * snapshots - which is the only way a bounded event ring can be read without replaying old news as new.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorEventsTest,"AkUGC.Core.Rpg.SpectatorEvents",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorEventsTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSpectatorTestsPrivate;
    const FName Hero(TEXT("hero"));
    const FAkUGCRpgDocument Document = DocumentWith({ { Hero, EAkUGCRpgFaction::Friendly } });
    FAkUGCRpgSnapshot Snapshot = SnapshotWith({ { Hero, true }, { Hero, true } });
    Snapshot.Units[0].Id = TEXT("caster");
    Snapshot.Units[0].Location = FVector(0.0, 0.0, 0.0);
    Snapshot.Units[1].Id = TEXT("other");
    Snapshot.Units[1].Location = FVector(1000.0, 0.0, 0.0);

    FAkUGCRpgSpectatorCamera Camera;
    Camera.SetFollow(EAkUGCRpgSpectatorFollow::Friendly);
    Camera.SetMode(EAkUGCRpgSpectatorMode::FocusUnit);
    Camera.Tick(0.1, Snapshot, Document);
    TestTrue(TEXT("Nothing is boosted before any event"), FMath::IsNearlyEqual(Camera.GetBoost(TEXT("caster")), 1.0));

    // A cast is worth watching: the caster gets the cast boost and becomes the focus.
    FAkUGCRpgCombatEvent Cast;
    Cast.Type = EAkUGCRpgCombatEventType::AbilityCast;
    Cast.Source = TEXT("caster");
    Cast.Ability = TEXT("bolt");
    Cast.Sequence = 1;
    Snapshot.CombatEvents.Add(Cast);
    Snapshot.CombatEventSequence = 1;
    Camera.Tick(0.1, Snapshot, Document);
    TestTrue(TEXT("A cast boosts the caster"), Camera.GetBoost(TEXT("caster")) > 2.0);
    TestEqual(TEXT("...and makes it the focus"), Camera.GetFocusUnit(), FName(TEXT("caster")));

    // Reading the same snapshot again must not re-apply the event.
    const double AfterCast = Camera.GetBoost(TEXT("caster"));
    Camera.Tick(0.1, Snapshot, Document);
    TestTrue(TEXT("The same event is not applied twice"), Camera.GetBoost(TEXT("caster")) < AfterCast);

    // A kill is the bigger moment, and it boosts whoever dealt it.
    FAkUGCRpgCombatEvent Kill;
    Kill.Type = EAkUGCRpgCombatEventType::Kill;
    Kill.Source = TEXT("caster");
    Kill.Target = TEXT("other");
    Kill.Sequence = 2;
    Snapshot.CombatEvents.Add(Kill);
    Snapshot.CombatEventSequence = 2;
    Camera.Tick(0.1, Snapshot, Document);
    TestTrue(TEXT("A kill boosts the killer harder than a cast"),
        Camera.GetBoost(TEXT("caster")) > AfterCast + 2.0);

    // A kill with no source (an environment death) boosts nobody, and must not crash the observer.
    FAkUGCRpgCombatEvent OrphanKill;
    OrphanKill.Type = EAkUGCRpgCombatEventType::Kill;
    OrphanKill.Target = TEXT("other");
    OrphanKill.Sequence = 3;
    Snapshot.CombatEvents.Add(OrphanKill);
    Snapshot.CombatEventSequence = 3;
    Camera.Tick(0.1, Snapshot, Document);
    TestTrue(TEXT("A source-less event still ticks"), Camera.GetBoost(TEXT("other")) < 1.01);
    return true;
}

/**
 * A kill event has to say who did it, or the camera has nothing to look at.
 *
 * "Somebody died" is noise; "this unit killed that one" is the moment a spectator wants to see. The killer travels
 * from whatever dealt the blow - an attack, an ability, a direct Damage call - into the event stream.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSpectatorKillSourceTest,"AkUGC.Core.Rpg.SpectatorKillSource",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSpectatorKillSourceTest::RunTest(const FString& Parameters)
{
    FAkUGCRpgDocument Document = FAkUGCRpgDocumentCodec::CreateExample();
    FString Error;
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("The example document loads"), Runtime.Load(Document, &Error))
        || !TestTrue(TEXT("...and starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    const FAkUGCRpgSnapshot Before = Runtime.GetSnapshot();
    const FAkUGCRpgUnitState* Hero = Before.Units.FindByPredicate([](const FAkUGCRpgUnitState& Unit)
    {
        return Unit.bAlive && Unit.Id.ToString().StartsWith(TEXT("hero"));
    });
    const FAkUGCRpgUnitState* Wolf = Before.Units.FindByPredicate([](const FAkUGCRpgUnitState& Unit)
    {
        return Unit.bAlive && Unit.Id.ToString().StartsWith(TEXT("wolf"));
    });
    if (!TestNotNull(TEXT("The example has a hero"), Hero) || !TestNotNull(TEXT("...and a wolf"), Wolf))
    {
        return false;
    }
    const FName HeroId = Hero->Id;
    const FName WolfId = Wolf->Id;
    TestEqual(TEXT("No events before anybody does anything"), Runtime.GetSnapshot().CombatEventSequence, 0);

    // A lethal hit from the hero: the event must name the hero as the killer.
    if (!TestTrue(TEXT("The hero can damage the wolf"),
            Runtime.Damage(HeroId, WolfId, 100000.0, &Error)))
    {
        AddError(Error);
        return false;
    }
    const FAkUGCRpgSnapshot After = Runtime.GetSnapshot();
    TestTrue(TEXT("A kill produces an event"), After.CombatEventSequence >= 1);
    const FAkUGCRpgCombatEvent* Kill = After.CombatEvents.FindByPredicate([](const FAkUGCRpgCombatEvent& Event)
    {
        return Event.Type == EAkUGCRpgCombatEventType::Kill;
    });
    if (!TestNotNull(TEXT("The kill event is there"), Kill))
    {
        return false;
    }
    TestEqual(TEXT("The killer is named"), Kill->Source, HeroId);
    TestEqual(TEXT("The victim is named"), Kill->Target, WolfId);
    TestTrue(TEXT("Events are ordered"), Kill->Sequence > 0);

    // And the spectator turns that into a boost on the killer, without any extra wiring.
    FAkUGCRpgSpectatorCamera Camera;
    Camera.SetFollow(EAkUGCRpgSpectatorFollow::Friendly);
    Camera.Tick(0.1, After, Document);
    TestTrue(TEXT("The killer gets the kill boost"), Camera.GetBoost(HeroId) > 3.0);
    TestTrue(TEXT("...and at least one event was ingested"), Camera.GetEventsIngested() >= 1);
    return true;
}
#endif
