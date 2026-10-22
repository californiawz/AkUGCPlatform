package registry

import (
	"sort"
	"time"
)

// maxRuntimeObservations bounds the local alpha observation table. Retries of
// the same idempotency key do not consume another slot.
var maxRuntimeObservations = 100000

const maxLoadDurationMs = 3_600_000

type ObservationKind string

const (
	ObservationLoad             ObservationKind = "load"
	ObservationCrash            ObservationKind = "crash"
	ObservationSessionCompleted ObservationKind = "session_completed"
)

func (k ObservationKind) Valid() bool {
	switch k {
	case ObservationLoad, ObservationCrash, ObservationSessionCompleted:
		return true
	default:
		return false
	}
}

type Observation struct {
	Subject        string
	IdempotencyKey string
	BodySHA256     string
	Kind           ObservationKind
	ReleaseID      string
	DurationMs     *int
	ObservedAt     time.Time
}

type observationRecord struct {
	Subject        string
	IdempotencyKey string
	BodySHA256     string
	Kind           ObservationKind
	ReleaseID      string
	DurationMs     *int
}

type OperationSummary struct {
	ProjectCount              int  `json:"projectCount"`
	CreatorSubjectCount       int  `json:"creatorSubjectCount"`
	ReleaseCount              int  `json:"releaseCount"`
	PublishSuccessCount       int  `json:"publishSuccessCount"`
	PublishFailureCount       int  `json:"publishFailureCount"`
	PublishInFlightCount      int  `json:"publishInFlightCount"`
	PublishSuccessBasisPoints *int `json:"publishSuccessBasisPoints,omitempty"`
	LoadSampleCount           int  `json:"loadSampleCount"`
	LoadLatencyP50Ms          *int `json:"loadLatencyP50Ms,omitempty"`
	LoadLatencyP95Ms          *int `json:"loadLatencyP95Ms,omitempty"`
	LoadLatencyMaxMs          *int `json:"loadLatencyMaxMs,omitempty"`
	SessionCompletedCount     int  `json:"sessionCompletedCount"`
	CrashCount                int  `json:"crashCount"`
	CrashBasisPoints          *int `json:"crashBasisPoints,omitempty"`
}

type releaseObservationInput struct {
	Status      Status
	BuildStatus BuildStatus
	BuildError  BuildErrorCode
}

func classifyReleaseOutcome(input releaseObservationInput) (success bool, failure bool) {
	switch input.Status {
	case StatusPublished, StatusRevoked:
		return true, false
	case StatusRejected:
		return false, true
	}
	if input.BuildStatus == BuildStatusFailed && input.BuildError == BuildErrorValidationRejected {
		return false, true
	}
	return false, false
}

func basisPoints(numerator int, denominator int) *int {
	if denominator <= 0 || numerator < 0 || numerator > denominator {
		return nil
	}
	value := (numerator*10000 + denominator/2) / denominator
	return &value
}

func nearestRank(sorted []int, percent int) int {
	rank := (percent*len(sorted) + 99) / 100
	if rank < 1 {
		rank = 1
	}
	if rank > len(sorted) {
		rank = len(sorted)
	}
	return sorted[rank-1]
}

func summarizeOperations(
	projectOwners []string,
	releases []releaseObservationInput,
	observations []observationRecord,
) OperationSummary {
	owners := make(map[string]struct{}, len(projectOwners))
	for _, owner := range projectOwners {
		owners[owner] = struct{}{}
	}
	summary := OperationSummary{
		ProjectCount:        len(projectOwners),
		CreatorSubjectCount: len(owners),
		ReleaseCount:        len(releases),
	}
	for _, release := range releases {
		success, failure := classifyReleaseOutcome(release)
		switch {
		case success:
			summary.PublishSuccessCount++
		case failure:
			summary.PublishFailureCount++
		default:
			summary.PublishInFlightCount++
		}
	}
	summary.PublishSuccessBasisPoints = basisPoints(
		summary.PublishSuccessCount,
		summary.PublishSuccessCount+summary.PublishFailureCount,
	)

	durations := make([]int, 0, len(observations))
	for _, observation := range observations {
		switch observation.Kind {
		case ObservationLoad:
			if observation.DurationMs != nil {
				durations = append(durations, *observation.DurationMs)
			}
		case ObservationCrash:
			summary.CrashCount++
		case ObservationSessionCompleted:
			summary.SessionCompletedCount++
		}
	}
	summary.LoadSampleCount = len(durations)
	if len(durations) > 0 {
		sort.Ints(durations)
		p50 := nearestRank(durations, 50)
		p95 := nearestRank(durations, 95)
		maximum := durations[len(durations)-1]
		summary.LoadLatencyP50Ms = &p50
		summary.LoadLatencyP95Ms = &p95
		summary.LoadLatencyMaxMs = &maximum
	}
	summary.CrashBasisPoints = basisPoints(
		summary.CrashCount,
		summary.CrashCount+summary.SessionCompletedCount,
	)
	return summary
}
