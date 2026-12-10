# wineserver: crash in add_completion() on job teardown with a freed completion port

Queue #5 · S1 · To: Wine Bugzilla · Component: wineserver · Draft, not filed ·
Root cause unknown

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.

When a process in a job object exits, wineserver can crash in
`add_completion()` on the path `release_job_process → add_job_completion →
add_completion`, with a fault at 0x18 (or an invalid wait), because
`job->completion_port` points to a completion object that has already been
freed.

**Analysis.** The job seems to keep a pointer to its completion port that
outlives the port. We have not found where the reference is dropped; we only
guard the use.

**Steps to reproduce.** `<synthetic program: create a job with
JobObjectAssociateCompletionPortInformation, close the port handle, let the
job's process exit; to be written and checked against Windows>`.

**Expected (Windows).** `<to be probed on Windows: whether the job keeps the
port alive after its handle is closed>`.

**Not known.** Root cause; whether closing the port handle first is enough
to trigger it.

## Before filing

- [ ] Probe on Windows what happens when the port handle is closed before
      the job's processes exit.
- [ ] Read how `struct job` holds `completion_port` on master (owning or
      not).
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/README.md`, `cyder-wineserver-add-completion-guard` entry.
- `docs/wineserver-teardown-hardening-cyder008.md`.
- Seen with MapleStory Classic when leaving the game.
