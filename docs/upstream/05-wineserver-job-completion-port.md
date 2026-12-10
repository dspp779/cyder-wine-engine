# wineserver: crash in add_completion() on job teardown

Queue #5 · S1 · To: Wine Bugzilla · Component: wineserver ·
**Held: not reproduced on master; our stated cause does not match master's code** ·
Checked 2026-12-10

## Result

- **Code on master:** `set_job_completion_port` takes a reference on the
  completion object (`get_completion_obj()`), and `job_destroy()` releases
  it. So "the job keeps a dangling port" (our patch's comment) is not
  supported by the code; CrossOver's version matches master here.
- **Run on master:** `repro/teardown-pipe-job.c` (job with a completion port
  whose handle is closed, child killed in the job) ran 20 rounds without a
  crash.
- **A better lead:** `add_completion()` walks `completion->wait_queue` with
  a plain `LIST_FOR_EACH_ENTRY` and calls `wake_up()` inside. That is the
  same shape as #1 (waking a dying thread can free things mid-walk), and our
  guard also switched that loop to the `_SAFE` variant. The crash may belong
  to #1 rather than to job ownership.

**Do not file.** Fold into #1: if #1 reproduces, check whether
`add_completion()`'s loop is a second site of the same bug.

## Internal evidence

- `patches/cyder-wineserver-add-completion-guard.patch`;
  `docs/wineserver-teardown-hardening-cyder008.md`.
- Master `server/process.c` (`set_job_completion_port`, `job_destroy`),
  `server/completion.c` (`add_completion`).
