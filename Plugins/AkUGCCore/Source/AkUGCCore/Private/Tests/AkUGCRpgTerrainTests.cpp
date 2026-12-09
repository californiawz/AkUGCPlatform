#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgTerrainTestsPrivate
{
    using EAT = EAkUGCRpgActionType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, int32 Amount = 0, FName Target = NAME_None)
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Amount = Amount; A.Target = Target; return A;
    }
    FAkUGCRpgDocument Base()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample(); D.Triggers.Reset(); return D;
    }
    /** Wall between the hero and the second wolf, exactly on the straight line to it. */
    FAkUGCRpgDocument WallDoc()
    {
        auto D = Base();
        FAkUGCRpgTerrainPatch Wall; Wall.Id = TEXT("wall"); Wall.Center = FVector(900.0, 0.0, 0.0);
        Wall.Extent = FVector(100.0, 2000.0, 50.0); Wall.Kind = EAkUGCRpgTerrainKind::Stone; Wall.bBlocking = true;
        D.Terrain = { Wall };
        D.Entities[3].Location = FVector(2000.0, 0.0, 0.0);
        D.Units[0].MoveSpeed = 300.0;
        FAkUGCRpgTriggerDefinition Start; Start.Id = TEXT("start"); Start.DisplayName = TEXT("出发");
        Start.Event = EAkUGCRpgEventType::GameStart; Start.Actions = { Action(EAT::OrderMove, TEXT("hero"), 0, TEXT("wolf_2")) };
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
    bool LoadExample(const TCHAR* Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name, AkUGCRpgLimits::MaxJsonBytes,
            TEXT("RPG example"), Json, &Error) && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTerrainCodecTest, "AkUGC.Core.Rpg.TerrainValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTerrainCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTerrainTestsPrivate;
    FString Error, Json, Again, Classic;
    FAkUGCRpgDocumentCodec::ToJson(FAkUGCRpgDocumentCodec::CreateExample(), Classic, &Error);
    TestFalse(TEXT("Classic documents omit terrain and doodads"),
        Classic.Contains(TEXT("\"terrain\"")) || Classic.Contains(TEXT("\"doodads\"")));
    FAkUGCRpgDocument Example, Read;
    if (!LoadExample(TEXT("TerrainRun.json"), Example, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Example round trip is byte stable"), FAkUGCRpgDocumentCodec::ToJson(Example, Json, &Error)
        && FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error) && FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error) && Again == Json);
    TestEqual(TEXT("Terrain patches persisted"), Read.Terrain.Num(), Example.Terrain.Num());
    TestEqual(TEXT("Doodads persisted"), Read.Doodads.Num(), Example.Doodads.Num());
    TestTrue(TEXT("Pretty JSON has the terrain pattern"), Json.Contains(TEXT("\"terrain\": [")) && Json.Contains(TEXT("\"kind\": \"Stone\"")));
    TestTrue(TEXT("Pretty JSON has the doodad pattern"), Json.Contains(TEXT("\"doodads\": [")) && Json.Contains(TEXT("\"bBlocking\": true")));
    // Optional doodad defaults are never written, so spelling them out is non-canonical.
    TestFalse(TEXT("Explicit zero yaw rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("\"bBlocking\": true"), TEXT("\"yaw\": 0, \"bBlocking\": true"), ESearchCase::CaseSensitive), Read, &Error));
    TestFalse(TEXT("Explicit unit scale rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("\"bBlocking\": true"), TEXT("\"scale\": 1, \"bBlocking\": true"), ESearchCase::CaseSensitive), Read, &Error));
    TestFalse(TEXT("Unknown terrain field rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("\"kind\": \"Stone\""), TEXT("\"kind\": \"Stone\", \"height\": 12"), ESearchCase::CaseSensitive), Read, &Error));
    TestFalse(TEXT("Unknown doodad kind rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("\"kind\": \"Tree\""), TEXT("\"kind\": \"Bush\""), ESearchCase::CaseSensitive), Read, &Error));
    TestFalse(TEXT("Non-boolean bBlocking rejected"), FAkUGCRpgDocumentCodec::FromJson(
        Json.Replace(TEXT("\"bBlocking\": true"), TEXT("\"bBlocking\": 1"), ESearchCase::CaseSensitive), Read, &Error));

    const auto Rejects = [&](const TCHAR* What, TFunction<void(FAkUGCRpgDocument&)> Edit)
    {
        auto Bad = Example; Edit(Bad); TestFalse(What, FAkUGCRpgDocumentCodec::Validate(Bad, &Error));
    };
    Rejects(TEXT("Duplicate terrain id"), [](auto& X) { X.Terrain[1].Id = X.Terrain[0].Id; });
    Rejects(TEXT("Doodad id collides with a unit"), [](auto& X) { X.Doodads[0].Id = TEXT("hero_unit"); });
    Rejects(TEXT("Terrain id collides with a region"), [](auto& X) { X.Terrain[0].Id = TEXT("high_ground"); });
    Rejects(TEXT("Half extent below the floor"), [](auto& X) { X.Terrain[0].Extent.X = AkUGCRpgLimits::MinTerrainHalfExtent - 1.0; });
    Rejects(TEXT("Half extent above the cap"), [](auto& X) { X.Terrain[0].Extent.Y = AkUGCRpgLimits::MaxTerrainHalfExtent + 1.0; });
    Rejects(TEXT("Thickness below the floor"), [](auto& X) { X.Terrain[0].Extent.Z = AkUGCRpgLimits::MinTerrainThickness - 1.0; });
    Rejects(TEXT("Thickness above the cap"), [](auto& X) { X.Terrain[0].Extent.Z = AkUGCRpgLimits::MaxTerrainThickness + 1.0; });
    Rejects(TEXT("Height above the cap"), [](auto& X) { X.Terrain[0].Center.Z = AkUGCRpgLimits::MaxTerrainHeight + 1.0; });
    Rejects(TEXT("Facing above the cap"), [](auto& X) { X.Doodads[0].Yaw = 181.0; });
    Rejects(TEXT("Scale below the floor"), [](auto& X) { X.Doodads[0].Scale = AkUGCRpgLimits::MinDoodadScale - 0.1; });
    Rejects(TEXT("Scale above the cap"), [](auto& X) { X.Doodads[0].Scale = AkUGCRpgLimits::MaxDoodadScale + 0.1; });
    Rejects(TEXT("More than the terrain budget"), [](auto& X) {
        for (int32 I = 0; I <= AkUGCRpgLimits::MaxTerrainPatches; ++I)
        {
            auto P = X.Terrain[0]; P.Id = *FString::Printf(TEXT("extra_%d"), I); X.Terrain.Add(P);
        } });
    Rejects(TEXT("More than the doodad budget"), [](auto& X) {
        for (int32 I = 0; I <= AkUGCRpgLimits::MaxDoodads; ++I)
        {
            auto P = X.Doodads[0]; P.Id = *FString::Printf(TEXT("extra_%d"), I); X.Doodads.Add(P);
        } });
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTerrainBlockingTest, "AkUGC.Core.Rpg.TerrainBlocking",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTerrainBlockingTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTerrainTestsPrivate;
    const FAkUGCRpgDocument D = WallDoc();
    FString Error;
    if (!TestTrue(TEXT("Wall document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error))) { AddError(Error); return false; }

    FName Obstacle;
    TestTrue(TEXT("Wall blocks its footprint"), AkUGCRpgIsBlockedAt(D, FVector(900.0, 300.0, 0.0), &Obstacle) && Obstacle == FName(TEXT("wall")));
    TestFalse(TEXT("Behind the wall is open"), AkUGCRpgIsBlockedAt(D, FVector(2000.0, 0.0, 0.0)));
    TestTrue(TEXT("Blocking is height independent"), AkUGCRpgIsBlockedAt(D, FVector(900.0, 0.0, 4000.0)));

    auto Tree = D;
    FAkUGCRpgDoodadDefinition Doodad; Doodad.Id = TEXT("pine"); Doodad.Kind = EAkUGCRpgDoodadKind::Tree;
    Doodad.Location = FVector(-400.0, 400.0, 0.0); Doodad.bBlocking = true;
    Tree.Doodads = { Doodad };
    const double Radius = AkUGCRpgDoodadBlockingRadius(EAkUGCRpgDoodadKind::Tree);
    TestTrue(TEXT("Tree blocks its radius"), AkUGCRpgIsBlockedAt(Tree, FVector(-400.0 + Radius * 0.5, 400.0, 0.0), &Obstacle)
        && Obstacle == FName(TEXT("pine")));
    TestFalse(TEXT("Tree leaves the yard open"), AkUGCRpgIsBlockedAt(Tree, FVector(-400.0 + Radius * 3.0, 400.0, 0.0)));
    auto Scaled = Tree; Scaled.Doodads[0].Scale = 3.0;
    TestTrue(TEXT("Scale grows the blocking radius"), AkUGCRpgIsBlockedAt(Scaled, FVector(-400.0, 400.0 + Radius * 2.0, 0.0)));
    auto Passable = Tree; Passable.Doodads[0].bBlocking = false;
    TestFalse(TEXT("Non blocking doodads never block"), AkUGCRpgIsBlockedAt(Passable, FVector(-400.0, 400.0, 0.0)));

    FAkUGCRpgRuntime R;
    if (!TestTrue(TEXT("Wall document loads"), R.Load(D, &Error)) || !TestTrue(TEXT("Wall document starts"), R.Start(&Error)))
    { AddError(Error); return false; }
    const double Before = Unit(R, TEXT("hero"))->Location.X;
    TestFalse(TEXT("Direct move into the wall is refused"), R.Move(TEXT("hero"), FVector(900.0, 0.0, 0.0), &Error));
    TestTrue(TEXT("Refused move names the obstacle"), Error.Contains(TEXT("blocked")));
    TestEqual(TEXT("Refused move has no side effect"), Unit(R, TEXT("hero"))->Location.X, Before);
    TestTrue(TEXT("Open ground is reachable"), R.Move(TEXT("hero"), FVector(600.0, 0.0, 0.0), &Error));
    TestFalse(TEXT("A unit standing in an obstacle can still step out"), R.Move(TEXT("hero"), FVector(900.0, 0.0, 0.0), &Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTerrainSimulationTest, "AkUGC.Core.Rpg.TerrainSimulation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTerrainSimulationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTerrainTestsPrivate;
    const FAkUGCRpgDocument D = WallDoc();
    FString Error;
    FAkUGCRpgRuntime R;
    if (!TestTrue(TEXT("Wall document loads"), R.Load(D, &Error)) || !TestTrue(TEXT("Wall document starts"), R.Start(&Error)))
    { AddError(Error); return false; }
    const auto* Hero = Unit(R, TEXT("hero"));
    if (!TestTrue(TEXT("Hero exists"), Hero != nullptr)) { return false; }
    TestTrue(TEXT("Hero is ordered to walk"), Hero->Order == EAkUGCRpgUnitOrder::Move
        && Hero->OrderLocation.Equals(FVector(2000.0, 0.0, 0.0), 1.0));
    bool bEnteredWall = false;
    for (double T = 0.0; T < 20.0; T += 0.05)
    {
        if (!TestTrue(TEXT("Simulation advances"), R.AdvanceTime(0.05, &Error))) { AddError(Error); return false; }
        const auto* Now = Unit(R, TEXT("hero"));
        if (!Now) { return false; }
        if (AkUGCRpgIsBlockedAt(D, Now->Location)) { bEnteredWall = true; break; }
    }
    TestFalse(TEXT("Simulation never walks the hero into the wall"), bEnteredWall);
    const auto* End = Unit(R, TEXT("hero"));
    TestTrue(TEXT("The wall stops the hero short of the target"), End && End->Location.X < 900.0);
    TestTrue(TEXT("The hero still made progress"), End && End->Location.X > 0.0);
    return true;
}
#endif
