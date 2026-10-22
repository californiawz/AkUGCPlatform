package registry

import (
	"bytes"
	"context"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

func TestHTTPLifecycleAndPublishedOnlyDownload(t *testing.T) {
	artifact, _, publicKey := signedArtifact(t, "71111111-2222-3333-4444-555555555555")
	handler := newTestHTTPHandler(t, publicKey)
	createHTTPTestProject(t, handler)

	unauthenticated := performRequest(handler, http.MethodPost, "/v1/releases", artifact, "", map[string]string{
		"Content-Type":    "application/vnd.akugc+json",
		"Idempotency-Key": "http-submit-71111111",
	})
	if unauthenticated.Code != http.StatusUnauthorized {
		t.Fatalf("unauthenticated status = %d", unauthenticated.Code)
	}

	submitted := performRequest(handler, http.MethodPost, "/v1/releases", artifact, "creator-token", map[string]string{
		"Content-Type":    "application/vnd.akugc+json",
		"Idempotency-Key": "http-submit-71111111",
	})
	if submitted.Code != http.StatusCreated {
		t.Fatalf("submit status = %d body=%s", submitted.Code, submitted.Body.String())
	}
	retry := performRequest(handler, http.MethodPost, "/v1/releases", artifact, "creator-token", map[string]string{
		"Content-Type":    "application/vnd.akugc+json",
		"Idempotency-Key": "http-submit-71111111",
	})
	if retry.Code != http.StatusOK {
		t.Fatalf("retry status = %d body=%s", retry.Code, retry.Body.String())
	}
	handler.runBuild(t)

	releasePath := "/v1/releases/71111111-2222-3333-4444-555555555555"
	beforePublish := performRequest(handler, http.MethodGet, releasePath+"/download", nil, "player-token", nil)
	if beforePublish.Code != http.StatusNotFound {
		t.Fatalf("unpublished download status = %d", beforePublish.Code)
	}
	reviewed := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/review",
		[]byte(`{"decision":"approved","reason":"ok"}`),
		"reviewer-token",
		nil,
	)
	if reviewed.Code != http.StatusOK {
		t.Fatalf("review status = %d body=%s", reviewed.Code, reviewed.Body.String())
	}
	forbiddenPublish := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/publish",
		nil,
		"player-token",
		nil,
	)
	if forbiddenPublish.Code != http.StatusForbidden {
		t.Fatalf("player publish status = %d", forbiddenPublish.Code)
	}
	published := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/publish",
		nil,
		"creator-token",
		nil,
	)
	if published.Code != http.StatusOK {
		t.Fatalf("publish status = %d body=%s", published.Code, published.Body.String())
	}
	privateDownload := performRequest(handler, http.MethodGet, releasePath+"/download", nil, "player-token", nil)
	if privateDownload.Code != http.StatusNotFound {
		t.Fatalf("private download status = %d body=%s", privateDownload.Code, privateDownload.Body.String())
	}
	workPath := "/v1/works/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
	privateWork := performRequest(handler, http.MethodGet, workPath, nil, "player-token", nil)
	if privateWork.Code != http.StatusNotFound {
		t.Fatalf("private work status = %d body=%s", privateWork.Code, privateWork.Body.String())
	}
	outsiderVisibility := performRequest(
		handler,
		http.MethodPut,
		"/v1/projects/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee/visibility",
		[]byte(`{"visibility":"public"}`),
		"player-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if outsiderVisibility.Code != http.StatusNotFound {
		t.Fatalf("outsider visibility status = %d body=%s", outsiderVisibility.Code, outsiderVisibility.Body.String())
	}
	visibility := performRequest(
		handler,
		http.MethodPut,
		"/v1/projects/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee/visibility",
		[]byte(`{"visibility":"public"}`),
		"creator-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if visibility.Code != http.StatusOK {
		t.Fatalf("public visibility status = %d body=%s", visibility.Code, visibility.Body.String())
	}
	var visibilityResponse struct {
		Changed bool    `json:"changed"`
		Project Project `json:"project"`
	}
	decodeResponse(t, visibility, &visibilityResponse)
	if !visibilityResponse.Changed ||
		visibilityResponse.Project.Visibility != ProjectVisibilityPublic {
		t.Fatalf("public visibility response = %+v", visibilityResponse)
	}
	workResponse := performRequest(handler, http.MethodGet, workPath, nil, "player-token", nil)
	if workResponse.Code != http.StatusOK {
		t.Fatalf("public work status = %d body=%s", workResponse.Code, workResponse.Body.String())
	}
	var work struct {
		Work WorkPage `json:"work"`
	}
	decodeResponse(t, workResponse, &work)
	if work.Work.ProjectID != "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee" ||
		work.Work.LatestRelease.ReleaseID != "71111111-2222-3333-4444-555555555555" ||
		work.Work.LatestRelease.Artifact != nil {
		t.Fatalf("public work response = %+v", work.Work)
	}
	downloaded := performRequest(handler, http.MethodGet, releasePath+"/download", nil, "player-token", nil)
	if downloaded.Code != http.StatusOK || !bytes.Equal(downloaded.Body.Bytes(), artifact) {
		t.Fatalf("download failed: status=%d size=%d", downloaded.Code, downloaded.Body.Len())
	}
	if downloaded.Header().Get("ETag") == "" ||
		downloaded.Header().Get("Content-Type") != "application/vnd.akugc+json" {
		t.Fatalf("download headers are incomplete: %v", downloaded.Header())
	}
	revoked := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/revoke",
		[]byte(`{"reason":"withdrawn"}`),
		"creator-token",
		nil,
	)
	if revoked.Code != http.StatusOK {
		t.Fatalf("revoke status = %d body=%s", revoked.Code, revoked.Body.String())
	}
	afterRevoke := performRequest(handler, http.MethodGet, releasePath+"/download", nil, "player-token", nil)
	if afterRevoke.Code != http.StatusNotFound {
		t.Fatalf("revoked download status = %d", afterRevoke.Code)
	}
	afterRevokeWork := performRequest(handler, http.MethodGet, workPath, nil, "player-token", nil)
	if afterRevokeWork.Code != http.StatusNotFound {
		t.Fatalf("revoked work status = %d", afterRevokeWork.Code)
	}
}

