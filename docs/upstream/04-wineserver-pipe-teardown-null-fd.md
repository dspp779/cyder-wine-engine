# wineserver: NULL fd dereferences while tearing down named pipes of a killed process

Queue #4 · S1 · To: Wine Bugzilla · Component: wineserver ·
**Held: not reproduced on master; root cause unknown** · Checked 2026-12-10

## Result

`repro/teardown-pipe-job.c` connects a named pipe to a child process with
overlapped reads pending on both ends (the child also in a job with a
completion port), then `TerminateProcess`es the child; 20 rounds. On master
(M4, Rosetta, `MallocScribble=1`, persistent server) all 20 rounds finished
and the server stayed up.

Our three crash signatures (`pipe_end_disconnect` at 0xf8,
`async_terminate`/`is_fd_overlapped(NULL)`, `free_async_queue` at 0) came
from MapleStory Classic leaving the game, often with `wineserver -k`. We
never found why `pipe_end->fd` or `async->fd` was NULL.

**Do not file.** Possible next step: since #3 shows a real lifetime bug in
socket asyncs on master, re-check whether these pipe crashes were the same
class (an async outliving the fd/queue it was created for). Retry with
`wineserver -k` during pending pipe I/O before giving up.

## Internal evidence

- `repro/teardown-pipe-job.c`; `patches/README.md` entries for
  `cyder-wineserver-pipe-end-disconnect-null-fd`,
  `cyder-wineserver-async-terminate-null-fd`,
  `cyder-wineserver-free-async-queue-null-fd`;
  `docs/wineserver-teardown-hardening-cyder008.md`.
- Bugzilla search "pipe_end_disconnect": nothing.
