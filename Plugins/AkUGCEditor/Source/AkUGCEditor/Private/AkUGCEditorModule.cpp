#include "AkUGCEditorModule.h"

#include "Editor.h"
#include "Subsystem/AkUGCEditorSubsystem.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SAkUGCCreatorPanel.h"
#include "Copilot/AkUGCCopilotTransport.h"
#include "Rpg/AkUGCRpgCreatorSubsystem.h"
#include "Widgets/SAkUGCRpgCreatorPanel.h"

namespace { const FName RpgCreatorTabName(TEXT("AkUGCRpgCreator")); }

const FName FAkUGCEditorModule::CreatorTabName(TEXT("AkUGCCreator"));

void FAkUGCEditorModule::StartupModule()
{
    FAkUGCCopilotTransport::Initialize();
    FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
        CreatorTabName,
        FOnSpawnTab::CreateRaw(this, &FAkUGCEditorModule::SpawnCreatorTab))
        .SetDisplayName(FText::FromString(TEXT("AkUGC Creator Studio")))
        .SetMenuType(ETabSpawnerMenuType::Hidden);

    FGlobalTabmanager::Get()->RegisterNomadTabSpawner(RpgCreatorTabName,
        FOnSpawnTab::CreateRaw(this, &FAkUGCEditorModule::SpawnRpgCreatorTab))
        .SetDisplayName(FText::FromString(TEXT("AkUGC RPG 玩法工坊")))
        .SetMenuType(ETabSpawnerMenuType::Enabled);
    UToolMenus::RegisterStartupCallback(
        FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAkUGCEditorModule::RegisterMenus));
}

void FAkUGCEditorModule::ShutdownModule()
{
    for (auto& Weak : CreatorTabs)
    {
        if (auto Tab = Weak.Pin()) { Tab->SetContent(SNullWidget::NullWidget); Tab->RequestCloseTab(); }
    }
    CreatorTabs.Reset();
    FAkUGCCopilotTransport::Shutdown();
    UToolMenus::UnRegisterStartupCallback(this);
    UToolMenus::UnregisterOwner(this);
    FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(CreatorTabName);
    FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(RpgCreatorTabName);
}

void FAkUGCEditorModule::RegisterMenus()
{
    FToolMenuOwnerScoped OwnerScoped(this);
    UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Window"));
    FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("WindowLayout"));
    Section.AddMenuEntry(
        TEXT("OpenAkUGCCreator"),
        FText::FromString(TEXT("AkUGC Creator Studio")),
        FText::FromString(TEXT("Open the AkUGC Creator Studio panel.")),
        FSlateIcon(),
        FUIAction(FExecuteAction::CreateLambda([]()
        {
            FGlobalTabmanager::Get()->TryInvokeTab(CreatorTabName);
        })));
}

TSharedRef<SDockTab> FAkUGCEditorModule::SpawnCreatorTab(const FSpawnTabArgs& Args)
{
    UAkUGCEditorSubsystem* Subsystem = GEditor
        ? GEditor->GetEditorSubsystem<UAkUGCEditorSubsystem>()
        : nullptr;

    TSharedRef<SDockTab> Tab = SNew(SDockTab)
        .TabRole(ETabRole::NomadTab)
        [
            SNew(SAkUGCCreatorPanel, Subsystem)
        ];
    CreatorTabs.Add(Tab);
    return Tab;
}

TSharedRef<SDockTab> FAkUGCEditorModule::SpawnRpgCreatorTab(const FSpawnTabArgs& Args)
{
    auto* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAkUGCRpgCreatorSubsystem>() : nullptr;
    TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)
        [SNew(SAkUGCRpgCreatorPanel, Subsystem)];
    CreatorTabs.Add(Tab);
    return Tab;
}

IMPLEMENT_MODULE(FAkUGCEditorModule, AkUGCEditor)
