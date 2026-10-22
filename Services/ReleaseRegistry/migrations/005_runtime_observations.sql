CREATE TABLE IF NOT EXISTS runtime_observations (
    observation_id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    subject text NOT NULL CHECK (length(subject) BETWEEN 1 AND 128),
    idempotency_key text NOT NULL CHECK (idempotency_key ~ '^[A-Za-z0-9._:-]{16,128}$'),
    body_sha256 text NOT NULL CHECK (body_sha256 ~ '^[0-9a-f]{64}$'),
    kind text NOT NULL CHECK (kind IN ('load', 'crash', 'session_completed')),
    release_id uuid NOT NULL REFERENCES releases(release_id),
    duration_ms integer,
    observed_at timestamptz NOT NULL,
    UNIQUE (subject, idempotency_key),
    CHECK (
        (kind = 'load' AND duration_ms BETWEEN 0 AND 3600000)
        OR (kind <> 'load' AND duration_ms IS NULL)
    )
);

CREATE INDEX IF NOT EXISTS runtime_observations_kind_idx
    ON runtime_observations (kind, observation_id);