func TestHTTPRejectsDuplicateControlFields(t *testing.T) {
	artifact, _, publicKey := signedArtifact(t, "81111111-2222-3333-4444-555555555555")
	handler := newTestHTTPHandler(t, publicKey)
	createHTTPTestProject(t, handler)
	submitted := performRequest(handler, http.MethodPost, "/v1/releases", artifact, "creator-token", map[string]string{
		"Content-Type":    "application/vnd.akugc+json",
		"Idempotency-Key": "http-submit-81111111",
	})
	if submitted.Code != http.StatusCreated {
		t.Fatalf("submit status = %d", submitted.Code)
	}
	response := performRequest(
		handler,
		http.MethodPost,
		"/v1/releases/81111111-2222-3333-4444-555555555555/review",
		[]byte(`{"decision":"approved","decision":"rejected","reason":"ambiguous"}`),
		"reviewer-token",
		nil,
	)
	if response.Code != http.StatusBadRequest {
		t.Fatalf("duplicate decision status = %d body=%s", response.Code, response.Body.String())
	}
	response = performRequest(
		handler,
		http.MethodPost,
		"/v1/releases/81111111-2222-3333-4444-555555555555/review",
		[]byte(`{"Decision":"approved","reason":"ambiguous casing"}`),
		"reviewer-token",
		nil,
	)
	if response.Code != http.StatusBadRequest {
		t.Fatalf("case-variant decision status = %d body=%s", response.Code, response.Body.String())
	}
	response = performRequest(
		handler,
		http.MethodPut,
		"/v1/projects/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee/visibility",
		[]byte(`{"visibility":"public","visibility":"private"}`),
		"creator-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if response.Code != http.StatusBadRequest {
		t.Fatalf("duplicate visibility status = %d body=%s", response.Code, response.Body.String())
	}
}

