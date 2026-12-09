#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgUiTestsPrivate
{
    FAkUGCRpgUiElement Element(FName Id, EAkUGCRpgUiElementKind Kind = EAkUGCRpgUiElementKind::Text)
    {
        FAkUGCRpgUiElement E;
        E.Id = Id;
        E.Kind = Kind;
        return E;
    }

    FAkUGCRpgUiElement Panel(FName Id, EAkUGCRpgUiAnchor Anchor, double OffsetX, double OffsetY, double Width, double Height)
    {
        FAkUGCRpgUiElement E = Element(Id, EAkUGCRpgUiElementKind::Panel);
        E.Anchor = Anchor;
        E.Offset = FVector2D(OffsetX, OffsetY);
        E.Size = FVector2D(Width, Height);
        return E;
    }

    /** Example world plus a small HUD: a panel strip, a kill counter text and a gold bar. */
    FAkUGCRpgDocument UiDoc()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample();
        FAkUGCRpgUiElement Frame = Panel(TEXT("hud_frame"), EAkUGCRpgUiAnchor::BottomLeft, 16.0, -16.0, 320.0, 96.0);
        Frame.Depth = 1;
        Frame.Color = EAkUGCRpgUiColor::Dim;

        FAkUGCRpgUiElement Kills = Element(TEXT("hud_kills"));
        Kills.Text = TEXT("击杀：{kills}");
        Kills.Anchor = EAkUGCRpgUiAnchor::BottomLeft;
        Kills.Offset = FVector2D(28.0, -28.0);
        Kills.Size = FVector2D(280.0, 24.0);
        Kills.Depth = 2;
        Kills.Color = EAkUGCRpgUiColor::Gold;

        FAkUGCRpgUiElement Gold = Element(TEXT("hud_gold"), EAkUGCRpgUiElementKind::Bar);
        Gold.Text = TEXT("金币");
        Gold.Anchor = EAkUGCRpgUiAnchor::BottomLeft;
        Gold.Offset = FVector2D(28.0, -64.0);
        Gold.Size = FVector2D(280.0, 20.0);
        Gold.Depth = 2;
        Gold.ValueVariable = TEXT("gold");
        Gold.MaxValue = 500.0;

        D.Ui = { Frame, Kills, Gold };
        return D;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUiCodecTest, "AkUGC.Core.Rpg.UiDefinitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUiCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUiTestsPrivate;
    FString Error, Json, Again;
    FAkUGCRpgDocument Source, Read;

    // A document without a HUD keeps the key out of its JSON, so older maps stay byte-identical.
    Source = FAkUGCRpgDocumentCodec::CreateExample();
    Source.Ui.Reset();
    if (!TestTrue(TEXT("no-ui document serializes"), FAkUGCRpgDocumentCodec::ToJson(Source, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestFalse(TEXT("ui key omitted when empty"), Json.Contains(TEXT("\"ui\"")));

    Source = UiDoc();
    if (!TestTrue(TEXT("ui document serializes"), FAkUGCRpgDocumentCodec::ToJson(Source, Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("ui key present"), Json.Contains(TEXT("\"ui\"")));
    TestFalse(TEXT("default kind omitted"), Json.Contains(TEXT("\"kind\": \"Text\"")));
    TestFalse(TEXT("default maxValue omitted"), Json.Contains(TEXT("\"maxValue\": 100")));
    TestTrue(TEXT("authored maxValue is written"), Json.Contains(TEXT("\"maxValue\": 500")));
    if (!TestTrue(TEXT("ui document reads back"), FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error)))
    {
        AddError(Error);
        return false;
    }
    if (!TestTrue(TEXT("round trip serializes again"), FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("ui JSON is stable"), Json == Again);
    TestEqual(TEXT("element count"), Read.Ui.Num(), 3);
    const FAkUGCRpgUiElement* Gold = AkUGCRpgFindUiElement(Read, TEXT("hud_gold"));
    if (!TestNotNull(TEXT("bar found"), Gold)) { return false; }
    TestTrue(TEXT("bar kind"), Gold->Kind == EAkUGCRpgUiElementKind::Bar);
    TestEqual(TEXT("bar binding"), Gold->ValueVariable, FName(TEXT("gold")));
    TestTrue(TEXT("bar maxValue"), FMath::IsNearlyEqual(Gold->MaxValue, 500.0));
    TestTrue(TEXT("bar depth"), Gold->Depth == 2);
    TestEqual(TEXT("bar anchor"), static_cast<int32>(Gold->Anchor), static_cast<int32>(EAkUGCRpgUiAnchor::BottomLeft));
    TestTrue(TEXT("unknown element is null"), AkUGCRpgFindUiElement(Read, TEXT("nope")) == nullptr);

    // Palette entries are distinct, so two colours never collapse onto the same swatch.
    for (int32 A = 0; A < 6; ++A)
    {
        for (int32 B = A + 1; B < 6; ++B)
        {
            TestFalse(TEXT("palette colours differ"),
                AkUGCRpgUiColorValue(static_cast<EAkUGCRpgUiColor>(A)).Equals(AkUGCRpgUiColorValue(static_cast<EAkUGCRpgUiColor>(B))));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUiValidationTest, "AkUGC.Core.Rpg.UiValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUiValidationTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUiTestsPrivate;
    FString Error;
    FAkUGCRpgDocument Source = UiDoc();
    if (!TestTrue(TEXT("baseline UI validates"), FAkUGCRpgDocumentCodec::Validate(Source, &Error)))
    {
        AddError(Error);
        return false;
    }

    // The example world declares kills/gold/quest_state as scalars and no arrays.
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[1].Text = TEXT("击杀：{missing_variable}");
        TestFalse(TEXT("unknown placeholder rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[2].ValueVariable = NAME_None;
        TestFalse(TEXT("bar without a binding rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[0].ValueVariable = TEXT("gold");
        TestFalse(TEXT("panel with a binding rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[0].MaxValue = 250.0;
        TestFalse(TEXT("panel with maxValue rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[2].MaxValue = 0.0;
        TestFalse(TEXT("zero maxValue rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        FAkUGCRpgVariableDefinition Log;
        Log.Id = TEXT("log");
        Log.ArraySize = 8;
        D.Variables.Add(Log);
        D.Ui[2].ValueVariable = TEXT("log");
        TestFalse(TEXT("bar on an array variable rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[0].Size = FVector2D(4.0, 96.0);
        TestFalse(TEXT("tiny rect rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[0].Offset = FVector2D(99999.0, 0.0);
        TestFalse(TEXT("huge offset rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[0].Depth = AkUGCRpgLimits::MaxUiDepth + 1;
        TestFalse(TEXT("depth over budget rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[0].Text = TEXT("有文字的面板");
        TestFalse(TEXT("panel text rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        D.Ui[1].Id = TEXT("hud_frame");
        TestFalse(TEXT("duplicate element id rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    {
        FAkUGCRpgDocument D = Source;
        for (int32 Index = 0; Index <= AkUGCRpgLimits::MaxUiElements; ++Index)
        {
            FAkUGCRpgUiElement Extra = Element(*FString::Printf(TEXT("extra_%d"), Index));
            Extra.Text = TEXT(".");
            D.Ui.Add(Extra);
        }
        TestFalse(TEXT("budget rejected"), FAkUGCRpgDocumentCodec::Validate(D, &Error));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgUiLayoutTest, "AkUGC.Core.Rpg.UiLayout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgUiLayoutTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgUiTestsPrivate;
    const FVector2D Viewport(1920.0, 1080.0);

    // Bottom-left grows up and right from the corner it is pinned to.
    FAkUGCRpgUiElement E = Panel(TEXT("p"), EAkUGCRpgUiAnchor::BottomLeft, 16.0, -16.0, 320.0, 96.0);
    FAkUGCRpgUiRect R = FAkUGCRpgUiLayout::Resolve(E, Viewport);
    TestTrue(TEXT("bottom-left x"), FMath::IsNearlyEqual(R.X, 16.0));
    TestTrue(TEXT("bottom-left y"), FMath::IsNearlyEqual(R.Y, 1080.0 - 16.0 - 96.0));
    TestTrue(TEXT("size kept"), FMath::IsNearlyEqual(R.Width, 320.0) && FMath::IsNearlyEqual(R.Height, 96.0));

    // Every other anchor pins the matching corner/edge in the same way.
    E.Anchor = EAkUGCRpgUiAnchor::TopRight;
    E.Offset = FVector2D(-16.0, 16.0);
    R = FAkUGCRpgUiLayout::Resolve(E, Viewport);
    TestTrue(TEXT("top-right x"), FMath::IsNearlyEqual(R.X, 1920.0 - 16.0 - 320.0));
    TestTrue(TEXT("top-right y"), FMath::IsNearlyEqual(R.Y, 16.0));

    E.Anchor = EAkUGCRpgUiAnchor::Center;
    E.Offset = FVector2D::ZeroVector;
    R = FAkUGCRpgUiLayout::Resolve(E, Viewport);
    TestTrue(TEXT("center x"), FMath::IsNearlyEqual(R.X, 960.0 - 160.0));
    TestTrue(TEXT("center y"), FMath::IsNearlyEqual(R.Y, 540.0 - 48.0));

    E.Anchor = EAkUGCRpgUiAnchor::BottomCenter;
    E.Offset = FVector2D(0.0, -8.0);
    R = FAkUGCRpgUiLayout::Resolve(E, Viewport);
    TestTrue(TEXT("bottom-center x"), FMath::IsNearlyEqual(R.X, 960.0 - 160.0));
    TestTrue(TEXT("bottom-center y"), FMath::IsNearlyEqual(R.Y, 1080.0 - 8.0 - 96.0));

    // An element pushed off screen is pulled back so it stays fully visible.
    E = Panel(TEXT("p"), EAkUGCRpgUiAnchor::TopLeft, -200.0, -200.0, 320.0, 96.0);
    R = FAkUGCRpgUiLayout::Resolve(E, Viewport);
    TestTrue(TEXT("clamped x"), FMath::IsNearlyEqual(R.X, 0.0));
    TestTrue(TEXT("clamped y"), FMath::IsNearlyEqual(R.Y, 0.0));
    E.Anchor = EAkUGCRpgUiAnchor::BottomRight;
    E.Offset = FVector2D(400.0, 400.0);
    R = FAkUGCRpgUiLayout::Resolve(E, Viewport);
    TestTrue(TEXT("clamped right"), FMath::IsNearlyEqual(R.X, 1920.0 - 320.0));
    TestTrue(TEXT("clamped bottom"), FMath::IsNearlyEqual(R.Y, 1080.0 - 96.0));

    // A rect larger than the viewport cannot fit, so it is pinned to the origin instead of scrolling away.
    E = Panel(TEXT("p"), EAkUGCRpgUiAnchor::Center, 0.0, 0.0, 4000.0, 3000.0);
    R = FAkUGCRpgUiLayout::Resolve(E, Viewport);
    TestTrue(TEXT("oversize pinned at origin"), FMath::IsNearlyEqual(R.X, 0.0) && FMath::IsNearlyEqual(R.Y, 0.0));

    // Degenerate viewports never produce negative or NaN coordinates.
    R = FAkUGCRpgUiLayout::Resolve(Panel(TEXT("p"), EAkUGCRpgUiAnchor::Center, 0.0, 0.0, 320.0, 96.0), FVector2D(0.0, 0.0));
    TestTrue(TEXT("empty viewport is finite"), FMath::IsFinite(R.X) && FMath::IsFinite(R.Y) && R.X >= 0.0 && R.Y >= 0.0);

    // Draw order sorts by depth and keeps authored order inside one depth.
    const FAkUGCRpgDocument Doc = UiDoc();
    TArray<FAkUGCRpgUiPlacement> Placements;
    FAkUGCRpgUiLayout::ResolveInDrawOrder(Doc, Viewport, Placements);
    if (!TestEqual(TEXT("every element resolved"), Placements.Num(), Doc.Ui.Num())) { return false; }
    TestEqual(TEXT("frame first"), Placements[0].Id, FName(TEXT("hud_frame")));
    TestEqual(TEXT("kills second"), Placements[1].Id, FName(TEXT("hud_kills")));
    TestEqual(TEXT("gold third"), Placements[2].Id, FName(TEXT("hud_gold")));
    TestTrue(TEXT("placement matches resolve"), Placements[2].Rect == FAkUGCRpgUiLayout::Resolve(Doc.Ui[2], Viewport));
    return true;
}
#endif
