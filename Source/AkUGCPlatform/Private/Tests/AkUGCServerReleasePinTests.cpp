#include "Misc/AutomationTest.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/AkUGCGameMode.h"
#include "Game/AkUGCGameState.h"
#include "Pack/AkUGCLogicPackBuilder.h"
#include "Pack/AkUGCLogicPackCodec.h"
#include "Pack/AkUGCLogicPackHasher.h"
#include "Pack/AkUGCLogicPackSignature.h"
#include "Pack/AkUGCWorkLibrary.h"
#include "Prefab/AkUGCOfficialPrefabCatalog.h"
#include "Prefab/AkUGCPrefabRegistry.h"
#include "Release/AkUGCServerReleasePin.h"
#include "Template/AkUGCTowerDefenseTemplate.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AkUGCServerReleasePinTest
{
	struct FFixture
	{
		FAkUGCLogicPack Pack;
		FAkUGCLogicPackKeyPair KeyPair;
		TArray<uint8> Artifact;
		FString Url;
	};

	struct FScopedDirectory
	{
		FString Path;
		explicit FScopedDirectory(const TCHAR* Prefix)
		{
			Path = FPaths::CreateTempFilename(
				*FPaths::ProjectSavedDir(),
				Prefix,
				TEXT(""));
			IFileManager::Get().MakeDirectory(*Path, true);
		}
		~FScopedDirectory()
		{
			if (!Path.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*Path, false, true);
			}
		}
	};

	bool BuildFixture(FFixture& Out, FString& OutError)
	{
		FAkUGCPrefabRegistry Registry;
		FAkUGCProjectDocument Document;
		if (!FAkUGCOfficialPrefabCatalog::RegisterTowerDefense(Registry, &OutError)
			|| !FAkUGCTowerDefenseTemplate::CreateDefaultDocument(Registry, Document, &OutError))
		{
			return false;
		}
		Document.Manifest.DisplayName = TEXT("Server pin fixture");
		const FAkUGCLogicPackBuildResult Build = FAkUGCLogicPackBuilder::Build(Document);
		if (!Build.bSucceeded)
		{
			OutError = Build.ErrorMessage;
			return false;
		}
		Out.Pack = Build.Pack;
		if (!FAkUGCLogicPackSigner::GenerateKeyPair(Out.KeyPair, &OutError)
			|| !FAkUGCLogicPackSigner::Sign(
				Out.Pack.Manifest,
				Out.KeyPair.PrivateKey,
				Out.Pack.Signature,
				&OutError))
		{
			return false;
		}
		FString Json;
		if (!FAkUGCLogicPackCodec::Serialize(Out.Pack, Json, &OutError))
		{
			return false;
		}
		FTCHARToUTF8 Bytes(*Json, Json.Len());
		Out.Artifact.Append(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
		Out.Url =
			TEXT("http://127.0.0.1:8088/v1/releases/")
			+ Out.Pack.Manifest.ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower)
			+ TEXT("/download");
		return true;
	}

	FAkUGCHttpResult SuccessResult(const FFixture& Fixture)
	{
		FAkUGCHttpResult Value;
		Value.StatusCode = 200;
		Value.EffectiveUrl = Fixture.Url;
		Value.Body = Fixture.Artifact;
		Value.Headers = {
			{TEXT("Content-Type"), TEXT("application/vnd.akugc+json")},
			{TEXT("Content-Length"), FString::FromInt(Fixture.Artifact.Num())},
			{
				TEXT("ETag"),
				FString::Printf(
					TEXT("\"sha256:%s\""),
					*FAkUGCLogicPackHasher::Sha256Hex(Fixture.Artifact))
			},
			{TEXT("X-AkUGC-Content-Hash"), Fixture.Pack.Manifest.ContentHash}
		};
		return Value;
	}

	UWorld* CreateTestWorld()
	{
		UWorld* World = NewObject<UWorld>(GetTransientPackage(), NAME_None, RF_Transient);
		World->WorldType = EWorldType::Game;
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(World->WorldType);
		WorldContext.SetCurrentWorld(World);
		World->InitializeNewWorld(UWorld::InitializationValues()
			.InitializeScenes(false)
			.AllowAudioPlayback(false)
			.RequiresHitProxies(false)
			.CreatePhysicsScene(false)
			.CreateNavigation(false)
			.CreateAISystem(false)
			.ShouldSimulatePhysics(false)
			.EnableTraceCollision(false)
			.SetTransactional(false));
		return World;
	}

	void DestroyTestWorld(UWorld* World)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAkUGCServerReleasePinRulesTest,
	"AkUGC.Runtime.ServerReleasePin.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCServerReleasePinRulesTest::RunTest(const FString& Parameters)
{
	FString Url;
	FString Error;
	const FGuid ReleaseId(0x11111111, 0x22222222, 0x33333333, 0x44444444);
	TestTrue(
		TEXT("Explicit release download URL is stable"),
		FAkUGCServerReleasePin::MakeDownloadUrl(
			TEXT("http://127.0.0.1:8088/"),
			ReleaseId,
			Url,
			Error));
	TestEqual(
		TEXT("Pin downloads one release and never a work page"),
		Url,
		TEXT("http://127.0.0.1:8088/v1/releases/")
			+ ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower)
			+ TEXT("/download"));
	TestFalse(TEXT("Work page is not a pin URL"), Url.Contains(TEXT("/works/")));

	FAkUGCServerReleasePin Pin;
	TestFalse(
		TEXT("latest is not a valid pin"),
		Pin.Begin(
			TEXT("http://127.0.0.1:8088"),
			TEXT("token-token-token"),
			TEXT("latest"),
			TEXT("aa"),
			TEXT("library"),
			Error));
	TestEqual(TEXT("latest rejection code"), Error, FString(TEXT("invalid_configuration")));
	TestEqual(
		TEXT("Unpinned server rejects join"),
		Pin.GetJoinError(TEXT("?Release=11111111-2222-3333-4444-555555555555")),
		FString(TEXT("ReleaseNotPinned")));
	Pin.FailClosed(TEXT("not_available"), TEXT("missing"));
	TestEqual(
		TEXT("Failed pin rejects join"),
		Pin.GetJoinError(TEXT("?Release=11111111-2222-3333-4444-555555555555")),
		FString(TEXT("ReleasePinFailed")));
	TestFalse(
		TEXT("Rollback cannot switch a process"),
		Pin.RequestRollback(TEXT("11111111-2222-3333-4444-555555555555"), Error));
	TestEqual(
		TEXT("Rollback code"),
		Error,
		FString(TEXT("rollback_requires_new_process")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAkUGCServerReleasePinImportTest,
	"AkUGC.Runtime.ServerReleasePin.ImportAndLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAkUGCServerReleasePinImportTest::RunTest(const FString& Parameters)
{
	if (!GEngine)
	{
		AddError(TEXT("Engine is not available."));
		return false;
	}
	FString Error;
	AkUGCServerReleasePinTest::FFixture Fixture;
	TestTrue(*Error, AkUGCServerReleasePinTest::BuildFixture(Fixture, Error));
	AkUGCServerReleasePinTest::FScopedDirectory Library(TEXT("AkUGCServerPin"));
	const FString ReleaseText =
		Fixture.Pack.Manifest.ReleaseId.ToString(EGuidFormats::DigitsWithHyphensLower);

	FAkUGCServerReleasePin Unavailable;
	FAkUGCHttpResult Missing = AkUGCServerReleasePinTest::SuccessResult(Fixture);
	Missing.StatusCode = 404;
	Missing.Body.Reset();
	TestFalse(
		TEXT("Unpublished or revoked release does not pin"),
		Unavailable.BeginFromTransportForTest(
			Fixture.Url,
			ReleaseText,
			Fixture.KeyPair.PublicKey,
			Library.Path,
			Missing,
			Error));
	TestEqual(TEXT("Unavailable code"), Error, FString(TEXT("not_available")));
	TestFalse(
		TEXT("Unavailable pin leaves no library record"),
		IFileManager::Get().FileExists(
			*FAkUGCWorkLibrary(Library.Path).EntryPath(Fixture.Pack.Manifest.ReleaseId)));

	FAkUGCHttpResult Tampered = AkUGCServerReleasePinTest::SuccessResult(Fixture);
	Tampered.Body[Tampered.Body.Num() / 2] ^= 0x01;
	Tampered.Headers[2].Value = FString::Printf(
		TEXT("\"sha256:%s\""),
		*FAkUGCLogicPackHasher::Sha256Hex(Tampered.Body));
	FAkUGCServerReleasePin Rejected;
	TestFalse(
		TEXT("Tampered bytes fail local verification"),
		Rejected.BeginFromTransportForTest(
			Fixture.Url,
			ReleaseText,
			Fixture.KeyPair.PublicKey,
			Library.Path,
			Tampered,
			Error));
	TestEqual(TEXT("Tamper code"), Error, FString(TEXT("local_verification")));

	FAkUGCServerReleasePin Pin;
	TestTrue(
		TEXT("Exact published bytes pin after local verification"),
		Pin.BeginFromTransportForTest(
			Fixture.Url,
			ReleaseText,
			Fixture.KeyPair.PublicKey,
			Library.Path,
			AkUGCServerReleasePinTest::SuccessResult(Fixture),
			Error));
	TestEqual(
		TEXT("Pinned release"),
		Pin.GetRecord().ReleaseId,
		Fixture.Pack.Manifest.ReleaseId);
	TestEqual(
		TEXT("Pinned content hash"),
		Pin.GetRecord().ContentHash,
		Fixture.Pack.Manifest.ContentHash);
	TestFalse(
		TEXT("Pinned process rejects another release"),
		Pin.Begin(
			TEXT("http://127.0.0.1:8088"),
			TEXT("token-token-token"),
			TEXT("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"),
			Fixture.KeyPair.PublicKey,
			Library.Path,
			Error));
	TestEqual(TEXT("In-process switch code"), Error, FString(TEXT("already_started")));
	TestFalse(
		TEXT("Pinned process rejects rollback"),
		Pin.RequestRollback(TEXT("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"), Error));
	TestEqual(
		TEXT("Pinned rollback code"),
		Error,
		FString(TEXT("rollback_requires_new_process")));

	TestFalse(
		TEXT("Client without the local work rejects the replicated pin"),
		FAkUGCServerReleasePin::ClientAcceptsReplicatedPin(
			ReleaseText,
			Fixture.Pack.Manifest.ContentHash,
			Library.Path + TEXT("-missing"),
			Error));
	TestEqual(TEXT("Missing local code"), Error, FString(TEXT("LocalVerificationFailed")));
	TestTrue(
		TEXT("Client accepts only its locally verified copy"),
		FAkUGCServerReleasePin::ClientAcceptsReplicatedPin(
			ReleaseText,
			Fixture.Pack.Manifest.ContentHash,
			Library.Path,
			Error));
	TestFalse(
		TEXT("Client rejects a server hash that does not match local verification"),
		FAkUGCServerReleasePin::ClientAcceptsReplicatedPin(
			ReleaseText,
			FString::ChrN(64, TEXT('a')),
			Library.Path,
			Error));
	TestEqual(TEXT("Hash mismatch code"), Error, FString(TEXT("ReleaseMismatch")));

	UWorld* World = AkUGCServerReleasePinTest::CreateTestWorld();
	AAkUGCGameMode* GameMode = World->SpawnActor<AAkUGCGameMode>();
	AAkUGCGameState* GameState = World->SpawnActor<AAkUGCGameState>();
	TestNotNull(TEXT("GameMode"), GameMode);
	TestNotNull(TEXT("GameState"), GameState);
	if (!GameMode || !GameState)
	{
		AkUGCServerReleasePinTest::DestroyTestWorld(World);
		return false;
	}
	World->SetGameState(GameState);
	GameMode->AdoptPinnedServerReleaseForTest(
		Fixture.Pack.Manifest.ReleaseId,
		Fixture.Pack.Manifest.ProjectId,
		Fixture.Pack.Manifest.ContentHash,
		Pin.GetRecord().ArtifactSha256,
		Library.Path);
	TestEqual(
		TEXT("Missing client release is rejected"),
		GameMode->GetServerReleaseJoinError(TEXT("")),
		FString(TEXT("ReleaseMismatch")));
	TestEqual(
		TEXT("Different client release is rejected"),
		GameMode->GetServerReleaseJoinError(TEXT("?Release=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee")),
		FString(TEXT("ReleaseMismatch")));
	TestTrue(
		TEXT("Matching client release may join"),
		GameMode->GetServerReleaseJoinError(TEXT("?Release=") + ReleaseText).IsEmpty());
	TestTrue(*Error, GameMode->ActivatePinnedServerRelease(&Error));
	TestTrue(TEXT("Pinned release starts the authority session"), GameMode->HasAuthoritySession());
	TestEqual(
		TEXT("GameState replicates the pinned release"),
		GameState->GetPinnedServerReleaseId(),
		ReleaseText);
	TestEqual(
		TEXT("GameState replicates the pinned content hash"),
		GameState->GetPinnedServerContentHash(),
		Fixture.Pack.Manifest.ContentHash);
	TestFalse(
		TEXT("A pinned session cannot be replaced"),
		GameMode->ActivatePinnedServerRelease(&Error));

	AkUGCServerReleasePinTest::DestroyTestWorld(World);
	return true;
}

#endif
