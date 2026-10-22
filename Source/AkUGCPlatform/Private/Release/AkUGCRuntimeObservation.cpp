#include "Release/AkUGCRuntimeObservation.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Release/AkUGCPlayerReleaseRegistryClient.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	void SecureResetObservationToken(FString& Value)
	{
		TArray<TCHAR>& Characters = Value.GetCharArray();
		if (!Characters.IsEmpty())
		{
			FMemory::Memzero(Characters.GetData(), Characters.Num() * sizeof(TCHAR));
		}
		Value.Reset();
	}

	FString KindName(EAkUGCRuntimeObservationKind Kind)
	{
		switch (Kind)
		{
		case EAkUGCRuntimeObservationKind::Load:
			return TEXT("load");
		case EAkUGCRuntimeObservationKind::Crash:
			return TEXT("crash");
		case EAkUGCRuntimeObservationKind::SessionCompleted:
			return TEXT("session_completed");
		default:
			return FString();
		}
	}
}

FAkUGCRuntimeObservation::~FAkUGCRuntimeObservation()
{
	if (Request.IsValid())
	{
		Request->Cancel();
		Request.Reset();
	}
	ResetToken();
}

void FAkUGCRuntimeObservation::Configure(
	const FString& InRegistryBaseUrl,
	const FString& InBearerToken)
{
	FString Normalized;
	FString Error;
	if (!FAkUGCPlayerReleaseRegistryClient::NormalizeBaseUrl(
			InRegistryBaseUrl,
			Normalized,
			Error)
		|| !FAkUGCPlayerReleaseRegistryClient::ValidateBearerToken(
			InBearerToken,
			Error))
	{
		FailureCode = TEXT("invalid_configuration");
		return;
	}
	RegistryBaseUrl = MoveTemp(Normalized);
	ResetToken();
	BearerToken = InBearerToken;
	TryReportPendingCrash();
}

void FAkUGCRuntimeObservation::NoteLoadStarted()
{
	LoadStartedSeconds = FPlatformTime::Seconds();
	bLoadTimerStarted = true;
}

bool FAkUGCRuntimeObservation::ReportLoad(const FGuid& ReleaseId)
{
	const double Elapsed = bLoadTimerStarted
		? FPlatformTime::Seconds() - LoadStartedSeconds
		: 0.0;
	bLoadTimerStarted = false;
	int32 DurationMs = 0;
	if (Elapsed > 0.0)
	{
		const double Milliseconds = Elapsed * 1000.0;
		DurationMs = Milliseconds >= 3600000.0
			? 3600000
			: static_cast<int32>(Milliseconds);
	}
	FString Body;
	FString Key;
	FString Error;
	if (!BuildBody(
			EAkUGCRuntimeObservationKind::Load,
			ReleaseId,
			DurationMs,
			Body,
			Key,
			Error))
	{
		FailureCode = TEXT("invalid_configuration");
		return false;
	}
	return Enqueue(EAkUGCRuntimeObservationKind::Load, ReleaseId, DurationMs, Key);
}

bool FAkUGCRuntimeObservation::OpenSession(const FGuid& ReleaseId)
{
	if (!ReleaseId.IsValid() || RegistryBaseUrl.IsEmpty())
	{
		FailureCode = TEXT("invalid_configuration");
		return false;
	}
	if (!WriteOpenMarker(ReleaseId))
	{
		FailureCode = TEXT("marker_failed");
		return false;
	}
	return true;
}

bool FAkUGCRuntimeObservation::ReportSessionCompleted(const FGuid& ReleaseId)
{
	FString Body;
	FString Key;
	FString Error;
	if (!BuildBody(
			EAkUGCRuntimeObservationKind::SessionCompleted,
			ReleaseId,
			0,
			Body,
			Key,
			Error))
	{
		FailureCode = TEXT("invalid_configuration");
		return false;
	}
	return Enqueue(
		EAkUGCRuntimeObservationKind::SessionCompleted,
		ReleaseId,
		0,
		Key);
}

void FAkUGCRuntimeObservation::Poll()
{
	if (!Request.IsValid() || !Request->IsDone())
	{
		return;
	}
	const FAkUGCHttpRequestPtr Completed = Request;
	Request.Reset();
	Finish(Completed->TakeResult());
	StartNext();
}

FString FAkUGCRuntimeObservation::MarkerPath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UGC/observation-open.json"));
}