func TestHTTPProjectCollaboratorsAndVersionListing(t *testing.T) {
	artifact, _, publicKey := signedArtifact(t, "82111111-2222-3333-4444-555555555555")
	handler := newTestHTTPHandler(t, publicKey)
	projectPath := "/v1/projects/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
	createHTTPTestProject(t, handler)

	for subject, role := range map[string]string{
		"creator-editor": "editor",
		"project-viewer": "viewer",
	} {
		response := performRequest(
			handler,
			http.MethodPut,
			projectPath+"/members/"+subject,
			[]byte(`{"role":"`+role+`"}`),
			"creator-token",
			map[string]string{"Content-Type": "application/json"},
		)
		if response.Code != http.StatusOK {
			t.Fatalf("set %s status = %d body=%s", role, response.Code, response.Body.String())
		}
	}

	viewed := performRequest(handler, http.MethodGet, projectPath, nil, "viewer-token", nil)
	if viewed.Code != http.StatusOK {
		t.Fatalf("viewer project status = %d body=%s", viewed.Code, viewed.Body.String())
	}
	hidden := performRequest(handler, http.MethodGet, projectPath, nil, "outsider-token", nil)
	if hidden.Code != http.StatusNotFound {
		t.Fatalf("outsider project status = %d body=%s", hidden.Code, hidden.Body.String())
	}

	submitted := performRequest(
		handler,
		http.MethodPost,
		"/v1/releases",
		artifact,
		"editor-token",
		map[string]string{
			"Content-Type":    "application/vnd.akugc+json",
			"Idempotency-Key": "editor-http-submit-82111111",
		},
	)
	if submitted.Code != http.StatusCreated {
		t.Fatalf("editor submit status = %d body=%s", submitted.Code, submitted.Body.String())
	}
	handler.runBuild(t)
	var submission struct {
		Release Release `json:"release"`
	}
	decodeResponse(t, submitted, &submission)
	if submission.Release.OwnerSubject != "creator-a" ||
		submission.Release.SubmittedBySubject != "creator-editor" {
		t.Fatalf("submission attribution mismatch: %+v", submission.Release)
	}

	releasePath := "/v1/releases/82111111-2222-3333-4444-555555555555"
	memberReview := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/review",
		[]byte(`{"decision":"approved","reason":""}`),
		"editor-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if memberReview.Code != http.StatusForbidden {
		t.Fatalf("member review status = %d body=%s", memberReview.Code, memberReview.Body.String())
	}
	reviewed := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/review",
		[]byte(`{"decision":"approved","reason":"independent"}`),
		"reviewer-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if reviewed.Code != http.StatusOK {
		t.Fatalf("independent review status = %d body=%s", reviewed.Code, reviewed.Body.String())
	}
	editorPublish := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/publish",
		nil,
		"editor-token",
		nil,
	)
	if editorPublish.Code != http.StatusForbidden {
		t.Fatalf("editor publish status = %d body=%s", editorPublish.Code, editorPublish.Body.String())
	}

	versions := performRequest(
		handler,
		http.MethodGet,
		projectPath+"/versions?limit=1",
		nil,
		"viewer-token",
		nil,
	)
	if versions.Code != http.StatusOK {
		t.Fatalf("version list status = %d body=%s", versions.Code, versions.Body.String())
	}
	var page ProjectVersionPage
	decodeResponse(t, versions, &page)
	if len(page.Releases) != 1 || page.Releases[0].Artifact != nil {
		t.Fatalf("version page mismatch: %+v", page)
	}
	badQuery := performRequest(
		handler,
		http.MethodGet,
		projectPath+"/versions?unknown=1",
		nil,
		"viewer-token",
		nil,
	)
	if badQuery.Code != http.StatusBadRequest {
		t.Fatalf("unknown query status = %d body=%s", badQuery.Code, badQuery.Body.String())
	}

	removed := performRequest(
		handler,
		http.MethodDelete,
		projectPath+"/members/creator-editor",
		nil,
		"creator-token",
		nil,
	)
	if removed.Code != http.StatusOK {
		t.Fatalf("remove editor status = %d body=%s", removed.Code, removed.Body.String())
	}
	removedSubmit := performRequest(
		handler,
		http.MethodPost,
		"/v1/releases",
		artifact,
		"editor-token",
		map[string]string{
			"Content-Type":    "application/vnd.akugc+json",
			"Idempotency-Key": "removed-http-submit-82111111",
		},
	)
	if removedSubmit.Code != http.StatusForbidden {
		t.Fatalf("removed editor submit status = %d body=%s", removedSubmit.Code, removedSubmit.Body.String())
	}
	removeOwner := performRequest(
		handler,
		http.MethodDelete,
		projectPath+"/members/creator-a",
		nil,
		"creator-token",
		nil,
	)
	if removeOwner.Code != http.StatusConflict {
		t.Fatalf("remove owner status = %d body=%s", removeOwner.Code, removeOwner.Body.String())
	}
}

