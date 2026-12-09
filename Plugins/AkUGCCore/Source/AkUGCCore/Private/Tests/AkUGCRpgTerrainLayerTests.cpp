#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgNavigation.h"
#include "Rpg/AkUGCRpgRuntime.h"
#include "Misc/Paths.h"
#include "Validation/AkUGCInputBudget.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgTerrainLayerTestsPrivate
{
    /** 8x8 flat grid whose cell centres sit at -700..700 in 200 cm steps, with a three-kind palette. */
    FAkUGCRpgDocument Flat()
    {
        FAkUGCRpgDocument D;
        D.DisplayName = TEXT("纹理分层测试");
        AkUGCRpgInitHeightmap(D, 8, 8, 200.0, FVector2D(-700.0, -700.0));
        D.Units.Reset();
        D.Entities.Reset();
        D.Triggers.Reset();
        FAkUGCRpgUnitDefinition Hero;
        Hero.Id = TEXT("hero_unit"); Hero.DisplayName = TEXT("英雄"); Hero.MaxHealth = 300.0;
        D.Units.Add(Hero);
        FAkUGCRpgEntityDefinition Entity;
        Entity.Id = TEXT("hero"); Entity.UnitId = TEXT("hero_unit"); Entity.Location = FVector(0.0, 0.0, 0.0);
        D.Entities.Add(Entity);
        AkUGCRpgAddHeightmapPaletteKind(D.Heightmap, EAkUGCRpgTerrainKind::Grass);
        AkUGCRpgAddHeightmapPaletteKind(D.Heightmap, EAkUGCRpgTerrainKind::Dirt);
        AkUGCRpgAddHeightmapPaletteKind(D.Heightmap, EAkUGCRpgTerrainKind::Stone);
        return D;
    }

    int32 BlendAt(const FAkUGCRpgDocument& D, int32 Column, int32 Row)
    {
        EAkUGCRpgTerrainKind Base, Overlay; int32 Blend = 0;
        AkUGCRpgHeightmapCellLayer(D.Heightmap, Column, Row, Base, Overlay, Blend);
        return Blend;
    }

    EAkUGCRpgTerrainKind OverlayAt(const FAkUGCRpgDocument& D, int32 Column, int32 Row)
    {
        EAkUGCRpgTerrainKind Base = EAkUGCRpgTerrainKind::Grass, Overlay = EAkUGCRpgTerrainKind::Grass;
        int32 Blend = 0;
        AkUGCRpgHeightmapCellLayer(D.Heightmap, Column, Row, Base, Overlay, Blend);
        return Blend > 0 ? Overlay : EAkUGCRpgTerrainKind::Water; // Water is never a palette slot here.
    }

    bool LoadExample(const FString& Name, FAkUGCRpgDocument& D, FString& Error)
    {
        FString Json;
        return AkUGCInputBudget::LoadTextFile(FPaths::ProjectContentDir() / TEXT("Rpg/Examples") / Name,
            AkUGCRpgLimits::MaxJsonBytes, TEXT("RPG example"), Json, &Error)
            && FAkUGCRpgDocumentCodec::FromJson(Json, D, &Error);
    }

    /** Round-trips a document through the codec and reports whether the bytes are stable. */
    bool RoundTrips(const FAkUGCRpgDocument& D, FAutomationTestBase& Test, FString& Error)
    {
        FString First, Second;
        if (!Test.TestTrue(TEXT("The document writes"), FAkUGCRpgDocumentCodec::ToJson(D, First, &Error))) { Test.AddError(Error); return false; }
        FAkUGCRpgDocument Again;
        if (!Test.TestTrue(TEXT("The written bytes read back"), FAkUGCRpgDocumentCodec::FromJson(First, Again, &Error))) { Test.AddError(Error); return false; }
        if (!Test.TestTrue(TEXT("The reloaded document writes again"), FAkUGCRpgDocumentCodec::ToJson(Again, Second, &Error))) { Test.AddError(Error); return false; }
        return Test.TestEqual(TEXT("The layered document round-trips byte for byte"), Second, First);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTerrainLayerValidationTest, "AkUGC.Core.Rpg.TerrainLayerValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTerrainLayerValidationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTerrainLayerTestsPrivate;
    FString Error;
    {
        FAkUGCRpgDocument D = Flat();
        TestTrue(TEXT("The layered document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
        if (!Error.IsEmpty()) { AddError(Error); }
        TestEqual(TEXT("Adding a known kind returns its existing slot"), AkUGCRpgAddHeightmapPaletteKind(D.Heightmap, EAkUGCRpgTerrainKind::Dirt), 1);
        TestEqual(TEXT("A new kind takes the next free slot"),
            AkUGCRpgAddHeightmapPaletteKind(D.Heightmap, EAkUGCRpgTerrainKind::Water), 3);
        TestEqual(TEXT("Re-adding a kind never grows the palette"), AkUGCRpgAddHeightmapPaletteKind(D.Heightmap, EAkUGCRpgTerrainKind::Water), 3);
        TestEqual(TEXT("The palette stays unique"), D.Heightmap.Palette.Num(), 4);
        RoundTrips(D, *this, Error);
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.Palette = { EAkUGCRpgTerrainKind::Grass, EAkUGCRpgTerrainKind::Grass };
        TestFalse(TEXT("A duplicate palette kind is refused"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.Palette = { EAkUGCRpgTerrainKind::Grass, EAkUGCRpgTerrainKind::Dirt,
            EAkUGCRpgTerrainKind::Stone, EAkUGCRpgTerrainKind::Water, EAkUGCRpgTerrainKind::Grass };
        TestFalse(TEXT("A palette above four kinds is refused"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.Surfaces.Init(EAkUGCRpgTerrainKind::Grass, 64);
        TestFalse(TEXT("Surfaces and a palette cannot coexist"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.BaseLayers.Init(1, 64);
        D.Heightmap.Palette.Reset();
        TestFalse(TEXT("Layers without a palette are refused"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.OverlayLayers.Init(1, 64);
        TestFalse(TEXT("An overlay without blend weights is refused"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.OverlayLayers.Init(0, 64); D.Heightmap.BlendWeights.Init(0, 64);
        TestTrue(TEXT("An all-zero overlay array is harmless"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
        if (!Error.IsEmpty()) { AddError(Error); }
        D.Heightmap.BaseLayers.Init(0, 63);
        TestFalse(TEXT("A short base array is refused"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.OverlayLayers.Init(3, 64); D.Heightmap.BlendWeights.Init(200, 64);
        TestFalse(TEXT("An overlay index outside the palette is refused"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.OverlayLayers.Init(0, 64); D.Heightmap.BlendWeights.Init(120, 64);
        TestFalse(TEXT("An overlay equal to the cell floor is refused"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Flat();
        D.Heightmap.OverlayLayers.Init(1, 64); D.Heightmap.BlendWeights.Init(0, 64);
        TestFalse(TEXT("A zero-weight cell must not keep an overlay id"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        // Legacy Surfaces convert into the floor layer when the first palette kind arrives.
        FAkUGCRpgDocument D;
        D.DisplayName = TEXT("纹理分层转换");
        AkUGCRpgInitHeightmap(D, 4, 4, 200.0, FVector2D(-1500.0, -1500.0));
        D.Terrain.Reset();
        AkUGCRpgApplyTerrainBrush(D, FVector2D(-1500.0, -1500.0), 200.0, 0.0, EAkUGCRpgTerrainBrush::Paint, EAkUGCRpgTerrainKind::Stone);
        if (!TestTrue(TEXT("The legacy paint produced surface kinds"), D.Heightmap.Surfaces.Num() == 16)) { return false; }
        AkUGCRpgAddHeightmapPaletteKind(D.Heightmap, EAkUGCRpgTerrainKind::Grass);
        TestTrue(TEXT("Converting to layers clears the legacy surfaces"), D.Heightmap.Surfaces.IsEmpty());
        TestTrue(TEXT("Conversion keeps the painted floor"), D.Heightmap.BaseLayers.Num() == 16);
        TestTrue(TEXT("The converted document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
        if (!Error.IsEmpty()) { AddError(Error); }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTerrainLayerBrushTest, "AkUGC.Core.Rpg.TerrainLayerBrush",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTerrainLayerBrushTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTerrainLayerTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D = Flat();
    // Cell centres land on Origin + index * CellSize, so this is the middle of cell (4,4).
    const FVector2D Centre(100.0, 100.0);

    TestEqual(TEXT("The centre cell starts as bare floor"), BlendAt(D, 4, 4), 0);
    const int32 Touched = AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Dirt, 255, false);
    TestTrue(TEXT("The stroke touches the cells under the brush"), Touched > 0);
    TestEqual(TEXT("A full-opacity stroke paints 255 at the centre"), BlendAt(D, 4, 4), 255);
    TestEqual(TEXT("The centre cell reports the dirt overlay"), OverlayAt(D, 4, 4), EAkUGCRpgTerrainKind::Dirt);
    const int32 Edge = BlendAt(D, 5, 4);
    TestTrue(TEXT("The stroke falls off towards the rim"), Edge > 0 && Edge < 255);
    TestEqual(TEXT("A cell just outside the radius is untouched"), BlendAt(D, 7, 7), 0);
    TestTrue(TEXT("The painted document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    if (!Error.IsEmpty()) { AddError(Error); }
    RoundTrips(D, *this, Error);

    TestTrue(TEXT("A weaker stroke still touches cells"),
        AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Dirt, 80, false) > 0);
    TestEqual(TEXT("The centre keeps its stronger weight"), BlendAt(D, 4, 4), 255);

    AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Dirt, 255, true);
    TestEqual(TEXT("Erasing clears the centre weight"), BlendAt(D, 4, 4), 0);
    TestEqual(TEXT("Erasing clears the overlay id"), OverlayAt(D, 4, 4), EAkUGCRpgTerrainKind::Water);
    TestTrue(TEXT("The erased document validates"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    if (!Error.IsEmpty()) { AddError(Error); }

    TestEqual(TEXT("Opacity above 255 is refused"), AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Dirt, 300, false), 0);
    TestEqual(TEXT("Opacity below 1 is refused"), AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Dirt, 0, false), 0);
    TestEqual(TEXT("A non-positive radius is refused"), AkUGCRpgPaintTerrainLayer(D, Centre, 0.0, EAkUGCRpgTerrainKind::Dirt, 100, false), 0);
    TestEqual(TEXT("Painting the floor kind changes nothing"), AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Grass, 200, false), 0);
    TestEqual(TEXT("Painting outside the grid changes nothing"), AkUGCRpgPaintTerrainLayer(D, FVector2D(9000.0, 9000.0), 400.0, EAkUGCRpgTerrainKind::Dirt, 200, false), 0);

    // Erasing on a map that never had a palette is a no-op rather than an error.
    FAkUGCRpgDocument Bare;
    Bare.DisplayName = TEXT("未上色高度图");
    AkUGCRpgInitHeightmap(Bare, 4, 4, 200.0, FVector2D(-1500.0, -1500.0));
    Bare.Terrain.Reset();
    TestEqual(TEXT("Erasing an unpainted heightmap does nothing"),
        AkUGCRpgPaintTerrainLayer(Bare, FVector2D(100.0, 100.0), 400.0, EAkUGCRpgTerrainKind::Dirt, 200, true), 0);

    // A kind missing from the palette joins it while there is room.
    FAkUGCRpgDocument Grown = Flat();
    TestTrue(TEXT("Water joins the palette"), AkUGCRpgPaintTerrainLayer(Grown, Centre, 200.0, EAkUGCRpgTerrainKind::Water, 120, false) > 0);
    TestEqual(TEXT("The palette now holds four kinds"), Grown.Heightmap.Palette.Num(), 4);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTerrainLayerQueryTest, "AkUGC.Core.Rpg.TerrainLayerQuery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTerrainLayerQueryTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTerrainLayerTestsPrivate;
    FAkUGCRpgDocument D = Flat();
    const FVector2D Centre(100.0, 100.0);
    TestEqual(TEXT("An unpainted layered map reads as grass"),
        AkUGCRpgSurfaceAt(D, Centre), EAkUGCRpgTerrainKind::Grass);

    AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Stone, 127, false);
    TestEqual(TEXT("A light overlay keeps the floor dominant"), AkUGCRpgSurfaceAt(D, Centre), EAkUGCRpgTerrainKind::Grass);
    AkUGCRpgPaintTerrainLayer(D, Centre, 400.0, EAkUGCRpgTerrainKind::Stone, 128, false);
    TestEqual(TEXT("Half weight flips to the overlay"), AkUGCRpgSurfaceAt(D, Centre), EAkUGCRpgTerrainKind::Stone);

    // A stone floor still reports stone once the overlay is erased.
    AkUGCRpgApplyTerrainBrush(D, Centre, 400.0, 0.0, EAkUGCRpgTerrainBrush::Paint, EAkUGCRpgTerrainKind::Stone);
    TestEqual(TEXT("Painting the floor sets the cell kind"), AkUGCRpgSurfaceAt(D, Centre), EAkUGCRpgTerrainKind::Stone);
    EAkUGCRpgTerrainKind Base, Overlay; int32 Blend = -1;
    AkUGCRpgHeightmapCellLayer(D.Heightmap, 4, 4, Base, Overlay, Blend);
    TestEqual(TEXT("Floor paint clears the overlay"), Blend, 0);
    TestEqual(TEXT("Floor paint keeps the cell kind"), Base, EAkUGCRpgTerrainKind::Stone);

    // Out-of-grid queries fall back to grass instead of trapping.
    EAkUGCRpgTerrainKind EdgeBase, EdgeOverlay; int32 EdgeBlend = -1;
    AkUGCRpgHeightmapCellLayer(D.Heightmap, 99, 99, EdgeBase, EdgeOverlay, EdgeBlend);
    TestEqual(TEXT("Out-of-grid layer reads are safe"), EdgeBlend, 0);
    TestEqual(TEXT("Out-of-grid queries fall back to grass"),
        AkUGCRpgSurfaceAt(D, FVector2D(-9000.0, 9000.0)), EAkUGCRpgTerrainKind::Grass);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgTerrainLayerExampleTest, "AkUGC.Core.Rpg.TerrainLayerExample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgTerrainLayerExampleTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgTerrainLayerTestsPrivate;
    FString Error;
    FAkUGCRpgDocument D;
    if (!TestTrue(TEXT("The paint example loads"), LoadExample(TEXT("PaintRun.json"), D, Error))) { AddError(Error); return false; }
    TestEqual(TEXT("The example ships a 16x16 grid"), D.Heightmap.Heights.Num(), 16 * 16);
    TestTrue(TEXT("The example is a layered map"), AkUGCRpgHeightmapHasLayers(D.Heightmap));
    TestEqual(TEXT("The example uses four palette kinds"), D.Heightmap.Palette.Num(), 4);
    TestTrue(TEXT("The example paints cell floors"), D.Heightmap.BaseLayers.Num() == 16 * 16);
    TestTrue(TEXT("The example blends overlays"), D.Heightmap.BlendWeights.Num() == 16 * 16);
    int32 Blended = 0;
    for (const uint8 Weight : D.Heightmap.BlendWeights) { Blended += Weight > 0 ? 1 : 0; }
    TestTrue(TEXT("The example shows a real transition band"), Blended >= 16 && Blended < 16 * 16);
    RoundTrips(D, *this, Error);

    FAkUGCRpgRuntime R;
    if (!TestTrue(TEXT("The example starts"), R.Load(D, &Error) && R.Start(&Error))) { AddError(Error); return false; }
    if (!TestTrue(TEXT("The hero walks east"), R.OrderMove(TEXT("hero"), FVector(1400.0, 0.0, 0.0), &Error))) { AddError(Error); return false; }
    bool bWet = false, bCrossed = false;
    for (double T = 0.0; T < 40.0; T += 0.05)
    {
        if (!TestTrue(TEXT("Simulation advances"), R.AdvanceTime(0.05, &Error))) { AddError(Error); return false; }
        const auto& Units = R.GetSnapshot().Units;
        const int32 Index = Units.IndexOfByPredicate([](const FAkUGCRpgUnitState& U) { return U.Id == FName(TEXT("hero")); });
        if (Index == INDEX_NONE) { return false; }
        const FVector Where = Units[Index].Location;
        bWet = bWet || AkUGCRpgSurfaceAt(D, FVector2D(Where.X, Where.Y)) == EAkUGCRpgTerrainKind::Water;
        bCrossed = bCrossed || Where.X > 400.0;
    }
    TestFalse(TEXT("The texture layers never make the river walkable"), bWet);
    TestTrue(TEXT("The hero still reaches the far bank"), bCrossed);
    return true;
}
#endif