bool FAkUGCRuntimeObservation::BuildBody(
	EAkUGCRuntimeObservationKind Kind,
	const FGuid& ReleaseId,
	int32 DurationMs,
	FString& OutBody,
	FString& OutIdempotencyKey,
	FString& OutError)
{
	OutBody.Reset();
	OutIdempotencyKey.Reset();
	OutError.Reset();
	if (!ReleaseId.IsValid() || DurationMs < 0 || DurationMs > 3600000)
	{
		OutError = TEXT("observation identity is invalid");
		return false;
	}
	const FString Canonical =
		ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower);
	const FString Digits = ReleaseId.ToString(EGuidFormats::Digits);
	switch (Kind)
	{
	case EAkUGCRuntimeObservationKind::Load:
		OutBody = FString::Printf(
			TEXT("{\"kind\":\"load\",\"releaseId\":\"%s\",\"durationMs\":%d}"),
			*Canonical,
			DurationMs);
		OutIdempotencyKey = TEXT("akugc-load-") + Digits;
		return true;
	case EAkUGCRuntimeObservationKind::Crash:
		OutBody = FString::Printf(
			TEXT("{\"kind\":\"crash\",\"releaseId\":\"%s\"}"),
			*Canonical);
		OutIdempotencyKey = TEXT("akugc-crash-") + Digits;
		return true;
	case EAkUGCRuntimeObservationKind::SessionCompleted:
		OutBody = FString::Printf(
			TEXT("{\"kind\":\"session_completed\",\"releaseId\":\"%s\"}"),
			*Canonical);
		OutIdempotencyKey = TEXT("akugc-session-") + Digits;
		return true;
	default:
		OutError = TEXT("observation kind is invalid");
		return false;
	}
}

bool FAkUGCRuntimeObservation::ParseResponse(
	const FAkUGCHttpResult& Transport,
	const FString& ExpectedUrl,
	bool& bOutCreated,
	FString& OutError)
{
	bOutCreated = false;
	OutError.Reset();
	if (Transport.StatusCode != 200 && Transport.StatusCode != 201)
	{
		OutError = FString::Printf(
			TEXT("observation rejected (%d)"),
			Transport.StatusCode);
		return false;
	}
	if (Transport.EffectiveUrl != ExpectedUrl || Transport.Body.IsEmpty())
	{
		OutError = TEXT("observation response did not match the request");
		return false;
	}
	FString Json;
	FFileHelper::BufferToString(Json, Transport.Body.GetData(), Transport.Body.Num());
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root)
		|| !Root.IsValid()
		|| Root->Values.Num() != 1
		|| !Root->TryGetBoolField(TEXT("created"), bOutCreated))
	{
		OutError = TEXT("observation response is invalid");
		return false;
	}
	return true;
}

bool FAkUGCRuntimeObservation::Enqueue(
	EAkUGCRuntimeObservationKind Kind,
	const FGuid& ReleaseId,
	int32 DurationMs,
	const FString& IdempotencyKey)
{
	if (RegistryBaseUrl.IsEmpty() || BearerToken.IsEmpty())
	{
		FailureCode = TEXT("invalid_configuration");
		return false;
	}
	for (const FPending& Pending : Queue)
	{
		if (Pending.IdempotencyKey == IdempotencyKey)
		{
			return true;
		}
	}
	FPending Pending;
	Pending.Kind = Kind;
	Pending.ReleaseId = ReleaseId;
	Pending.DurationMs = DurationMs;
	Pending.IdempotencyKey = IdempotencyKey;
	Queue.Add(MoveTemp(Pending));
	StartNext();
	return true;
}