func TestHTTPBuildMetadataACLAndRetry(t *testing.T) {
	artifact, _, publicKey := signedArtifact(t, "83111111-2222-3333-4444-555555555555")
	handler := newTestHTTPHandler(t, publicKey)
	createHTTPTestProject(t, handler)
	projectPath := "/v1/projects/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
	viewer := performRequest(
		handler,
		http.MethodPut,
		projectPath+"/members/project-viewer",
		[]byte(`{"role":"viewer"}`),
		"creator-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if viewer.Code != http.StatusOK {
		t.Fatalf("add viewer status = %d body=%s", viewer.Code, viewer.Body.String())
	}
	submitted := performRequest(
		handler,
		http.MethodPost,
		"/v1/releases",
		artifact,
		"creator-token",
		map[string]string{
			"Content-Type":    "application/vnd.akugc+json",
			"Idempotency-Key": "http-build-submit-83111111",
		},
	)
	if submitted.Code != http.StatusCreated {
		t.Fatalf("submit status = %d body=%s", submitted.Code, submitted.Body.String())
	}
	var submission map[string]json.RawMessage
	decodeResponse(t, submitted, &submission)
	if _, embedded := submission["build"]; embedded || submission["created"] == nil || submission["release"] == nil {
		t.Fatalf("submit response must stay limited to created and release: %s", submitted.Body.String())
	}
	buildPath := "/v1/releases/83111111-2222-3333-4444-555555555555/build"
	queued := performRequest(handler, http.MethodGet, buildPath, nil, "creator-token", nil)
	if queued.Code != http.StatusOK {
		t.Fatalf("queued build status = %d body=%s", queued.Code, queued.Body.String())
	}
	var queuedBuild struct {
		Build BuildJob `json:"build"`
	}
	decodeResponse(t, queued, &queuedBuild)
	if queuedBuild.Build.Status != BuildStatusQueued || queuedBuild.Build.Attempt != 0 {
		t.Fatalf("queued build = %+v", queuedBuild.Build)
	}
	unavailable := packVerifierFunc(func(
		context.Context,
		[]byte,
		string,
	) (PackMetadata, error) {
		return PackMetadata{}, ErrUnavailable
	})
	handler.runBuildWith(t, unavailable)

	for _, token := range []string{"creator-token", "reviewer-token", "viewer-token"} {
		response := performRequest(handler, http.MethodGet, buildPath, nil, token, nil)
		if response.Code != http.StatusOK {
			t.Fatalf("%s build status = %d body=%s", token, response.Code, response.Body.String())
		}
	}
	for _, token := range []string{"player-token", "outsider-token"} {
		response := performRequest(handler, http.MethodGet, buildPath, nil, token, nil)
		if response.Code != http.StatusNotFound {
			t.Fatalf("%s hidden build status = %d body=%s", token, response.Code, response.Body.String())
		}
	}
	viewerRetry := performRequest(handler, http.MethodPost, buildPath+"/retry", nil, "viewer-token", nil)
	if viewerRetry.Code != http.StatusForbidden {
		t.Fatalf("viewer retry status = %d body=%s", viewerRetry.Code, viewerRetry.Body.String())
	}
	outsiderRetry := performRequest(handler, http.MethodPost, buildPath+"/retry", nil, "player-token", nil)
	if outsiderRetry.Code != http.StatusNotFound {
		t.Fatalf("outsider retry status = %d body=%s", outsiderRetry.Code, outsiderRetry.Body.String())
	}
	nonempty := performRequest(handler, http.MethodPost, buildPath+"/retry", []byte(`{}`), "creator-token", nil)
	if nonempty.Code != http.StatusBadRequest {
		t.Fatalf("nonempty retry status = %d body=%s", nonempty.Code, nonempty.Body.String())
	}
	retried := performRequest(handler, http.MethodPost, buildPath+"/retry", nil, "creator-token", nil)
	if retried.Code != http.StatusOK {
		t.Fatalf("owner retry status = %d body=%s", retried.Code, retried.Body.String())
	}
	var retryResponse struct {
		Changed bool     `json:"changed"`
		Build   BuildJob `json:"build"`
	}
	decodeResponse(t, retried, &retryResponse)
	if !retryResponse.Changed ||
		retryResponse.Build.Status != BuildStatusQueued ||
		retryResponse.Build.Attempt != 0 {
		t.Fatalf("retry response = %+v", retryResponse)
	}
}

