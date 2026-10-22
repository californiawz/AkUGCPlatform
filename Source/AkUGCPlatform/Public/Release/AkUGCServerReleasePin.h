#pragma once

#include "CoreMinimal.h"
#include "Network/AkUGCHttpTransport.h"

enum class EAkUGCServerReleasePinPhase : uint8
{
	Idle,
	Fetching,
	Pinned,
	Failed
};

struct AKUGCPLATFORM_API FAkUGCServerReleasePinRecord
{
	FGuid ReleaseId;
	FGuid ProjectId;
	FString ContentHash;
	FString ArtifactSha256;
	FString LibraryDirectory;
};

class AKUGCPLATFORM_API FAkUGCServerReleasePin
{
public:
	~FAkUGCServerReleasePin();

	bool Begin(
		const FString& RegistryBaseUrl,
		const FString& BearerToken,
		const FString& ReleaseId,
		const FString& IndependentlyTrustedPublicKey,
		const FString& LibraryDirectory,
		FString& OutError);

	void Poll();
	void Cancel();

	bool RequestRollback(const FString& ReleaseId, FString& OutError) const;
	void FailClosed(const FString& FailureCode, const FString& Detail);

	EAkUGCServerReleasePinPhase GetPhase() const { return Phase; }
	bool IsPinned() const { return Phase == EAkUGCServerReleasePinPhase::Pinned; }
	const FString& GetFailureCode() const { return FailureCode; }
	const FString& GetDetail() const { return Detail; }
	const FAkUGCServerReleasePinRecord& GetRecord() const { return Record; }
	FString GetJoinError(const FString& Options) const;

	static bool MakeDownloadUrl(
		const FString& RegistryBaseUrl,
		const FGuid& ReleaseId,
		FString& OutUrl,
		FString& OutError);

	static bool ClientAcceptsReplicatedPin(
		const FString& ReplicatedReleaseId,
		const FString& ReplicatedContentHash,
		const FString& LibraryDirectory,
		FString& OutError);

	bool MaterializeDocument(
		struct FAkUGCProjectDocument& OutDocument,
		FString& OutError) const;

#if WITH_DEV_AUTOMATION_TESTS
	bool BeginFromTransportForTest(
		const FString& ExpectedUrl,
		const FString& ReleaseId,
		const FString& IndependentlyTrustedPublicKey,
		const FString& LibraryDirectory,
		const FAkUGCHttpResult& Result,
		FString& OutError);
	void SealPinnedForTest(const FAkUGCServerReleasePinRecord& PinnedRecord);
#endif

private:
	bool ParseReleaseId(const FString& ReleaseId, FGuid& OutReleaseId, FString& OutError) const;
	bool StartFetch(
		const FString& RegistryBaseUrl,
		const FString& BearerToken,
		const FGuid& ReleaseId,
		const FString& IndependentlyTrustedPublicKey,
		const FString& LibraryDirectory,
		FString& OutError);
	void Finish(const FAkUGCHttpResult& Result);
	void ResetSecrets();

	EAkUGCServerReleasePinPhase Phase = EAkUGCServerReleasePinPhase::Idle;
	FAkUGCHttpRequestPtr Request;
	FGuid AttemptedReleaseId;
	FString ExpectedUrl;
	FString TrustedPublicKey;
	FString LibraryDirectory;
	FString FailureCode;
	FString Detail;
	FAkUGCServerReleasePinRecord Record;
};
