CREATE TABLE IF NOT EXISTS jobs (
 id BIGSERIAL PRIMARY KEY,
 type TEXT NOT NULL CHECK (type IN ('demo','csv_import')),
 priority INTEGER NOT NULL CHECK (priority BETWEEN 0 AND 10),
 payload JSONB NOT NULL,
 status TEXT NOT NULL DEFAULT 'queued' CHECK (status IN ('queued','running','retrying','succeeded','failed')),
 attempts INTEGER NOT NULL DEFAULT 0,
 max_attempts INTEGER NOT NULL CHECK (max_attempts BETWEEN 1 AND 5),
 available_at TIMESTAMPTZ NOT NULL DEFAULT now(),
 lease_until TIMESTAMPTZ,
 created_at TIMESTAMPTZ NOT NULL DEFAULT now(),
 updated_at TIMESTAMPTZ NOT NULL DEFAULT now(),
 result JSONB,
 error_code TEXT,
 CHECK (attempts BETWEEN 0 AND max_attempts)
);
CREATE INDEX IF NOT EXISTS jobs_ready ON jobs (priority DESC, available_at, id) WHERE status IN ('queued','retrying');
CREATE INDEX IF NOT EXISTS jobs_leases ON jobs (lease_until) WHERE status='running';
CREATE TABLE IF NOT EXISTS execution_logs (
 id BIGSERIAL PRIMARY KEY,
 job_id BIGINT NOT NULL REFERENCES jobs(id) ON DELETE CASCADE,
 attempt INTEGER NOT NULL,
 event TEXT NOT NULL,
 detail TEXT NOT NULL DEFAULT '',
 created_at TIMESTAMPTZ NOT NULL DEFAULT now()
);
CREATE INDEX IF NOT EXISTS logs_job ON execution_logs(job_id,id);
CREATE TABLE IF NOT EXISTS customers (
 job_id BIGINT NOT NULL REFERENCES jobs(id) ON DELETE CASCADE,
 row_number INTEGER NOT NULL,
 name TEXT NOT NULL,
 email TEXT NOT NULL,
 PRIMARY KEY(job_id,row_number)
);
