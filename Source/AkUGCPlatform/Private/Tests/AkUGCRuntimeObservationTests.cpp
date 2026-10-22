#include "Misc/AutomationTest.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Release/AkUGCRuntimeObservation.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAkUGCRuntimeObservationBodyTest,
	"AkUGC.Runtime.Observation.BodyAndMarker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCRuntimeObservationBodyTest::RunTest(const FString& Parameters)
{
	const FGuid ReleaseId(0x11111111, 0x22223333, 0x44445555, 0x66666666);
	const FString Canonical =
		ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString Digits = ReleaseId.ToString(EGuidFormats::Digits);
	FString Body;
	FString Key;
	FString Error;
	TestTrue(
		TEXT("Load body is exact"),
		FAkUGCRuntimeObservation::BuildBody(
			EAkUGCRuntimeObservationKind::Load,
			ReleaseId,
			25,
			Body,
			Key,
			Error));
	TestEqual(
		TEXT("Load JSON"),
		Body,
		FString::Printf(
			TEXT("{\"kind\":\"load\",\"releaseId\":\"%s\",\"durationMs\":25}"),
			*Canonical));
	TestEqual(TEXT("Load key"), Key, TEXT("akugc-load-") + Digits);
	TestTrue(
		TEXT("Session body omits duration"),
		FAkUGCRuntimeObservation::BuildBody(
			EAkUGCRuntimeObservationKind::SessionCompleted,
			ReleaseId,
			0,
			Body,
			Key,
			Error));
	TestFalse(TEXT("Session JSON has no duration"), Body.Contains(TEXT("durationMs")));
	TestFalse(
		TEXT("Negative duration is rejected"),
		FAkUGCRuntimeObservation::BuildBody(
			EAkUGCRuntimeObservationKind::Load,
			ReleaseId,
			-1,
			Body,
			Key,
			Error));

	FAkUGCHttpResult Accepted;
	Accepted.StatusCode = 201;
	Accepted.EffectiveUrl = TEXT("http://127.0.0.1:8088/v1/observations");
	const FString Response = TEXT("{\"created\":true}");
	FTCHARToUTF8 Bytes(*Response);
	Accepted.Body.Append(
		reinterpret_cast<const uint8*>(Bytes.Get()),
		Bytes.Length());
	bool bCreated = false;
	TestTrue(
		TEXT("Created response parses"),
		FAkUGCRuntimeObservation::ParseResponse(
			Accepted,
			Accepted.EffectiveUrl,
			bCreated,
			Error));
	TestTrue(TEXT("Created flag"), bCreated);
	Accepted.Body.Reset();
	const FString Extra = TEXT("{\"created\":true,\"releaseId\":\"x\"}");
	FTCHARToUTF8 ExtraBytes(*Extra);
	Accepted.Body.Append(
		reinterpret_cast<const uint8*>(ExtraBytes.Get()),
		ExtraBytes.Length());
	TestFalse(
		TEXT("Extra response field is rejected"),
		FAkUGCRuntimeObservation::ParseResponse(
			Accepted,
			Accepted.EffectiveUrl,
			bCreated,
			Error));

	const FString Marker = FPaths::CreateTempFilename(
		*FPaths::ProjectSavedDir(),
		TEXT("AkUGCObservation"),
		TEXT(".json"));
	FAkUGCRuntimeObservation Observation;
	Observation.SetMarkerPathForTest(Marker);
	TestTrue(
		TEXT("Open marker is written"),
		Observation.WriteOpenMarkerForTest(
			ReleaseId,
			TEXT("http://127.0.0.1:8088")));
	TestTrue(TEXT("Marker remains for the same release"), Observation.HasOpenMarkerForTest());
	const FString First = [&Marker]()
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *Marker);
		return Text;
	}();
	TestTrue(
		TEXT("Rewriting the same session keeps the crash key"),
		Observation.WriteOpenMarkerForTest(
			ReleaseId,
			TEXT("http://127.0.0.1:8088")));
	FString Second;
	FFileHelper::LoadFileToString(Second, *Marker);
	TestEqual(TEXT("Crash key is stable for one open session"), First, Second);
	Observation.Configure(
		TEXT("http://127.0.0.1:1"),
		TEXT("player-token"));
	TestTrue(
		TEXT("Different registry does not consume the marker"),
		Observation.HasOpenMarkerForTest());
	IFileManager::Get().Delete(*Marker, false, true);
	return true;
}

#endif