func TestHTTPOperationSummaryAndObservationACL(t *testing.T) {
	artifact, _, publicKey := signedArtifact(t, "19111111-2222-3333-4444-555555555555")
	handler := newTestHTTPHandler(t, publicKey)
	createHTTPTestProject(t, handler)
	hidden := performRequest(handler, http.MethodGet, "/v1/operations/summary", nil, "player-token", nil)
	if hidden.Code != http.StatusForbidden {
		t.Fatalf("player summary status = %d", hidden.Code)
	}
	empty := performRequest(handler, http.MethodGet, "/v1/operations/summary", nil, "operator-token", nil)
	if empty.Code != http.StatusOK {
		t.Fatalf("empty summary status = %d body=%s", empty.Code, empty.Body.String())
	}
	if strings.Contains(empty.Body.String(), "publishSuccessBasisPoints") {
		t.Fatalf("empty summary invented a publish rate: %s", empty.Body.String())
	}

	submitted := performRequest(
		handler,
		http.MethodPost,
		"/v1/releases",
		artifact,
		"creator-token",
		map[string]string{
			"Content-Type":    "application/vnd.akugc+json",
			"Idempotency-Key": "http-observe-submit-19111111",
		},
	)
	if submitted.Code != http.StatusCreated {
		t.Fatalf("submit status = %d body=%s", submitted.Code, submitted.Body.String())
	}
	early := performRequest(
		handler,
		http.MethodPost,
		"/v1/observations",
		[]byte(`{"kind":"load","releaseId":"19111111-2222-3333-4444-555555555555","durationMs":12}`),
		"player-token",
		map[string]string{
			"Content-Type":    "application/json",
			"Idempotency-Key": "http-observe-load-19111111",
		},
	)
	if early.Code != http.StatusNotFound {
		t.Fatalf("unpublished observation status = %d body=%s", early.Code, early.Body.String())
	}
	handler.runBuild(t)
	releasePath := "/v1/releases/19111111-2222-3333-4444-555555555555"
	reviewed := performRequest(
		handler,
		http.MethodPost,
		releasePath+"/review",
		[]byte(`{"decision":"approved","reason":"ok"}`),
		"reviewer-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if reviewed.Code != http.StatusOK {
		t.Fatalf("review status = %d body=%s", reviewed.Code, reviewed.Body.String())
	}
	published := performRequest(handler, http.MethodPost, releasePath+"/publish", nil, "creator-token", nil)
	if published.Code != http.StatusOK {
		t.Fatalf("publish status = %d body=%s", published.Code, published.Body.String())
	}
	visibility := performRequest(
		handler,
		http.MethodPut,
		"/v1/projects/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee/visibility",
		[]byte(`{"visibility":"public"}`),
		"creator-token",
		map[string]string{"Content-Type": "application/json"},
	)
	if visibility.Code != http.StatusOK {
		t.Fatalf("visibility status = %d body=%s", visibility.Code, visibility.Body.String())
	}
	observed := performRequest(
		handler,
		http.MethodPost,
		"/v1/observations",
		[]byte(`{"kind":"load","releaseId":"19111111-2222-3333-4444-555555555555","durationMs":12}`),
		"player-token",
		map[string]string{
			"Content-Type":    "application/json",
			"Idempotency-Key": "http-observe-load-19111111",
		},
	)
	if observed.Code != http.StatusCreated {
		t.Fatalf("observation status = %d body=%s", observed.Code, observed.Body.String())
	}
	replayed := performRequest(
		handler,
		http.MethodPost,
		"/v1/observations",
		[]byte(`{"kind":"load","releaseId":"19111111-2222-3333-4444-555555555555","durationMs":12}`),
		"player-token",
		map[string]string{
			"Content-Type":    "application/json",
			"Idempotency-Key": "http-observe-load-19111111",
		},
	)
	if replayed.Code != http.StatusOK || !strings.Contains(replayed.Body.String(), `"created":false`) {
		t.Fatalf("observation replay = %d %s", replayed.Code, replayed.Body.String())
	}
	summary := performRequest(handler, http.MethodGet, "/v1/operations/summary", nil, "operator-token", nil)
	if summary.Code != http.StatusOK ||
		!strings.Contains(summary.Body.String(), `"publishSuccessCount":1`) ||
		!strings.Contains(summary.Body.String(), `"publishSuccessBasisPoints":10000`) ||
		!strings.Contains(summary.Body.String(), `"loadLatencyP50Ms":12`) {
		t.Fatalf("summary = %d %s", summary.Code, summary.Body.String())
	}
}

