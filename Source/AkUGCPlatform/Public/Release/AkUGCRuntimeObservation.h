#pragma once

#include "CoreMinimal.h"
#include "Network/AkUGCHttpTransport.h"

enum class EAkUGCRuntimeObservationKind : uint8
{
	Load,
	Crash,
	SessionCompleted
};

class AKUGCPLATFORM_API FAkUGCRuntimeObservation
{
public:
	~FAkUGCRuntimeObservation();

	void Configure(const FString& RegistryBaseUrl, const FString& BearerToken);
	void NoteLoadStarted();
	bool ReportLoad(const FGuid& ReleaseId);
	bool OpenSession(const FGuid& ReleaseId);
	bool ReportSessionCompleted(const FGuid& ReleaseId);
	void Poll();

	bool HasPendingRequest() const { return Request.IsValid(); }
	const FString& GetFailureCode() const { return FailureCode; }

	static FString MarkerPath();
	static bool BuildBody(
		EAkUGCRuntimeObservationKind Kind,
		const FGuid& ReleaseId,
		int32 DurationMs,
		FString& OutBody,
		FString& OutIdempotencyKey,
		FString& OutError);
	static bool ParseResponse(
		const FAkUGCHttpResult& Transport,
		const FString& ExpectedUrl,
		bool& bOutCreated,
		FString& OutError);

#if WITH_DEV_AUTOMATION_TESTS
	void SetMarkerPathForTest(const FString& Path);
	bool WriteOpenMarkerForTest(
		const FGuid& ReleaseId,
		const FString& RegistryBaseUrl);
	bool HasOpenMarkerForTest() const;
#endif

private:
	struct FPending
	{
		EAkUGCRuntimeObservationKind Kind =
			EAkUGCRuntimeObservationKind::Load;
		FGuid ReleaseId;
		int32 DurationMs = 0;
		FString IdempotencyKey;
	};

	bool Enqueue(
		EAkUGCRuntimeObservationKind Kind,
		const FGuid& ReleaseId,
		int32 DurationMs,
		const FString& IdempotencyKey);
	void StartNext();
	void Finish(const FAkUGCHttpResult& Result);
	bool WriteOpenMarker(const FGuid& ReleaseId);
	bool ReadOpenMarker(
		FGuid& OutReleaseId,
		FString& OutCrashKey,
		FString& OutRegistryBase) const;
	void DeleteOpenMarker() const;
	void TryReportPendingCrash();
	void ResetToken();
	FString ActiveMarkerPath() const;

	FString RegistryBaseUrl;
	FString BearerToken;
	FString MarkerOverride;
	double LoadStartedSeconds = 0.0;
	bool bLoadTimerStarted = false;
	FAkUGCHttpRequestPtr Request;
	FString ExpectedUrl;
	EAkUGCRuntimeObservationKind ActiveKind =
		EAkUGCRuntimeObservationKind::Load;
	TArray<FPending> Queue;
	FString FailureCode;
};
