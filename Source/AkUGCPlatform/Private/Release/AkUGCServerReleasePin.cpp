#include "Release/AkUGCServerReleasePin.h"

#include "Document/AkUGCDocument.h"
#include "Kismet/GameplayStatics.h"
#include "Pack/AkUGCLogicPack.h"
#include "Pack/AkUGCWorkLibrary.h"
#include "Release/AkUGCPlayerReleaseRegistryClient.h"

namespace
{
	void SecureReset(FString& Value)
	{
		TArray<TCHAR>& Characters = Value.GetCharArray();
		if (!Characters.IsEmpty())
		{
			FMemory::Memzero(Characters.GetData(), Characters.Num() * sizeof(TCHAR));
		}
		Value.Reset();
	}
}

FAkUGCServerReleasePin::~FAkUGCServerReleasePin()
{
	Cancel();
	ResetSecrets();
}

bool FAkUGCServerReleasePin::Begin(
	const FString& RegistryBaseUrl,
	const FString& BearerToken,
	const FString& ReleaseId,
	const FString& IndependentlyTrustedPublicKey,
	const FString& InLibraryDirectory,
	FString& OutError)
{
	OutError.Reset();
	FGuid ParsedReleaseId;
	if (!ParseReleaseId(ReleaseId, ParsedReleaseId, OutError))
	{
		return false;
	}
	if (Phase == EAkUGCServerReleasePinPhase::Fetching
		|| Phase == EAkUGCServerReleasePinPhase::Pinned
		|| (Phase == EAkUGCServerReleasePinPhase::Failed
			&& AttemptedReleaseId.IsValid()
			&& AttemptedReleaseId != ParsedReleaseId))
	{
		OutError = Phase == EAkUGCServerReleasePinPhase::Failed
			? TEXT("rollback_requires_new_process")
			: TEXT("already_started");
		return false;
	}
	return StartFetch(
		RegistryBaseUrl,
		BearerToken,
		ParsedReleaseId,
		IndependentlyTrustedPublicKey,
		InLibraryDirectory,
		OutError);
}

void FAkUGCServerReleasePin::Poll()
{
	if (Phase != EAkUGCServerReleasePinPhase::Fetching
		|| !Request.IsValid()
		|| !Request->IsDone())
	{
		return;
	}
	const FAkUGCHttpRequestPtr Completed = Request;
	Request.Reset();
	Finish(Completed->TakeResult());
}

void FAkUGCServerReleasePin::Cancel()
{
	if (Request.IsValid())
	{
		Request->Cancel();
		Request.Reset();
	}
}

bool FAkUGCServerReleasePin::RequestRollback(
	const FString& ReleaseId,
	FString& OutError) const
{
	OutError = ReleaseId.IsEmpty()
		? TEXT("rollback_requires_new_process")
		: TEXT("rollback_requires_new_process");
	return false;
}

void FAkUGCServerReleasePin::FailClosed(
	const FString& InFailureCode,
	const FString& InDetail)
{
	Cancel();
	Phase = EAkUGCServerReleasePinPhase::Failed;
	FailureCode = InFailureCode.IsEmpty() ? TEXT("invalid_configuration") : InFailureCode;
	Detail = InDetail;
	Record = {};
	ResetSecrets();
}

FString FAkUGCServerReleasePin::GetJoinError(const FString& Options) const
{
	if (Phase == EAkUGCServerReleasePinPhase::Failed)
	{
		return TEXT("ReleasePinFailed");
	}
	if (Phase != EAkUGCServerReleasePinPhase::Pinned || !Record.ReleaseId.IsValid())
	{
		return TEXT("ReleaseNotPinned");
	}
	const FString ClientRelease = UGameplayStatics::ParseOption(Options, TEXT("Release"));
	FGuid ClientReleaseId;
	if (!FGuid::Parse(ClientRelease, ClientReleaseId)
		|| ClientReleaseId != Record.ReleaseId)
	{
		return TEXT("ReleaseMismatch");
	}
	return FString();
}

bool FAkUGCServerReleasePin::MakeDownloadUrl(
	const FString& RegistryBaseUrl,
	const FGuid& ReleaseId,
	FString& OutUrl,
	FString& OutError)
{
	OutUrl.Reset();
	OutError.Reset();
	FString Normalized;
	if (!FAkUGCPlayerReleaseRegistryClient::NormalizeBaseUrl(
			RegistryBaseUrl,
			Normalized,
			OutError)
		|| !ReleaseId.IsValid())
	{
		if (OutError.IsEmpty())
		{
			OutError = TEXT("Release ID 无效。");
		}
		return false;
	}
	OutUrl =
		Normalized
		+ TEXT("/v1/releases/")
		+ ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower)
		+ TEXT("/download");
	return true;
}