void FAkUGCRuntimeObservation::StartNext()
{
	if (Request.IsValid() || Queue.IsEmpty())
	{
		return;
	}
	const FPending Pending = Queue[0];
	Queue.RemoveAt(0);
	FString Body;
	FString IgnoredKey;
	FString Error;
	if (!BuildBody(
			Pending.Kind,
			Pending.ReleaseId,
			Pending.DurationMs,
			Body,
			IgnoredKey,
			Error))
	{
		FailureCode = TEXT("invalid_configuration");
		StartNext();
		return;
	}
	FString UrlError;
	FString Normalized;
	if (!FAkUGCPlayerReleaseRegistryClient::NormalizeBaseUrl(
			RegistryBaseUrl,
			Normalized,
			UrlError))
	{
		FailureCode = TEXT("invalid_configuration");
		return;
	}
	ExpectedUrl = Normalized + TEXT("/v1/observations");
	FTCHARToUTF8 Bytes(*Body);
	FAkUGCHttpRequestSpec Spec;
	Spec.Method = EAkUGCHttpMethod::Post;
	Spec.Url = ExpectedUrl;
	Spec.BearerToken = BearerToken;
	Spec.ContentType = TEXT("application/json");
	Spec.IdempotencyKey = Pending.IdempotencyKey;
	Spec.Body.Append(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
	Spec.TimeoutSeconds = 15.0f;
	Spec.MaxResponseBytes = 4096;
	Spec.MaxResponseHeaderBytes = 64 * 1024;
	Spec.bAllowLoopbackHttpWithBearer = true;
	Spec.bAcceptCompressedResponse = false;
	Request = FAkUGCHttpTransport::Start(MoveTemp(Spec));
	ActiveKind = Pending.Kind;
	if (!Request.IsValid())
	{
		FailureCode = TEXT("start_failed");
		ExpectedUrl.Reset();
	}
}

void FAkUGCRuntimeObservation::Finish(const FAkUGCHttpResult& Result)
{
	bool bCreated = false;
	FString Error;
	if (!ParseResponse(Result, ExpectedUrl, bCreated, Error))
	{
		FailureCode = TEXT("rejected");
		UE_LOG(LogTemp, Warning, TEXT("[AkUGCObservation] Rejected Detail=%s"), *Error);
		return;
	}
	FailureCode.Reset();
	if (ActiveKind == EAkUGCRuntimeObservationKind::SessionCompleted
		|| ActiveKind == EAkUGCRuntimeObservationKind::Crash)
	{
		DeleteOpenMarker();
	}
	UE_LOG(
		LogTemp,
		Display,
		TEXT("[AkUGCObservation] Accepted Created=%d"),
		bCreated ? 1 : 0);
}

bool FAkUGCRuntimeObservation::WriteOpenMarker(const FGuid& ReleaseId)
{
	FGuid ExistingRelease;
	FString ExistingKey;
	FString ExistingBase;
	if (ReadOpenMarker(ExistingRelease, ExistingKey, ExistingBase)
		&& ExistingRelease == ReleaseId)
	{
		return true;
	}
	const FString CrashKey =
		TEXT("akugc-crash-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Body = FString::Printf(
		TEXT("{\"version\":1,\"releaseId\":\"%s\",\"crashKey\":\"%s\",\"registryBase\":\"%s\"}"),
		*ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower),
		*CrashKey,
		*RegistryBaseUrl);
	return FFileHelper::SaveStringToFile(Body, *ActiveMarkerPath());
}

bool FAkUGCRuntimeObservation::ReadOpenMarker(
	FGuid& OutReleaseId,
	FString& OutCrashKey,
	FString& OutRegistryBase) const
{
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *ActiveMarkerPath()))
	{
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root)
		|| !Root.IsValid()
		|| Root->Values.Num() != 4)
	{
		return false;
	}
	double Version = 0.0;
	FString ReleaseText;
	if (!Root->TryGetNumberField(TEXT("version"), Version)
		|| Version != 1.0
		|| !Root->TryGetStringField(TEXT("releaseId"), ReleaseText)
		|| !FGuid::Parse(ReleaseText, OutReleaseId)
		|| !OutReleaseId.IsValid()
		|| !Root->TryGetStringField(TEXT("crashKey"), OutCrashKey)
		|| !OutCrashKey.StartsWith(TEXT("akugc-crash-"))
		|| !Root->TryGetStringField(TEXT("registryBase"), OutRegistryBase))
	{
		return false;
	}
	return true;
}

void FAkUGCRuntimeObservation::DeleteOpenMarker() const
{
	IFileManager::Get().Delete(*ActiveMarkerPath(), false, true);
}

void FAkUGCRuntimeObservation::TryReportPendingCrash()
{
	FGuid ReleaseId;
	FString CrashKey;
	FString MarkerBase;
	if (!ReadOpenMarker(ReleaseId, CrashKey, MarkerBase)
		|| MarkerBase != RegistryBaseUrl)
	{
		return;
	}
	FString Body;
	FString GeneratedKey;
	FString Error;
	if (!BuildBody(
			EAkUGCRuntimeObservationKind::Crash,
			ReleaseId,
			0,
			Body,
			GeneratedKey,
			Error))
	{
		return;
	}
	Enqueue(EAkUGCRuntimeObservationKind::Crash, ReleaseId, 0, CrashKey);
}

void FAkUGCRuntimeObservation::ResetToken()
{
	SecureResetObservationToken(BearerToken);
}

FString FAkUGCRuntimeObservation::ActiveMarkerPath() const
{
	return MarkerOverride.IsEmpty() ? MarkerPath() : MarkerOverride;
}

#if WITH_DEV_AUTOMATION_TESTS
void FAkUGCRuntimeObservation::SetMarkerPathForTest(const FString& Path)
{
	MarkerOverride = Path;
}

bool FAkUGCRuntimeObservation::WriteOpenMarkerForTest(
	const FGuid& ReleaseId,
	const FString& InRegistryBaseUrl)
{
	RegistryBaseUrl = InRegistryBaseUrl;
	return WriteOpenMarker(ReleaseId);
}

bool FAkUGCRuntimeObservation::HasOpenMarkerForTest() const
{
	return IFileManager::Get().FileExists(*ActiveMarkerPath());
}
#endif
