#include "Misc/AutomationTest.h"
#include "Rpg/AkUGCRpgDocument.h"
#include "Rpg/AkUGCRpgRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace AkUGCRpgSoundTestsPrivate
{
    using EAT = EAkUGCRpgActionType;
    using EET = EAkUGCRpgEventType;

    FAkUGCRpgAction Action(EAT Type, FName Key = NAME_None, FName Target = NAME_None)
    {
        FAkUGCRpgAction A; A.Type = Type; A.Key = Key; A.Target = Target; return A;
    }
    FAkUGCRpgTriggerDefinition Trigger(FName Id, EET Event, FName Key, TArray<FAkUGCRpgAction> Actions)
    {
        FAkUGCRpgTriggerDefinition T; T.Id = Id; T.DisplayName = Id.ToString(); T.Event = Event; T.EventKey = Key;
        T.Actions = MoveTemp(Actions); return T;
    }
    FAkUGCRpgSoundDefinition Sound(FName Id, const TCHAR* Path = TEXT("/Game/Audio/Hit"))
    {
        FAkUGCRpgSoundDefinition S; S.Id = Id; S.DisplayName = Id.ToString(); S.AssetPath = Path; return S;
    }
    /** Example world plus one cue; the map-start cue has no unit, so it must play as 2D. */
    FAkUGCRpgDocument SoundDoc()
    {
        auto D = FAkUGCRpgDocumentCodec::CreateExample();
        D.Sounds = { Sound(TEXT("hit")), Sound(TEXT("roar")) };
        D.Triggers = {
            Trigger(TEXT("intro"), EET::GameStart, NAME_None, { Action(EAT::PlaySound, TEXT("hit")) }),
            Trigger(TEXT("greet"), EET::Interact, TEXT("quest_giver"),
                { Action(EAT::PlaySound, TEXT("roar"), TEXT("quest_giver")) }),
            Trigger(TEXT("on_hit"), EET::UnitKilled, TEXT("gnoll"),
                { Action(EAT::PlaySound, TEXT("hit")) }) };
        return D;
    }
    /** Snapshots come back by value, so callers keep their own copy and read the cue out of it. */
    bool LastCue(const FAkUGCRpgRuntime& R, FAkUGCRpgSoundEvent& Out)
    {
        const FAkUGCRpgSnapshot Snapshot = R.GetSnapshot();
        if (Snapshot.SoundEvents.IsEmpty()) { return false; }
        Out = Snapshot.SoundEvents.Last();
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSoundCodecTest, "AkUGC.Core.Rpg.SoundDefinitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSoundCodecTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSoundTestsPrivate;
    FString Error, Json, Again;
    FAkUGCRpgDocument Source, Read;

    Source = FAkUGCRpgDocumentCodec::CreateExample();
    Source.Sounds = { Sound(TEXT("hit")), Sound(TEXT("roar"), TEXT("/Engine/EditorSounds/Notifications/CompileSuccess")) };
    Source.Sounds[1].Volume = 0.5;
    Source.Sounds[1].Pitch = 2.0;
    Source.Sounds[1].bLoop = true;
    Source.Sounds[1].b3D = false;
    TestTrue(TEXT("Sound document validates"), FAkUGCRpgDocumentCodec::Validate(Source, &Error));
    if (!FAkUGCRpgDocumentCodec::ToJson(Source, Json, &Error)) { AddError(Error); return false; }
    TestTrue(TEXT("Cue id is written"), Json.Contains(TEXT("\"sounds\"")) && Json.Contains(TEXT("\"assetPath\": \"/Game/Audio/Hit\"")));
    if (!FAkUGCRpgDocumentCodec::FromJson(Json, Read, &Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Cue count survives"), Read.Sounds.Num(), 2);
    TestTrue(TEXT("Volume survives"), FMath::IsNearlyEqual(Read.Sounds[1].Volume, 0.5));
    TestTrue(TEXT("Pitch survives"), FMath::IsNearlyEqual(Read.Sounds[1].Pitch, 2.0));
    TestTrue(TEXT("Loop survives"), Read.Sounds[1].bLoop);
    TestFalse(TEXT("2D flag survives"), Read.Sounds[1].b3D);
    TestTrue(TEXT("Defaults are omitted"), !Json.Contains(TEXT("\"volume\": 1")) && !Json.Contains(TEXT("\"pitch\": 1")));
    if (!FAkUGCRpgDocumentCodec::ToJson(Read, Again, &Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Sound round trip is byte stable"), Again, Json);

    // A document without cues never mentions the key, so old documents stay byte identical.
    FAkUGCRpgDocument Plain = FAkUGCRpgDocumentCodec::CreateExample();
    FString PlainJson;
    TestTrue(TEXT("Plain document serializes"), FAkUGCRpgDocumentCodec::ToJson(Plain, PlainJson, &Error));
    TestFalse(TEXT("No sounds key when empty"), PlainJson.Contains(TEXT("\"sounds\"")));

    const auto Rejected = [this](FAkUGCRpgDocument Doc, const TCHAR* Why)
    {
        FString Reason;
        TestFalse(Why, FAkUGCRpgDocumentCodec::Validate(Doc, &Reason));
        TestTrue(FString::Printf(TEXT("%s explains itself"), Why), !Reason.IsEmpty());
    };
    FAkUGCRpgDocument Bad = FAkUGCRpgDocumentCodec::CreateExample();
    Bad.Sounds = { Sound(TEXT("hit"), TEXT("")) };
    Rejected(Bad, TEXT("Empty asset path is rejected"));
    Bad.Sounds = { Sound(TEXT("hit"), TEXT("/Game/Audio/Hit/")) };
    Rejected(Bad, TEXT("Trailing slash is rejected"));
    Bad.Sounds = { Sound(TEXT("hit"), TEXT("Game/Audio/Hit")) };
    Rejected(Bad, TEXT("Path outside /Game or /Engine is rejected"));
    Bad.Sounds = { Sound(TEXT("hit"), TEXT("/Game/../Secret")) };
    Rejected(Bad, TEXT("Parent traversal is rejected"));
    Bad.Sounds = { Sound(TEXT("hit")), Sound(TEXT("hit"), TEXT("/Game/Audio/Other")) };
    Rejected(Bad, TEXT("Duplicate cue ids are rejected"));
    Bad.Sounds = { Sound(TEXT("hit")) };
    Bad.Sounds[0].Volume = 1.5;
    Rejected(Bad, TEXT("Volume above 1 is rejected"));
    Bad.Sounds = { Sound(TEXT("hit")) };
    Bad.Sounds[0].Pitch = 0.1;
    Rejected(Bad, TEXT("Pitch below 0.25 is rejected"));
    Bad.Sounds.Reset();
    for (int32 I = 0; I <= AkUGCRpgLimits::MaxSounds; ++I)
    {
        Bad.Sounds.Add(Sound(*FString::Printf(TEXT("cue_%d"), I)));
    }
    Rejected(Bad, TEXT("More cues than the budget is rejected"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAkUGCRpgSoundRuntimeTest, "AkUGC.Core.Rpg.SoundActions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAkUGCRpgSoundRuntimeTest::RunTest(const FString& Parameters)
{
    using namespace AkUGCRpgSoundTestsPrivate;
    FString Error;
    const FAkUGCRpgDocument Doc = SoundDoc();
    TestTrue(TEXT("Sound document validates"), FAkUGCRpgDocumentCodec::Validate(Doc, &Error));

    FAkUGCRpgRuntime R;
    if (!R.Load(Doc, &Error) || !R.Start(&Error)) { AddError(Error); return false; }
    // GameStart runs without a triggering unit, so the cue carries no source and plays as 2D.
    FAkUGCRpgSoundEvent Cue;
    if (!TestTrue(TEXT("GameStart raises a cue"), LastCue(R, Cue))) { return false; }
    TestEqual(TEXT("Cue is the authored one"), Cue.Id, FName(TEXT("hit")));
    TestTrue(TEXT("Cue without a unit has no source"), Cue.Source.IsNone());
    TestFalse(TEXT("Cue without a unit is 2D"), Cue.b3D);
    TestTrue(TEXT("Cue carries the authored volume"), FMath::IsNearlyEqual(Cue.Volume, 1.0));
    TestEqual(TEXT("Cue count is one"), R.GetSnapshot().SoundEvents.Num(), 1);

    // Draining is presentation-only: units, kills and triggers are untouched.
    R.DrainSoundEvents();
    TestEqual(TEXT("Drain clears played cues"), R.GetSnapshot().SoundEvents.Num(), 0);
    TestEqual(TEXT("Drain keeps units"), R.GetSnapshot().Units.Num(), Doc.Entities.Num());

    // A targeted cue plays at the target entity's location.
    if (!R.Dispatch(EET::Interact, TEXT("quest_giver"), TEXT("hero"), &Error)) { AddError(Error); return false; }
    if (!TestTrue(TEXT("Interact raises a cue"), LastCue(R, Cue))) { return false; }
    TestEqual(TEXT("Targeted cue id"), Cue.Id, FName(TEXT("roar")));
    TestEqual(TEXT("Targeted cue source"), Cue.Source, FName(TEXT("quest_giver")));
    TestTrue(TEXT("Targeted cue is 3D"), Cue.b3D);
    TestEqual(TEXT("Cue sits at the target"), Cue.Location, FVector(-400.0, 0.0, 0.0));

    // An unregistered id is caught by validation, so the runtime never sees one.
    FAkUGCRpgDocument Bad = SoundDoc();
    for (auto& T : Bad.Triggers) { for (auto& A : T.Actions) { if (A.Type == EAT::PlaySound) { A.Key = TEXT("missing"); } } }
    TestFalse(TEXT("Unknown cue id fails validation"), FAkUGCRpgDocumentCodec::Validate(Bad, &Error));

    // The ring keeps the newest cues and drops the oldest, so a burst never grows the snapshot.
    FAkUGCRpgDocument Burst = FAkUGCRpgDocumentCodec::CreateExample();
    Burst.Sounds = { Sound(TEXT("hit")) };
    Burst.Triggers.Reset();
    for (int32 Group = 0; Group < 6; ++Group)
    {
        TArray<FAkUGCRpgAction> Many;
        for (int32 I = 0; I < 8; ++I) { Many.Add(Action(EAT::PlaySound, TEXT("hit"))); }
        Burst.Triggers.Add(Trigger(*FString::Printf(TEXT("spam_%d"), Group), EET::GameStart, NAME_None, Many));
    }
    FAkUGCRpgRuntime BurstRuntime;
    if (!BurstRuntime.Load(Burst, &Error) || !BurstRuntime.Start(&Error)) { AddError(Error); return false; }
    TestEqual(TEXT("Cue ring is bounded"), BurstRuntime.GetSnapshot().SoundEvents.Num(), AkUGCRpgLimits::MaxSoundEvents);
    return true;
}
#endif
