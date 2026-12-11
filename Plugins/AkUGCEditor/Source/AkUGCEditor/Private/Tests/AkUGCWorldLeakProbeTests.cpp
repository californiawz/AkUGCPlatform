#include "Misc/AutomationTest.h"
#include "FileHelpers.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
    /** Loads a map and moves on. */
    DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FAkUGCLeakProbeLoadMap, FString, MapName);
    bool FAkUGCLeakProbeLoadMap::Update()
    {
        UE_LOG(LogTemp, Display, TEXT("[LeakProbe] loading %s"), *MapName);
        return FEditorFileUtils::LoadMap(MapName, false, false);
    }

    /** Requests PIE and only finishes once a play world exists. */
    DEFINE_LATENT_AUTOMATION_COMMAND(FAkUGCLeakProbeStartPIE);
    bool FAkUGCLeakProbeStartPIE::Update()
    {
        if (!GEditor)
        {
            return true;
        }
        if (GEditor->PlayWorld)
        {
            UE_LOG(LogTemp, Display, TEXT("[LeakProbe] PIE running in %s"), *GEditor->PlayWorld->GetName());
            return true;
        }
        static double RequestedAt = 0.0;
        const double Now = FPlatformTime::Seconds();
        if (RequestedAt == 0.0)
        {
            RequestedAt = Now;
            FRequestPlaySessionParams Params;
            Params.WorldType = EPlaySessionWorldType::PlayInEditor;
            GEditor->RequestPlaySession(Params);
            UE_LOG(LogTemp, Display, TEXT("[LeakProbe] requested PIE"));
            return false;
        }
        if (Now - RequestedAt > 30.0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[LeakProbe] PIE never started"));
            return true;
        }
        return false;
    }

    /** Ends PIE. The editor's world-leak check runs in the teardown this triggers. */
    DEFINE_LATENT_AUTOMATION_COMMAND(FAkUGCLeakProbeStopPIE);
    bool FAkUGCLeakProbeStopPIE::Update()
    {
        if (!GEditor)
        {
            return true;
        }
        if (!GEditor->PlayWorld)
        {
            UE_LOG(LogTemp, Display, TEXT("[LeakProbe] PIE stopped"));
            return true;
        }
        static double RequestedAt = 0.0;
        const double Now = FPlatformTime::Seconds();
        if (RequestedAt == 0.0)
        {
            RequestedAt = Now;
            GEditor->RequestEndPlayMap();
            UE_LOG(LogTemp, Display, TEXT("[LeakProbe] requested PIE stop"));
            return false;
        }
        return Now - RequestedAt > 30.0;
    }
}

/**
 * Temporary diagnostic: load the playable map, start PIE, stop it — the teardown the editor checks for world leaks.
 *
 * Run headless with `-LogCmds="LogEditorServer Verbose"`; the leaked object names are printed right before the fatal.
 * Delete this test once the leak is fixed.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCWorldLeakProbeTest, "AkUGC.Diagnostic.WorldLeakProbe",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCWorldLeakProbeTest::RunTest(const FString& Parameters)
{
    // Off unless asked for: it starts PIE inside the editor, which no ordinary suite run should do by accident.
    if (!FParse::Param(FCommandLine::Get(), TEXT("RpgLeakProbe")))
    {
        AddInfo(TEXT("Skipped: pass -RpgLeakProbe to run the world leak probe"));
        return true;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FAkUGCLeakProbeLoadMap(TEXT("/Game/Maps/RPG_CreatorDemo")));
    ADD_LATENT_AUTOMATION_COMMAND(FAkUGCLeakProbeStartPIE());
    ADD_LATENT_AUTOMATION_COMMAND(FAkUGCLeakProbeStopPIE());
    return true;
}

#endif
