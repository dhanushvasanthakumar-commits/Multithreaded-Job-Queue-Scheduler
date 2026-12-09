# QueueOps — Multithreaded Job Queue & Worker Scheduler

A full-stack systems engineering project with a C++20 worker pool, durable PostgreSQL queue, priority scheduling, bounded retries, asynchronous customer CSV imports and a React monitoring dashboard. Optional AI-assisted failure diagnosis is a later extension. The scheduler works without any AI service.

## Project provenance

This is a newly reconstructed implementation based on the developer's existing project description, not a recovery of the original source code. The optional AI diagnostic endpoint is a new extension. No performance or production adoption claims are made. Use the demonstration and tests to validate the implementation before presenting results.

## Architecture

```mermaid
flowchart LR
  U[React / Vite dashboard] -->|HTTP JSON| A[Node.js / Express API]
  A --> P[(PostgreSQL)]
  P <-->|Atomic claims and execution logs| W[C++20 STL worker pool]
  W --> C[CSV parser and import handler]
  C -->|Transactional records| P
  A --> D[Rule-based diagnostics]
  A -.->|Optional, allowlisted metadata| L[LLM API]
```

| Component | Responsibility |
| --- | --- |
| C++ worker | `std::jthread` pool; each thread uses its own libpq connection; priority-aware claims; retries; CSV validation and persistence. |
| PostgreSQL | Durable queue, job leases, attempt history, customer rows and execution logs. |
| Node.js / Express | Parameterized SQL, job submission, monitoring APIs and optional diagnosis. |
| React / Vite | Dashboard, job submission, CSV upload, status filters, logs and diagnostic guidance. |
| Optional AI | Explains failed jobs using allowlisted error codes and job metadata only; never controls job execution. |

## Quick start (Windows, macOS, Linux)

Install Docker with the Compose plugin (Docker Desktop on Windows). Extract the archive and open CMD or a terminal in the directory containing `compose.yaml`.

```cmd
copy .env.example .env
docker compose up --build -d
docker compose ps
```

On macOS/Linux use `cp .env.example .env` instead of `copy`. The `.env` step is optional for local defaults. Initial image builds require internet access. Open **http://localhost:8080** in your browser. Only the dashboard is published, on loopback. The API and database stay inside the Compose network.

To stop containers while preserving data: `docker compose down`. To inspect logs: `docker compose logs -f worker api`. To restart workers: `docker compose restart worker`. The PostgreSQL volume persists after normal shutdown. `docker compose down -v` deletes all local job and customer data; use only if you deliberately want a clean demo. Schema initialization runs on a fresh database volume only.

## Try these scenarios

1. **Retries:** Submit a demo job with duration 3000 ms, priority 5, max attempts 3, simulated failures 1. It should fail once, wait 1 second, then succeed on attempt 2.
2. **CSV import:** Select the customer CSV job type and load `examples/customers.csv` or keep the synthetic sample in the dashboard. Submit; a worker validates and writes the records asynchronously. Inspect the imported count in the job result.
3. **Permanent failure:** Submit CSV text with the wrong header (e.g. `wrong,email`). The job should fail once without retrying. Click Diagnose failure for guidance.
4. **Retry exhaustion:** Set simulated failures to 5 and max attempts to 2. The job should end in failed status after two attempts.
5. **Priority and concurrency:** Start with `WORKER_THREADS=1` in `.env` and recreate the worker (`docker compose up -d --force-recreate worker`). Submit a long demo job, then several low/high priority jobs while it runs. Higher-priority ready jobs are claimed first. Set the pool back to 4 for concurrent processing. A running job is not preempted; simultaneous workers may complete in a different order.

The UI refreshes about every 1.5 seconds (polling, not WebSockets). CSV must use UTF-8 text, header `name,email`, at least one data row, at most 5,000 rows and 1 MiB. Quoted commas, escaped quotes and embedded line breaks are supported. Email validation checks basic structure, not deliverability. Only synthetic/test records should be used.

## Optional AI diagnostics

By default the application uses deterministic, rule-based explanations. To enable the OpenAI-backed option, set `OPENAI_API_KEY` and `OPENAI_MODEL` in your local `.env` to your own valid API key and a chat-completions model available to your account. Then run `docker compose up -d --force-recreate api frontend` to refresh the proxy connection as well. API usage may incur charges; it is separate from ChatGPT subscriptions. Do not commit the key. `.env` is ignored by Git.

