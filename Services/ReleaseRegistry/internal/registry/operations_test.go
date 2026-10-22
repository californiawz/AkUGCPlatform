package registry

import (
	"context"
	"errors"
	"testing"
	"time"
)

func TestOperationSummaryMath(t *testing.T) {
	summary := summarizeOperations(
		[]string{"creator-a", "creator-a", "creator-b"},
		[]releaseObservationInput{
			{Status: StatusPublished, BuildStatus: BuildStatusSucceeded},
			{Status: StatusRevoked, BuildStatus: BuildStatusSucceeded},
			{Status: StatusRejected, BuildStatus: BuildStatusSucceeded},
			{Status: StatusSubmitted, BuildStatus: BuildStatusFailed, BuildError: BuildErrorValidationRejected},
			{Status: StatusSubmitted, BuildStatus: BuildStatusFailed, BuildError: BuildErrorValidatorUnavailable},
			{Status: StatusApproved, BuildStatus: BuildStatusSucceeded},
		},
		[]observationRecord{
			{Kind: ObservationLoad, DurationMs: intPointer(10)},
			{Kind: ObservationLoad, DurationMs: intPointer(30)},
			{Kind: ObservationLoad, DurationMs: intPointer(50)},
			{Kind: ObservationCrash},
			{Kind: ObservationSessionCompleted},
			{Kind: ObservationSessionCompleted},
		},
	)
	if summary.ProjectCount != 3 || summary.CreatorSubjectCount != 2 || summary.ReleaseCount != 6 {
		t.Fatalf("inventory mismatch: %+v", summary)
	}
	if summary.PublishSuccessCount != 2 || summary.PublishFailureCount != 2 || summary.PublishInFlightCount != 2 {
		t.Fatalf("publish classification mismatch: %+v", summary)
	}
	if summary.PublishSuccessBasisPoints == nil || *summary.PublishSuccessBasisPoints != 5000 {
		t.Fatalf("publish rate = %v", summary.PublishSuccessBasisPoints)
	}
	if summary.LoadSampleCount != 3 ||
		summary.LoadLatencyP50Ms == nil || *summary.LoadLatencyP50Ms != 30 ||
		summary.LoadLatencyP95Ms == nil || *summary.LoadLatencyP95Ms != 50 ||
		summary.LoadLatencyMaxMs == nil || *summary.LoadLatencyMaxMs != 50 {
		t.Fatalf("load latency mismatch: %+v", summary)
	}
	if summary.CrashCount != 1 || summary.SessionCompletedCount != 2 ||
		summary.CrashBasisPoints == nil || *summary.CrashBasisPoints != 3333 {
		t.Fatalf("crash rate mismatch: %+v", summary)
	}
}

func TestOperationSummaryOmitsRatesWithoutTerminalEvidence(t *testing.T) {
	summary := summarizeOperations(nil, nil, nil)
	if summary.PublishSuccessBasisPoints != nil || summary.CrashBasisPoints != nil ||
		summary.LoadLatencyP50Ms != nil {
		t.Fatalf("empty summary invented rates: %+v", summary)
	}
}