bool FAkUGCServerReleasePin::ClientAcceptsReplicatedPin(
	const FString& ReplicatedReleaseId,
	const FString& ReplicatedContentHash,
	const FString& InLibraryDirectory,
	FString& OutError)
{
	OutError.Reset();
	FGuid ReleaseId;
	if (!FGuid::Parse(ReplicatedReleaseId, ReleaseId)
		|| !ReleaseId.IsValid()
		|| ReplicatedContentHash.Len() != 64
		|| !ReplicatedContentHash.Equals(
			ReplicatedContentHash.ToLower(),
			ESearchCase::CaseSensitive))
	{
		OutError = TEXT("ReleaseMismatch");
		return false;
	}
	for (const TCHAR Character : ReplicatedContentHash)
	{
		if (!FChar::IsHexDigit(Character) || FChar::IsUpper(Character))
		{
			OutError = TEXT("ReleaseMismatch");
			return false;
		}
	}
	const FAkUGCLogicPackLoadResult Loaded =
		FAkUGCWorkLibrary(InLibraryDirectory).Load(ReleaseId);
	if (!Loaded.bSucceeded
		|| Loaded.Pack.Manifest.ReleaseId != ReleaseId
		|| Loaded.Pack.Manifest.ContentHash != ReplicatedContentHash)
	{
		OutError = Loaded.bSucceeded
			? TEXT("ReleaseMismatch")
			: TEXT("LocalVerificationFailed");
		return false;
	}
	return true;
}

bool FAkUGCServerReleasePin::MaterializeDocument(
	FAkUGCProjectDocument& OutDocument,
	FString& OutError) const
{
	OutError.Reset();
	if (!IsPinned())
	{
		OutError = TEXT("ReleaseNotPinned");
		return false;
	}
	const FAkUGCLogicPackLoadResult Loaded =
		FAkUGCWorkLibrary(Record.LibraryDirectory).Load(Record.ReleaseId);
	if (!Loaded.bSucceeded
		|| Loaded.Pack.Manifest.ReleaseId != Record.ReleaseId
		|| Loaded.Pack.Manifest.ContentHash != Record.ContentHash
		|| Loaded.Pack.Manifest.ProjectId != Record.ProjectId)
	{
		OutError = TEXT("LocalVerificationFailed");
		return false;
	}
	OutDocument = Loaded.Pack.Document;
	return true;
}

bool FAkUGCServerReleasePin::ParseReleaseId(
	const FString& ReleaseId,
	FGuid& OutReleaseId,
	FString& OutError) const
{
	const FString Trimmed = ReleaseId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()
		|| Trimmed.Equals(TEXT("latest"), ESearchCase::IgnoreCase)
		|| !FGuid::Parse(Trimmed, OutReleaseId)
		|| !OutReleaseId.IsValid())
	{
		OutError = TEXT("invalid_configuration");
		return false;
	}
	return true;
}

bool FAkUGCServerReleasePin::StartFetch(
	const FString& RegistryBaseUrl,
	const FString& BearerToken,
	const FGuid& ReleaseId,
	const FString& IndependentlyTrustedPublicKey,
	const FString& InLibraryDirectory,
	FString& OutError)
{
	FString NormalizedKey;
	if (InLibraryDirectory.IsEmpty()
		|| !FAkUGCPlayerReleaseRegistryClient::NormalizeTrustedPublicKey(
			IndependentlyTrustedPublicKey,
			NormalizedKey,
			OutError))
	{
		OutError = OutError.IsEmpty() ? TEXT("invalid_configuration") : TEXT("invalid_configuration");
		return false;
	}
	FString Url;
	FString UrlError;
	if (!MakeDownloadUrl(RegistryBaseUrl, ReleaseId, Url, UrlError))
	{
		OutError = TEXT("invalid_configuration");
		return false;
	}
	FString StartError;
	FAkUGCHttpRequestPtr Started =
		FAkUGCPlayerReleaseRegistryClient::StartDownload(
			RegistryBaseUrl,
			BearerToken,
			ReleaseId,
			60.0f,
			Url,
			StartError);
	if (!Started.IsValid())
	{
		OutError = TEXT("start_failed");
		Detail = StartError;
		return false;
	}
	Cancel();
	ResetSecrets();
	Request = MoveTemp(Started);
	AttemptedReleaseId = ReleaseId;
	ExpectedUrl = MoveTemp(Url);
	TrustedPublicKey = MoveTemp(NormalizedKey);
	LibraryDirectory = InLibraryDirectory;
	FailureCode.Reset();
	Detail.Reset();
	Record = {};
	Phase = EAkUGCServerReleasePinPhase::Fetching;
	return true;
}