type testHTTPHandler struct {
	http.Handler
	store     *MemoryStore
	artifacts *MemoryArtifactStore
}

func (h *testHTTPHandler) runBuild(t *testing.T) {
	t.Helper()
	runMemoryBuild(t, h.store, h.artifacts, acceptingVerifier{})
}

func (h *testHTTPHandler) runBuildWith(t *testing.T, verifier PackVerifier) {
	t.Helper()
	runMemoryBuild(t, h.store, h.artifacts, verifier)
}

func newTestHTTPHandler(t *testing.T, publicKey string) *testHTTPHandler {
	t.Helper()
	authenticator, err := NewStaticAuthenticator(AuthConfig{
		Principals: []AuthPrincipalConfig{
			{
				Subject:       "creator-a",
				TokenSHA256:   TokenSHA256("creator-token"),
				Roles:         []Role{RoleCreator, RolePublisher},
				PublisherKeys: []string{publicKey},
			},
			{
				Subject:     "reviewer",
				TokenSHA256: TokenSHA256("reviewer-token"),
				Roles:       []Role{RoleReviewer},
			},
			{
				Subject:     "player-b",
				TokenSHA256: TokenSHA256("player-token"),
				Roles:       []Role{RolePlayer},
			},
			{
				Subject:       "creator-editor",
				TokenSHA256:   TokenSHA256("editor-token"),
				Roles:         []Role{RoleCreator, RoleReviewer, RolePublisher},
				PublisherKeys: []string{publicKey},
			},
			{
				Subject:     "project-viewer",
				TokenSHA256: TokenSHA256("viewer-token"),
				Roles:       []Role{RolePlayer},
			},
			{
				Subject:     "project-outsider",
				TokenSHA256: TokenSHA256("outsider-token"),
				Roles:       []Role{RolePlayer},
			},
			{
				Subject:     "operator-a",
				TokenSHA256: TokenSHA256("operator-token"),
				Roles:       []Role{RoleOperator},
			},
		},
	})
	if err != nil {
		t.Fatal(err)
	}
	store := NewMemoryStore()
	artifacts := NewMemoryArtifactStore()
	return &testHTTPHandler{
		Handler:   NewHTTPHandler(NewService(store, artifacts, nil), authenticator),
		store:     store,
		artifacts: artifacts,
	}
}

func createHTTPTestProject(t *testing.T, handler http.Handler) {
	t.Helper()
	response := performRequest(
		handler,
		http.MethodPost,
		"/v1/projects",
		[]byte(`{"projectId":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","displayName":"HTTP fixture"}`),
		"creator-token",
		map[string]string{
			"Content-Type":    "application/json",
			"Idempotency-Key": "create-http-project-v1",
		},
	)
	if response.Code != http.StatusCreated {
		t.Fatalf("create project status = %d body=%s", response.Code, response.Body.String())
	}
}

func performRequest(
	handler http.Handler,
	method string,
	path string,
	body []byte,
	token string,
	headers map[string]string,
) *httptest.ResponseRecorder {
	request := httptest.NewRequest(method, path, bytes.NewReader(body))
	if token != "" {
		request.Header.Set("Authorization", "Bearer "+token)
	}
	for name, value := range headers {
		request.Header.Set(name, value)
	}
	response := httptest.NewRecorder()
	handler.ServeHTTP(response, request)
	return response
}

func decodeResponse(t *testing.T, response *httptest.ResponseRecorder, destination any) {
	t.Helper()
	raw, err := io.ReadAll(response.Result().Body)
	if err != nil {
		t.Fatal(err)
	}
	if err := json.Unmarshal(raw, destination); err != nil {
		t.Fatalf("decode response: %v: %s", err, raw)
	}
}