Click **Diagnose failure** on a failed or retrying job. Only job type, status, attempt counts and a known error code are transmitted. Raw CSV data, names, emails, customer records and logs are excluded. The model suggests troubleshooting steps but cannot retry, cancel, execute commands, modify records or change priorities. If the provider is unavailable, the application falls back to deterministic guidance. The model integration uses the Chat Completions HTTP API; actual provider access has not been tested here.

## API reference

| Method | Endpoint | Purpose |
| --- | --- | --- |
| GET | `/api/health` | Database health |
| GET | `/api/jobs` | Latest 200 job summaries |
| GET | `/api/stats` | Status counts across all jobs |
| POST | `/api/jobs` | Enqueue demo or CSV import job (202 Accepted) |
| GET | `/api/jobs/:id` | Job details and execution logs |
| POST | `/api/jobs/:id/diagnose` | Optional diagnosis for failed/retrying job |

Example POST body for `/api/jobs`:

```json
{"type":"demo","priority":9,"max_attempts":3,"sleep_ms":3000,"fail_until":1}
```

For CSV jobs use `{"type":"csv_import","priority":5,"max_attempts":3,"csv":"name,email\nAlice,alice@example.test"}`.

## Worker design

- Each thread claims a ready job with PostgreSQL `FOR UPDATE SKIP LOCKED`, ordered by descending priority, then availability time and ID. This avoids two workers claiming the same row concurrently.
- The claim and execution log commit together. Each claim increments the attempt count and establishes a 90-second lease.
- Transient demo failures retry with bounded exponential backoff; malformed CSV fails permanently. On database errors, the worker reconnects; expired jobs become retryable or failed according to attempt budget.
- Before committing results, the worker rechecks its attempt number and unexpired lease under a row lock (fencing). CSV inserts, job status and logs commit in one transaction. A worker with a stale claim cannot commit results.
- The system provides retryable, potentially repeated attempts, not exactly-once external execution. Only database-local side effects are implemented. Production external handlers would need explicit idempotency and lease renewal.
- No arbitrary shell command execution is supported. Priority scheduling is non-preemptive and may starve lower-priority jobs under sustained load.

## Tests and validation

C++ worker build and `core_tests` passed in the reconstruction environment. Four Node unit tests passed, covering input validation, diagnostic fallback and metadata-only AI requests with a mocked provider. React JSX syntax was parsed successfully. A live PostgreSQL server, Docker and frontend npm dependencies were not available in that environment; the full Compose workflow, Vite production build and live AI API have not been verified there.

After starting Compose, run `node scripts/smoke-test.mjs` from the project root (requires Node.js 22+). It creates synthetic jobs and checks success, retry, CSV import count, permanent failure, retry exhaustion and diagnostics. GitHub Actions is configured for worker compilation, Node tests, frontend build and a Compose smoke test. Those CI jobs must be run in your own repository; no CI run is claimed here.

Local worker tests (C++20 compiler, CMake and PostgreSQL client development libraries required):

```bash
cmake -S worker -B build
cmake --build build
ctest --test-dir build --output-on-failure
node --test api/validation.test.js
```

## Security and deployment limitations

Local educational prototype only. The loopback dashboard has no user authentication, authorization or per-user isolation. Do not expose it to the public internet, or use actual customer information. For production, add identity/access control, TLS, least-privilege database roles, secret management, rate limits, retention/deletion policies, monitoring, migrations, lease heartbeats and load tests. API polling and data retention are intentionally simple. Package versions are declared as compatible ranges; lockfiles should be generated after installing and testing on the target environment.

## Repository layout

```text
worker/         C++20 worker, database wrapper, CSV parser and tests
api/            Node API, request validation and optional diagnostics
frontend/       React + Vite dashboard and reverse proxy configuration
db/             PostgreSQL schema
examples/       Synthetic CSV input
scripts/        End-to-end smoke test
.github/        Automated build and test workflow
compose.yaml    Local Docker stack
.env.example    Configuration template (no secrets)
```

## Suggested portfolio description

A C++ and PostgreSQL-based concurrent job scheduler with priority-based execution, retry logic, asynchronous CSV processing, persistent execution logs and a React monitoring dashboard. Extended with optional AI-assisted failure diagnostics and deterministic fallback guidance.