void FAkUGCServerReleasePin::Finish(const FAkUGCHttpResult& Result)
{
	FAkUGCWorkEntry Entry;
	FString ArtifactSha256;
	FString ImportFailure;
	FString ImportError;
	const bool bImported = FAkUGCPlayerReleaseRegistryClient::ImportDownloaded(
		Result,
		ExpectedUrl,
		AttemptedReleaseId,
		TrustedPublicKey,
		LibraryDirectory,
		Entry,
		ArtifactSha256,
		ImportFailure,
		ImportError);
	ResetSecrets();
	if (!bImported
		|| Entry.ReleaseId != AttemptedReleaseId
		|| Entry.ContentHash.Len() != 64)
	{
		Phase = EAkUGCServerReleasePinPhase::Failed;
		FailureCode = ImportFailure.IsEmpty() ? TEXT("local_verification") : ImportFailure;
		Detail = ImportError;
		Record = {};
		return;
	}
	const FAkUGCLogicPackLoadResult Loaded =
		FAkUGCWorkLibrary(LibraryDirectory).Load(AttemptedReleaseId);
	if (!Loaded.bSucceeded
		|| Loaded.Pack.Manifest.ReleaseId != AttemptedReleaseId
		|| Loaded.Pack.Manifest.ContentHash != Entry.ContentHash)
	{
		Phase = EAkUGCServerReleasePinPhase::Failed;
		FailureCode = TEXT("local_verification");
		Detail = Loaded.ErrorMessage;
		Record = {};
		return;
	}
	Record.ReleaseId = AttemptedReleaseId;
	Record.ProjectId = Loaded.Pack.Manifest.ProjectId;
	Record.ContentHash = Entry.ContentHash;
	Record.ArtifactSha256 = ArtifactSha256;
	Record.LibraryDirectory = LibraryDirectory;
	FailureCode.Reset();
	Detail.Reset();
	Phase = EAkUGCServerReleasePinPhase::Pinned;
}

void FAkUGCServerReleasePin::ResetSecrets()
{
	SecureReset(TrustedPublicKey);
}

#if WITH_DEV_AUTOMATION_TESTS
bool FAkUGCServerReleasePin::BeginFromTransportForTest(
	const FString& InExpectedUrl,
	const FString& ReleaseId,
	const FString& IndependentlyTrustedPublicKey,
	const FString& InLibraryDirectory,
	const FAkUGCHttpResult& Result,
	FString& OutError)
{
	FGuid ParsedReleaseId;
	FString NormalizedKey;
	if (!ParseReleaseId(ReleaseId, ParsedReleaseId, OutError)
		|| InLibraryDirectory.IsEmpty()
		|| InExpectedUrl.IsEmpty()
		|| !FAkUGCPlayerReleaseRegistryClient::NormalizeTrustedPublicKey(
			IndependentlyTrustedPublicKey,
			NormalizedKey,
			OutError))
	{
		if (OutError.IsEmpty())
		{
			OutError = TEXT("invalid_configuration");
		}
		return false;
	}
	if (Phase == EAkUGCServerReleasePinPhase::Pinned
		|| (Phase == EAkUGCServerReleasePinPhase::Failed
			&& AttemptedReleaseId.IsValid()
			&& AttemptedReleaseId != ParsedReleaseId))
	{
		OutError = Phase == EAkUGCServerReleasePinPhase::Failed
			? TEXT("rollback_requires_new_process")
			: TEXT("already_started");
		return false;
	}
	Cancel();
	AttemptedReleaseId = ParsedReleaseId;
	ExpectedUrl = InExpectedUrl;
	TrustedPublicKey = MoveTemp(NormalizedKey);
	LibraryDirectory = InLibraryDirectory;
	Phase = EAkUGCServerReleasePinPhase::Fetching;
	Finish(Result);
	OutError = FailureCode;
	return IsPinned();
}

void FAkUGCServerReleasePin::SealPinnedForTest(
	const FAkUGCServerReleasePinRecord& PinnedRecord)
{
	Cancel();
	ResetSecrets();
	Record = PinnedRecord;
	AttemptedReleaseId = PinnedRecord.ReleaseId;
	LibraryDirectory = PinnedRecord.LibraryDirectory;
	FailureCode.Reset();
	Detail.Reset();
	Phase = EAkUGCServerReleasePinPhase::Pinned;
}
#endif
