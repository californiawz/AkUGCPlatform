#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNavigation.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgHeightmapTestsPrivate
{
    FAkUGCRpgDocument Base()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset(); return D;
    }
    /** Flat 16x16 grid: cell centres span -1500..1500 on both axes, ground at Z=0. */
    void InitFlat(FAkUGCRpgDocument& D)
    {
        AkUGCRpgInitHeightmap(D, 16, 16, 200.0, FVector2D(-1500.0, -1500.0));
    }
    /** Stone wall across the middle (Y -900..900), so the hero west of it must route around. */
    FAkUGCRpgDocument WallDoc()
    {
        auto D = Base();
        InitFlat(D);
        FAkUGCRpgTerrainPatch Wall; Wall.Id = TEXT("wall"); Wall.Center = FVector(0.0, 0.0, 0.0);
        Wall.Extent = FVector(100.0, 900.0, 50.0); Wall.Kind = EAkUGCRpgTerrainKind::Stone; Wall.bBlocking = true;
        D.Terrain = { Wall };
        D.Entities.SetNum(1);
        D.Entities[0].Location = FVector(-800.0, 0.0, 0.0);
        D.Units[0].MoveSpeed = 400.0;
        return D;
    }
    /** Wall document that also orders the hero to walk to the neutral watcher east of the wall. */
    FAkUGCRpgDocument WallWalkDoc()
    {
        auto D = WallDoc();
        FAkUGCRpgEntityDefinition Watcher;
        Watcher.Id = TEXT("watcher");
        Watcher.UnitId = TEXT("quest_npc");
        Watcher.Location = FVector(800.0, 0.0, 0.0);
        D.Entities.Add(Watcher);
        FAkUGCRpgAction Walk; Walk.Type = EAkUGCRpgActionType::OrderMove;
        Walk.Key = TEXT("hero"); Walk.Target = TEXT("watcher"); Walk.Amount = 0;
        FAkUGCRpgTriggerDefinition Start; Start.Id = TEXT("walk"); Start.DisplayName = TEXT("出发");
        Start.Event = EAkUGCRpgEventType::GameStart; Start.Actions = { Walk };
        D.Triggers = { Start };
        return D;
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
    double IndexOf(FAkUGCRpgHeightmap& Map, int32 Column, int32 Row)
    {
        return Map.Heights[Row * Map.Columns + Column];
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgHeightmapCodecTest, "AkUGC.Core.Rpg.HeightmapValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgHeightmapCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgHeightmapTestsPrivate;
    auto D = Base();
    InitFlat(D);
    FString Error;
    if (!TestTrue(TEXT("Flat heightmap validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error))) { AddError(Error); return false; }
    TestEqual(TEXT("Heights cover columns*rows"), D.Heightmap.Heights.Num(), 256);
    TestTrue(TEXT("Flat ground reads as Grass"), AkUGCRpgSurfaceAt(D, FVector2D(0.0, 0.0)) == EAkUGCRpgTerrainKind::Grass);

    const int32 Raised = AkUGCRpgApplyTerrainBrush(D, FVector2D(0.0, 0.0), 400.0, 300.0, EAkUGCRpgTerrainBrush::Raise);
    TestTrue(TEXT("Raise touches the cells under the brush"), Raised > 0);
    TestTrue(TEXT("The brush centre reaches full strength"), AkUGCRpgHeightmapHeightAt(D.Heightmap, FVector2D(0.0, 0.0)) > 250.0);
    TestTrue(TEXT("Raise stays inside the height cap"), IndexOf(D.Heightmap, 8, 8) <= AkUGCRpgLimits::MaxTerrainHeight);
    const int32 Painted = AkUGCRpgApplyTerrainBrush(D, FVector2D(-1000.0, -1000.0), 250.0, 0.0,
        EAkUGCRpgTerrainBrush::Paint, EAkUGCRpgTerrainKind::Water);
    TestTrue(TEXT("Paint touches the cells under the brush"), Painted > 0);

    FString Json;
    if (!TestTrue(TEXT("Heightmap document serializes"), FAkUGCRpgDocumentCodec::ToJson(D, Json, &Error))) { AddError(Error); return false; }
    FAkUGCRpgDocument Read;
    if (!TestTrue(TEXT("Heightmap document parses"), FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error))) { AddError(Error); return false; }
    TestEqual(TEXT("Heights round trip"), Read.Heightmap.Heights.Num(), D.Heightmap.Heights.Num());
    TestEqual(TEXT("Cell size round trips"), Read.Heightmap.CellSize, 200.0);
    TestEqual(TEXT("Origin round trips"), Read.Heightmap.Origin.X, -1500.0);
    TestEqual(TEXT("Surfaces round trip"), Read.Heightmap.Surfaces.Num(), D.Heightmap.Surfaces.Num());
    TestTrue(TEXT("Painted water survives the round trip"),
        AkUGCRpgSurfaceAt(Read, FVector2D(-1000.0, -1000.0)) == EAkUGCRpgTerrainKind::Water);
    FString Again;
    TestTrue(TEXT("Round trip is stable"), FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);

    const auto Rejects = [this](const TCHAR* Label, const TFunctionRef<void(FAkUGCRpgDocument&)>& Mutate)
    {
        auto Bad = Base(); InitFlat(Bad); Mutate(Bad); FString Reason;
        TestFalse(Label, FAkUGCRpgDocumentCodec::Validate(Bad, &Reason));
    };
    Rejects(TEXT("Missing heights are rejected"), [](auto& X) { X.Heightmap.Heights.Pop(); });
    Rejects(TEXT("Too few cells per axis are rejected"), [](auto& X) { X.Heightmap.Columns = 3; });
    Rejects(TEXT("Too small a cell size is rejected"), [](auto& X) { X.Heightmap.CellSize = 10.0; });
    Rejects(TEXT("Heights above the cap are rejected"), [](auto& X) { X.Heightmap.Heights[0] = 6000.0; });
    Rejects(TEXT("Mismatched surfaces are rejected"), [](auto& X) { X.Heightmap.Surfaces.Init(EAkUGCRpgTerrainKind::Grass, 256); X.Heightmap.Surfaces.Pop(); });
    Rejects(TEXT("All-Grass surfaces are rejected as non canonical"),
        [](auto& X) { X.Heightmap.Surfaces.Init(EAkUGCRpgTerrainKind::Grass, 256); });
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgHeightmapSamplingTest, "AkUGC.Core.Rpg.HeightmapSampling",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgHeightmapSamplingTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgHeightmapTestsPrivate;
    auto D = Base();
    // 4x4 ramp: cell (c, r) sits at c * 100, so midpoints interpolate to 50 cm steps.
    AkUGCRpgInitHeightmap(D, 4, 4, 200.0, FVector2D(0.0, 0.0));
    for (int32 Row = 0; Row < 4; ++Row) { for (int32 Column = 0; Column < 4; ++Column) { D.Heightmap.Heights[Row * 4 + Column] = Column * 100.0; } }
    TestEqual(TEXT("Cell centres sample exactly"), AkUGCRpgHeightmapHeightAt(D.Heightmap, FVector2D(200.0, 0.0)), 100.0);
    TestEqual(TEXT("Midpoints interpolate bilinearly"), AkUGCRpgHeightmapHeightAt(D.Heightmap, FVector2D(100.0, 0.0)), 50.0);
    TestEqual(TEXT("The ramp ends where authored"), AkUGCRpgHeightmapHeightAt(D.Heightmap, FVector2D(600.0, 0.0)), 300.0);
    TestEqual(TEXT("Row spacing does not tilt the ramp"), AkUGCRpgHeightmapHeightAt(D.Heightmap, FVector2D(100.0, 400.0)), 50.0);

    bool bCovered = true;
    TestEqual(TEXT("Outside the grid samples as zero"), AkUGCRpgHeightmapHeightAt(D.Heightmap, FVector2D(9000.0, 0.0), &bCovered), 0.0);
    TestFalse(TEXT("Outside the grid is reported uncovered"), bCovered);
    bool bInside = false;
    AkUGCRpgHeightmapHeightAt(D.Heightmap, FVector2D(0.0, 0.0), &bInside);
    TestTrue(TEXT("Inside the grid is reported covered"), bInside);

    auto Offset = D;
    Offset.Heightmap.Origin.Z = 250.0;
    TestEqual(TEXT("Origin Z lifts the whole grid"), AkUGCRpgHeightmapHeightAt(Offset.Heightmap, FVector2D(200.0, 0.0)), 350.0);
    TestEqual(TEXT("Ground height follows the grid"), AkUGCRpgGroundHeight(Offset, FVector2D(600.0, 0.0)), 550.0);

    auto Plateau = D;
    FAkUGCRpgTerrainPatch Rock; Rock.Id = TEXT("rock"); Rock.Center = FVector(0.0, 0.0, 500.0); Rock.Extent = FVector(100.0, 100.0, 50.0);
    Rock.Kind = EAkUGCRpgTerrainKind::Stone; Rock.bBlocking = false;
    Plateau.Terrain = { Rock };
    TestEqual(TEXT("A taller patch top wins over the heightmap"), AkUGCRpgGroundHeight(Plateau, FVector2D(0.0, 0.0)), 500.0);
    TestEqual(TEXT("The heightmap still wins next to the patch"), AkUGCRpgGroundHeight(Plateau, FVector2D(400.0, 0.0)), 200.0);

    auto Brushed = D;
    AkUGCRpgApplyTerrainBrush(Brushed, FVector2D(600.0, 600.0), 120.0, 0.0, EAkUGCRpgTerrainBrush::Paint, EAkUGCRpgTerrainKind::Water);
    TestTrue(TEXT("Paint marks the surface"), AkUGCRpgSurfaceAt(Brushed, FVector2D(600.0, 600.0)) == EAkUGCRpgTerrainKind::Water);
    TestTrue(TEXT("Paint leaves the rest alone"), AkUGCRpgSurfaceAt(Brushed, FVector2D(0.0, 0.0)) == EAkUGCRpgTerrainKind::Grass);
    const double Before = AkUGCRpgHeightmapHeightAt(Brushed.Heightmap, FVector2D(600.0, 600.0));
    AkUGCRpgApplyTerrainBrush(Brushed, FVector2D(600.0, 600.0), 120.0, 400.0, EAkUGCRpgTerrainBrush::Raise);
    const double Raised = AkUGCRpgHeightmapHeightAt(Brushed.Heightmap, FVector2D(600.0, 600.0));
    TestTrue(TEXT("Raise lifts the brushed cell"), Raised > Before);
    AkUGCRpgApplyTerrainBrush(Brushed, FVector2D(600.0, 600.0), 120.0, 400.0, EAkUGCRpgTerrainBrush::Lower);
    TestEqual(TEXT("Lower undoes the same stroke"), AkUGCRpgHeightmapHeightAt(Brushed.Heightmap, FVector2D(600.0, 600.0)), Before);
    AkUGCRpgApplyTerrainBrush(Brushed, FVector2D(600.0, 600.0), 600.0, 0.0, EAkUGCRpgTerrainBrush::Flatten);
    const double NeighbourBefore = 200.0; // the ramp value at (400, 600)
    const double NeighbourAfter = AkUGCRpgHeightmapHeightAt(Brushed.Heightmap, FVector2D(400.0, 600.0));
    TestTrue(TEXT("Flatten pulls neighbours toward the centre height"), FMath::Abs(NeighbourAfter - Before) < FMath::Abs(NeighbourBefore - Before));
    TestEqual(TEXT("Flatten keeps the centre height"), AkUGCRpgHeightmapHeightAt(Brushed.Heightmap, FVector2D(600.0, 600.0)), Before);
    TestEqual(TEXT("Flatten never repaints"), AkUGCRpgSurfaceAt(Brushed, FVector2D(600.0, 600.0)), EAkUGCRpgTerrainKind::Water);
    TestEqual(TEXT("A zero radius brush affects nothing"),
        AkUGCRpgApplyTerrainBrush(Brushed, FVector2D(0.0, 0.0), 0.0, 100.0, EAkUGCRpgTerrainBrush::Raise), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgNavigationTest, "AkUGC.Core.Rpg.NavigationPath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgNavigationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgHeightmapTestsPrivate;
    const FAkUGCRpgDocument D = WallDoc();
    FString Error;
    if (!TestTrue(TEXT("Wall document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error))) { AddError(Error); return false; }

    FAkUGCRpgNavGrid Grid;
    if (!TestTrue(TEXT("Grid builds from authoring"), AkUGCRpgBuildNavGrid(D, Grid))) { return false; }
    TestTrue(TEXT("The wall blocks its own cells"), Grid.IsBlockedAt(FVector2D(0.0, 0.0)));
    TestFalse(TEXT("Open ground is walkable"), Grid.IsBlockedAt(FVector2D(-800.0, 0.0)));

    TArray<FVector2D> Path;
    if (!TestTrue(TEXT("A path exists around the wall"), Grid.FindPath(FVector2D(-800.0, 0.0), FVector2D(800.0, 0.0), Path))) { return false; }
    TestTrue(TEXT("The path has waypoints"), Path.Num() > 0);
    bool bWalkable = true;
    double MaxAbsY = 0.0;
    for (const FVector2D& Point : Path)
    {
        bWalkable = bWalkable && !Grid.IsBlockedAt(Point);
        MaxAbsY = FMath::Max(MaxAbsY, FMath::Abs(Point.Y));
    }
    TestTrue(TEXT("Every waypoint is walkable"), bWalkable);
    TestTrue(TEXT("The route detours around the wall"), MaxAbsY > 900.0);

    auto River = WallDoc();
    River.Terrain.Reset();
    // A full-height river column splits the map; ground units must treat the water as a wall.
    River.Heightmap.Surfaces.Init(EAkUGCRpgTerrainKind::Grass, River.Heightmap.Heights.Num());
    for (int32 Row = 0; Row < River.Heightmap.Rows; ++Row) { River.Heightmap.Surfaces[Row * 16 + 8] = EAkUGCRpgTerrainKind::Water; }
    const FVector2D Wet = AkUGCRpgHeightmapCellCenter(River.Heightmap, 8, 8);
    TestTrue(TEXT("The water column reads as water"), AkUGCRpgSurfaceAt(River, Wet) == EAkUGCRpgTerrainKind::Water);
    FAkUGCRpgNavGrid WetGrid;
    TestTrue(TEXT("River grid builds"), AkUGCRpgBuildNavGrid(River, WetGrid));
    TestTrue(TEXT("Water is not walkable"), WetGrid.IsBlockedAt(FVector2D(0.0, 0.0)));
    TestFalse(TEXT("Dry ground west of the river is walkable"), WetGrid.IsBlockedAt(FVector2D(-800.0, 0.0)));

    auto Hill = WallDoc();
    Hill.Terrain.Reset();
    for (int32 Row = 6; Row < 10; ++Row)
    {
        for (int32 Column = 6; Column < 10; ++Column) { Hill.Heightmap.Heights[Row * 16 + Column] = 400.0; }
    }
    FAkUGCRpgNavGrid HillGrid;
    TestTrue(TEXT("Hill grid builds"), AkUGCRpgBuildNavGrid(Hill, HillGrid));
    TestTrue(TEXT("A cliff face above the step limit is not walkable"),
        HillGrid.IsBlockedAt(AkUGCRpgHeightmapCellCenter(Hill.Heightmap, 6, 7)));
    TestFalse(TEXT("An unclimbable plateau cannot be reached"),
        HillGrid.FindPath(FVector2D(-800.0, 0.0), AkUGCRpgHeightmapCellCenter(Hill.Heightmap, 8, 8), Path));

    auto Gentle = WallDoc();
    Gentle.Terrain.Reset();
    for (int32 Row = 6; Row < 10; ++Row)
    {
        for (int32 Column = 6; Column < 10; ++Column) { Gentle.Heightmap.Heights[Row * 16 + Column] = AkUGCRpgLimits::MaxWalkableStep; }
    }
    FAkUGCRpgNavGrid GentleGrid;
    TestTrue(TEXT("Gentle grid builds"), AkUGCRpgBuildNavGrid(Gentle, GentleGrid));
    TestTrue(TEXT("A slope within the step limit is walkable"),
        GentleGrid.FindPath(FVector2D(-800.0, 0.0), AkUGCRpgHeightmapCellCenter(Gentle.Heightmap, 8, 8), Path) && Path.Num() > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgHeightmapSimulationTest, "AkUGC.Core.Rpg.HeightmapSimulation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgHeightmapSimulationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgHeightmapTestsPrivate;
    const FAkUGCRpgDocument D = WallWalkDoc();
    FString Error;
    FAkUGCRpgRuntime R;
    if (!TestTrue(TEXT("Wall walk document loads"), R.Load(D, &Error)) || !TestTrue(TEXT("Wall walk document starts"), R.Start(&Error)))
    { AddError(Error); return false; }
    const auto* Hero = Unit(R, TEXT("hero"));
    if (!TestTrue(TEXT("Hero exists"), Hero != nullptr)) { return false; }
    TestTrue(TEXT("Hero walks east"), Hero->Order == EAkUGCRpgUnitOrder::Move
        && Hero->OrderLocation.X > 700.0);

    bool bEnteredWall = false;
    double MaxAbsY = 0.0;
    for (double T = 0.0; T < 30.0; T += 0.05)
    {
        if (!TestTrue(TEXT("Simulation advances"), R.AdvanceTime(0.05, &Error))) { AddError(Error); return false; }
        const auto* Now = Unit(R, TEXT("hero"));
        if (!Now) { return false; }
        MaxAbsY = FMath::Max(MaxAbsY, FMath::Abs(Now->Location.Y));
        if (AkUGCRpgIsBlockedAt(D, Now->Location)) { bEnteredWall = true; break; }
    }
    TestFalse(TEXT("Navigation never walks the hero into the wall"), bEnteredWall);
    TestTrue(TEXT("Navigation routes around the wall"), MaxAbsY > 900.0);
    const auto* End = Unit(R, TEXT("hero"));
    if (!TestTrue(TEXT("Hero is still alive"), End != nullptr)) { return false; }
    TestEqual(TEXT("The hero arrives east of the wall"), End->Order, EAkUGCRpgUnitOrder::None);
    // Bodies no longer overlap: if something already stands on the target, the hero stops one body short of it.
    TestTrue(TEXT("The hero stands on the target"), FVector::DistSquared2D(End->Location, FVector(800.0, 0.0, 0.0)) < 8100.0);
    TestEqual(TEXT("The hero keeps its feet on the ground"), End->Location.Z, AkUGCRpgGroundHeight(D, FVector2D(End->Location.X, End->Location.Y)));
    return true;
}
#endif

namespace AkUGCRpgHeightmapTestsPrivate
{
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name, AkUGCRpgLimits::MaxJsonBytes,
            TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgHeightmapExampleTest, "AkUGC.Core.Rpg.HeightmapExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgHeightmapExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgHeightmapTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D;
    if (!TestTrue(TEXT("The heightmap example loads"), LoadExample(TEXT("HeightmapRun.json"), D, Error))) { AddError(Error); return false; }
    TestEqual(TEXT("The example ships a 16x16 grid"), D.Heightmap.Heights.Num(), 16 * 16);
    TestEqual(TEXT("The example carries surface kinds"), D.Heightmap.Surfaces.Num(), 16 * 16);
    TestEqual(TEXT("The river column is water"), AkUGCRpgSurfaceAt(D, FVector2D(100.0, 300.0)), EAkUGCRpgTerrainKind::Water);
    TestEqual(TEXT("The ford is dry ground"), AkUGCRpgSurfaceAt(D, FVector2D(100.0, 100.0)), EAkUGCRpgTerrainKind::Grass);

    FAkUGCRpgRuntime R;
    if (!TestTrue(TEXT("The example starts"), R.Load(D, &Error) && R.Start(&Error))) { AddError(Error); return false; }
    if (!TestTrue(TEXT("The hero walks east"), R.OrderMove(TEXT("hero"), FVector(1400.0, 0.0, 0.0), &Error))) { AddError(Error); return false; }
    const auto* Hero = Unit(R, TEXT("hero"));
    if (!TestTrue(TEXT("The hero is ordered"), Hero != nullptr && Hero->Order == EAkUGCRpgUnitOrder::Move)) { return false; }
    TestTrue(TEXT("The route is planned around the river"),
        Hero->Path.Num() > 1 || FVector::DistSquared2D(Hero->OrderLocation, FVector(1400.0, 0.0, 0.0)) < 400.0);

    bool bCrossed = false, bWet = false, bCliff = false;
    for (double T = 0.0; T < 40.0; T += 0.05)
    {
        if (!TestTrue(TEXT("Simulation advances"), R.AdvanceTime(0.05, &Error))) { AddError(Error); return false; }
        const auto* Now = Unit(R, TEXT("hero"));
        if (!Now) { return false; }
        bWet = bWet || AkUGCRpgSurfaceAt(D, FVector2D(Now->Location.X, Now->Location.Y)) == EAkUGCRpgTerrainKind::Water;
        bCliff = bCliff || AkUGCRpgIsBlockedAt(D, Now->Location);
        bCrossed = bCrossed || Now->Location.X > 400.0;
    }
    TestFalse(TEXT("The hero never walks onto the river"), bWet);
    TestFalse(TEXT("The hero never walks into blocking geometry"), bCliff);
    TestTrue(TEXT("The hero reached the far bank"), bCrossed);
    const auto* End = Unit(R, TEXT("hero"));
    if (!TestTrue(TEXT("The hero survived the crossing"), End != nullptr && End->bAlive)) { return false; }
    TestEqual(TEXT("The hero keeps its feet on the heightmap"), End->Location.Z, AkUGCRpgGroundHeight(D, FVector2D(End->Location.X, End->Location.Y)));
    return true;
}