func TestRuntimeObservationsAreIdempotentAndHiddenUntilDistributable(t *testing.T) {
	artifact, _, publicKey := signedArtifact(t, "18111111-2222-3333-4444-555555555555")
	rejectedArtifact, _, _ := signedArtifact(t, "18111111-2222-3333-4444-555555555556")
	store := NewMemoryStore()
	artifacts := NewMemoryArtifactStore()
	service := NewService(store, artifacts, func() time.Time {
		return time.Date(2026, 10, 16, 1, 0, 0, 0, time.UTC)
	})
	creator := Principal{
		Subject:       "creator-a",
		Roles:         []Role{RoleCreator, RolePublisher},
		PublisherKeys: []string{publicKey},
	}
	reviewer := Principal{Subject: "reviewer", Roles: []Role{RoleReviewer}}
	player := Principal{Subject: "player-b", Roles: []Role{RolePlayer}}
	operator := Principal{Subject: "operator-a", Roles: []Role{RoleOperator}}
	outsider := Principal{Subject: "project-outsider", Roles: []Role{RolePlayer}}
	project := createServiceTestProject(t, service, creator)

	if _, err := service.OperationSummary(context.Background(), player); !errors.Is(err, ErrForbidden) {
		t.Fatalf("player summary error = %v", err)
	}
	rejectedRelease, _, _, err := service.Submit(
		context.Background(),
		creator,
		"observe-rejected-18111111",
		rejectedArtifact,
	)
	if err != nil {
		t.Fatal(err)
	}
	worker := NewBuildWorker(store, artifacts, packVerifierFunc(func(
		context.Context,
		[]byte,
		string,
	) (PackMetadata, error) {
		return PackMetadata{}, ErrInvalidInput
	}), "rejecting-worker")
	if worked, err := worker.RunOnce(context.Background()); err != nil || !worked {
		t.Fatalf("rejecting worker: worked=%v err=%v", worked, err)
	}
	summary, err := service.OperationSummary(context.Background(), operator)
	if err != nil || summary.PublishFailureCount != 1 || summary.PublishInFlightCount != 0 ||
		summary.PublishSuccessBasisPoints == nil || *summary.PublishSuccessBasisPoints != 0 {
		t.Fatalf("terminal validation summary = %+v err=%v", summary, err)
	}

	release, _, created, err := service.Submit(
		context.Background(),
		creator,
		"observe-submit-18111111",
		artifact,
	)
	if err != nil || !created {
		t.Fatal(err)
	}
	duration := 25
	if _, err := service.RecordObservation(
		context.Background(),
		player,
		"observation-load-18111111",
		ObservationLoad,
		release.ReleaseID,
		&duration,
	); !errors.Is(err, ErrNotFound) {
		t.Fatalf("unpublished observation error = %v", err)
	}

	runMemoryBuild(t, store, artifacts, acceptingVerifier{})
	if _, _, err := service.Review(
		context.Background(),
		reviewer,
		release.ReleaseID,
		StatusApproved,
		"approved",
	); err != nil {
		t.Fatal(err)
	}
	if _, _, err := service.Publish(context.Background(), creator, release.ReleaseID); err != nil {
		t.Fatal(err)
	}
	if _, _, err := service.SetProjectVisibility(
		context.Background(),
		creator,
		project.ProjectID,
		ProjectVisibilityPublic,
	); err != nil {
		t.Fatal(err)
	}
	createdObservation, err := service.RecordObservation(
		context.Background(),
		player,
		"observation-load-18111111",
		ObservationLoad,
		release.ReleaseID,
		&duration,
	)
	if err != nil || !createdObservation {
		t.Fatalf("load observation: created=%v err=%v", createdObservation, err)
	}
	replayed, err := service.RecordObservation(
		context.Background(),
		player,
		"observation-load-18111111",
		ObservationLoad,
		release.ReleaseID,
		&duration,
	)
	if err != nil || replayed {
		t.Fatalf("observation retry: created=%v err=%v", replayed, err)
	}
	otherDuration := duration + 1
	if _, err := service.RecordObservation(
		context.Background(),
		player,
		"observation-load-18111111",
		ObservationLoad,
		release.ReleaseID,
		&otherDuration,
	); !errors.Is(err, ErrConflict) {
		t.Fatalf("observation conflict error = %v", err)
	}
	if _, err := service.RecordObservation(
		context.Background(),
		outsider,
		"observation-private-hidden",
		ObservationCrash,
		rejectedRelease.ReleaseID,
		nil,
	); !errors.Is(err, ErrNotFound) {
		t.Fatalf("failed build observation error = %v", err)
	}
	if _, err := service.RecordObservation(
		context.Background(),
		player,
		"observation-crash-18111111",
		ObservationCrash,
		release.ReleaseID,
		nil,
	); err != nil {
		t.Fatal(err)
	}
	if _, err := service.RecordObservation(
		context.Background(),
		player,
		"observation-session-18111111",
		ObservationSessionCompleted,
		release.ReleaseID,
		nil,
	); err != nil {
		t.Fatal(err)
	}
	if _, _, err := service.Revoke(
		context.Background(),
		creator,
		release.ReleaseID,
		"withdrawn after play",
	); err != nil {
		t.Fatal(err)
	}
	if _, err := service.RecordObservation(
		context.Background(),
		player,
		"observation-crash-after-revoke",
		ObservationCrash,
		release.ReleaseID,
		nil,
	); err != nil {
		t.Fatalf("revoked public observation error = %v", err)
	}

	summary, err = service.OperationSummary(context.Background(), operator)
	if err != nil {
		t.Fatal(err)
	}
	if summary.PublishSuccessCount != 1 || summary.PublishFailureCount != 1 ||
		summary.PublishSuccessBasisPoints == nil || *summary.PublishSuccessBasisPoints != 5000 ||
		summary.LoadSampleCount != 1 || summary.LoadLatencyP50Ms == nil || *summary.LoadLatencyP50Ms != 25 ||
		summary.CrashCount != 2 || summary.SessionCompletedCount != 1 ||
		summary.CrashBasisPoints == nil || *summary.CrashBasisPoints != 6667 {
		t.Fatalf("final summary = %+v", summary)
	}
	if summary.ReleaseCount != summary.PublishSuccessCount+summary.PublishFailureCount+summary.PublishInFlightCount {
		t.Fatalf("outcome partition mismatch: %+v", summary)
	}
}

func intPointer(value int) *int {
	return &value
}
