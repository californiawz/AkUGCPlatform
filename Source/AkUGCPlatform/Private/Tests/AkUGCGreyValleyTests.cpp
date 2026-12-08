#include "Misc/AutomationTest.h"

#include "Game/AkUGCGreyValleyLayout.h"
#include "Prefab/AkUGCOfficialPrefabCatalog.h"
#include "Prefab/AkUGCPrefabRegistry.h"
#include "Template/AkUGCTowerDefenseBot.h"
#include "Validation/AkUGCDocumentValidator.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FAkUGCGreyValleyLayoutTest,
    "AkUGC.Runtime.GreyValley.LayoutAndPlayerBuild",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext
        | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCGreyValleyLayoutTest::RunTest(const FString& Parameters)
{
    FAkUGCPrefabRegistry Registry;
    FAkUGCProjectDocument Document;
    FString Error;
    if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, &Error)
        || !AkUGCGreyValley::BuildDocument(Registry, Document, &Error))
    {
        AddError(Error);
        return false;
    }

    // 文档结构：单场景、三波、初始 500 金、6 个玩家塔位且全空。
    const FAkUGCValidationResult Validation = FAkUGCDocumentValidator::Validate(Document);
    TestTrue(TEXT("Grey Valley document validates"), Validation.IsValid());
    for (const FAkUGCValidationIssue& Issue : Validation.Issues)
    {
        AddInfo(Issue.Path + TEXT(": ") + Issue.Message);
    }
    if (!TestEqual(TEXT("Scene count"), Document.Scenes.Num(), 1)) { return false; }
    TestEqual(TEXT("Wave count"), Document.Scenes[0].Ruleset.Waves.Num(), 3);
    TestEqual(TEXT("Initial resources"), Document.Scenes[0].Ruleset.InitialResources, AkUGCGreyValley::InitialResources);

    TArray<FAkUGCPlayerBuildSlotView> Slots = AkUGCGreyValley::GetPlayerBuildSlots(Document);
    if (!TestEqual(TEXT("Player slot count"), Slots.Num(), AkUGCGreyValley::SlotCount)) { return false; }
    for (int32 Index = 0; Index < Slots.Num(); ++Index)
    {
        TestEqual(TEXT("Slot index order"), Slots[Index].Index, Index);
        TestFalse(TEXT("Slot starts empty"), Slots[Index].bOccupied);
    }

    // Bot 只占用 tower.basic 塔位，灰谷隘口塔位应全部跳过。
    FAkUGCCommandTransaction BotTransaction;
    int32 BotTowers = -1;
    if (TestTrue(TEXT("Bot preparation runs"),
        FAkUGCTowerDefenseBot::BuildPreparationTransaction(Document, Registry, BotTransaction, BotTowers, &Error)))
    {
        TestEqual(TEXT("Bot builds no towers on player slots"), BotTowers, 0);
    }

    // 建塔扣 100 金，再按一次拆除全额返还。
    bool bBuilt = false;
    TestTrue(TEXT("Build tower on slot 1"), AkUGCGreyValley::TogglePlayerTower(Document, 0, Registry, bBuilt, &Error));
    TestTrue(TEXT("Slot 1 built"), bBuilt);
    TestEqual(TEXT("Resources after build"), Document.Scenes[0].Ruleset.InitialResources,
        AkUGCGreyValley::InitialResources - AkUGCGreyValley::TowerCost);
    TestTrue(TEXT("Slot 1 occupied"), AkUGCGreyValley::GetPlayerBuildSlots(Document)[0].bOccupied);
    TestTrue(TEXT("Document with player tower validates"), FAkUGCDocumentValidator::Validate(Document).IsValid());

    TestTrue(TEXT("Remove tower on slot 1"), AkUGCGreyValley::TogglePlayerTower(Document, 0, Registry, bBuilt, &Error));
    TestFalse(TEXT("Slot 1 removed"), bBuilt);
    TestEqual(TEXT("Resources refunded"), Document.Scenes[0].Ruleset.InitialResources, AkUGCGreyValley::InitialResources);
    TestFalse(TEXT("Slot 1 empty again"), AkUGCGreyValley::GetPlayerBuildSlots(Document)[0].bOccupied);

    // 500 金最多建 5 座，第 6 座因金币不足失败。
    for (int32 Index = 0; Index < 5; ++Index)
    {
        TestTrue(FString::Printf(TEXT("Build slot %d"), Index + 1),
            AkUGCGreyValley::TogglePlayerTower(Document, Index, Registry, bBuilt, &Error));
    }
    TestEqual(TEXT("Resources exhausted"), Document.Scenes[0].Ruleset.InitialResources, 0);
    FString GoldError;
    TestFalse(TEXT("Sixth tower rejected without gold"),
        AkUGCGreyValley::TogglePlayerTower(Document, 5, Registry, bBuilt, &GoldError));
    TestFalse(TEXT("Gold error reported"), GoldError.IsEmpty());

    FString SlotError;
    TestFalse(TEXT("Out-of-range slot rejected"),
        AkUGCGreyValley::TogglePlayerTower(Document, AkUGCGreyValley::SlotCount, Registry, bBuilt, &SlotError));
    return true;
}

#endif
