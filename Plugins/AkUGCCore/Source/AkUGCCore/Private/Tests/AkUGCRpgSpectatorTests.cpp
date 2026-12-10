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
#endif
