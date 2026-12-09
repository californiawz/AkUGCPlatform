#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS
/**
 * Lockstep needs both machines to roll the same numbers.
 *
 * The seed used to come from the wall clock, which meant two peers that loaded the exact same map started from
 * different random streams - a divergence that would look like a network bug on the first random roll. The seed is
 * now a function of the document text, so this test pins the two properties the room relies on: same map, same
 * seed; different map, different stream.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgRuntimeDocumentSeedTest,"AkUGC.Core.Rpg.RuntimeDocumentSeed",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgRuntimeDocumentSeedTest::RunTest(const FString& Parameters)
{
    FString Json;
    FString Error;
    if (!TestTrue(TEXT("Example document serializes"), FAkUGCRpgDocumentCodec::ToJson(
            FAkUGCRpgDocumentCodec::CreateExample(), Json, &Error)))
    {
        AddError(Error);
        return false;
    }
    const int32 Seed = FAkUGCRpgRuntime::DocumentSeed(Json);
    TestEqual(TEXT("The same document always yields the same seed"), FAkUGCRpgRuntime::DocumentSeed(Json), Seed);
    TestTrue(TEXT("The seed fits the positive int32 stream"), Seed >= 0);

    // One character of difference is enough: the seed may not be a constant that merely looks per-document.
    FString Edited = Json;
    Edited.AppendChar(TEXT(' '));
    TestNotEqual(TEXT("A different document yields a different seed"), FAkUGCRpgRuntime::DocumentSeed(Edited), Seed);

    // And the value is accepted exactly where the runtime allows a seed: between load and start.
    FAkUGCRpgDocument Document;
    if (!TestTrue(TEXT("Document parses back"), FAkUGCRpgDocumentCodec::FromJson(Json, Document, &Error)))
    {
        AddError(Error);
        return false;
    }
    FAkUGCRpgRuntime Runtime;
    if (!TestTrue(TEXT("Runtime loads"), Runtime.Load(Document, &Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("The document seed is accepted before start"), Runtime.SetRandomSeed(Seed, &Error));
    if (!TestTrue(TEXT("Runtime starts"), Runtime.Start(&Error)))
    {
        AddError(Error);
        return false;
    }
    TestFalse(TEXT("The seed is refused once the match runs"), Runtime.SetRandomSeed(Seed + 1, &Error));
    return true;
}
#endif
