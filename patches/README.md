# Engine patch set

Patch order for the CX26.3 / Wine 11.0 Cyder engine:

1. `a6-final-same-view-backing-sync.patch`
2. `wine-11.1-rtlwalkframechain-null-function.patch`
3. `cyder-ntdll-frame-walk-page-fault-guard.patch`
4. `cyder-wineserver-sock-reselect-pseudo-fd.patch`
5. `cyder-wineserver-poll-slot-guard.patch`
6. `cyder-wineserver-exit-diagnostics.patch`
7. `cyder-wineserver-fd-reselect-async-null-ops.patch`
8. `cyder-wineserver-sock-rebind-async-fd.patch`
9. `cyder-wineserver-async-terminate-null-fd.patch`
10. `cyder-wineserver-free-async-queue-null-fd.patch`
11. `cyder-wineserver-pipe-end-disconnect-null-fd.patch`
12. `cyder-wineserver-add-completion-guard.patch`
13. `cyder-wineserver-wake-up-hold-object.patch`
14. `cyder-ntdll-qdo-optnone-NtQueryDirectoryObject.patch`
15. `cyder-wineserver-macos-timezone-bias.patch`
16. `cyder-wineserver-registry-fsync.patch`
17. `cyder-winemac-hide-ime-only-klid.patch`
18. `cyder-winemac-gl-front-buffer-present.patch`
    - First apply `wine-win32u-preserve-flush-flags.patch` (b3c408b3), then
      `wine-win32u-no-present-on-context-bind.patch` (62da9c02).
    - Then apply `cyder-winemac-gl-profile.patch` (opt-in diagnostics).
19. `cyder-kernelbase-disk-free-space-fallback.patch`
20. `cyder-wined3d-gl-sm5-feature-level-11.patch`
21. `cyder-ntdll-native-ddraw-path.patch`
22. `cyder-ntdll-mono-gs-last-error.patch`
23. `cyder-wpcap-pcap-init-availability.patch`
24. `maplestory-cx26-message-wait-handoff.patch`
25. `maplestory-cx26-kernelbase-charprev-null.patch`
26. `maplestory-cx26-win32u-spi-sticky-filter-keys.patch`
27. `maplestory-cx26-core.patch`
28. `maplestory-cx26-window-resizable-flag.patch`
29. `maplestory-cx26-tmp-module-name.patch`
30. `maplestory-cx26-dbghelp-dwarf-guard.patch`
31. `maplestory-cx26-d3d11-shared-texture-test.patch`
32. `maplestory-cx26-d3dmetal-legacy-surface.patch`
33. `maplestory-cx26-plain-metal-layer.patch`
34. `maplestory-cx26-d3d11-full-clear.patch`
35. `maplestory-cx26-dxgi-shared-handle.patch`
36. `maplestory-cx26-texture-user-memory-reload.patch`
37. `maplestory-cx26-blackxchg-foreground.patch`
38. `maplestory-cx26-fullscreen-restore.patch`
39. `maplestory-cx26-no-sched-yield.patch`
40. `maplestory-cx26-file-cache-adaptive.patch`
41. `maplestory-cx26-file-cache-capacity.patch`
42. `maplestory-cx26-wz-readahead.patch`
43. `maplestory-cx26-wz-lazy-position.patch`
44. `maplestory-cx26-wz-prefetch.patch`
45. `maplestory-cx26-io-ring.patch`
46. `maplestory-cx26-io-ring-arm.patch`
47. `maplestory-cx26-io-summary.patch`
48. `maplestory-cx26-io-timeline.patch`
49. `maplestory-cx26-io-cache-stats.patch`
50. `maplestory-cx26-section-map-summary.patch`

`w1-win32u-vulkan-soname.patch` is not part of the default patch set. It is a
special-case build-only fallback for CX26 source trees where `win32u/vulkan.c`
still compiles while `SONAME_LIBVULKAN` is absent from `config.h`; request it
explicitly with `--vulkan-soname-fallback`. It does not make D3DMetal load Vulkan
at runtime.

The `win32u` message-wait handoff is enabled for every CX26 build. The GE-Proton
MapleStory launch fixes `maplestory-cx26-kernelbase-charprev-null.patch`
(Wine bug 59926: `CharPrevA`／`CharPrevExA` must not dereference a NULL `start`)
and `maplestory-cx26-win32u-spi-sticky-filter-keys.patch` (Wine bug 59927:
`SPI_SETSTICKYKEYS`／`SPI_SETFILTERKEYS` return success via `WINE_SPI_WARN`) are
also applied for every CX26 build — they are Windows-contract corrections, not
MapleStory-only branches. See
[`docs/maplestory-ge-proton-compatibility-delta.zh-TW.md`](../docs/maplestory-ge-proton-compatibility-delta.zh-TW.md).
The remaining MapleStory entries are enabled by `scripts/build-wine.sh
--maplestory`; the `no-sched-yield` patch itself only changes behavior for
`MapleStory.exe` and leaves other process images on the normal scheduler path. These are compatibility
changes in the Wine/D3D11/macOS paths and do not select a graphics backend. The
primary target is D3DMetal, matching the CX25 OEM runtime; MoltenVK capability /
feature-level checks belong only to a separate DXVK validation run. The
shared-texture and ClearView entries remain one functional group because the
CX25 bisect showed that splitting them produces a partially rendered in-world
state.

`maplestory-cx26-file-cache-adaptive.patch` is the MapleStory-only WZ
read-ahead path for the first-use hitch observed under macOS translation. It
targets read-only `.wz` files, keeps requests larger than 4 KiB on
Wine's normal path, and adapts between 8 KiB and 32 KiB aligned windows after
observing sequential reads. The engine flag remains opt-in for raw Wine; the
Cyder app enables it by default only for MapleStory and exposes an Advanced
preference to disable it. The `CYDER_MAPLESTORY_IO_*` variables remain
diagnostic-only and are disabled in normal launches.
`maplestory-cx26-file-cache-capacity.patch` raises the adaptive cache table to
512 per-process entries without enabling any diagnostic counters. Measured
slot-capacity, no-cache control, and mmap A/B results are recorded in
[`docs/maplestory-cx26-wz-cache-experiments.zh-TW.md`](../docs/maplestory-cx26-wz-cache-experiments.zh-TW.md).

`maplestory-cx26-file-cache-fast-hit.patch` is Stage 0／1 of the small-read fast
path plan (research only). It is **not** in the production `--maplestory` apply
list or `config/engine-release.json` after 2026-09 playtest／ablation (no
material feel benefit vs complexity). With a manual apply and
`CYDER_MAPLESTORY_FILE_CACHE_FAST_HIT=1` it keeps a per-thread TLS copy of the
last adaptive window so repeated hits skip the global table scan, and it
performs read-ahead `pread` outside the cache mutex. With
`CYDER_MAPLESTORY_IO_CACHE_TIMING=1` it emits a compact process-exit
`CYDER_IO cache_timing` summary. See
[`docs/maplestory-cx26-small-read-fast-path-plan.zh-TW.md`](../docs/maplestory-cx26-small-read-fast-path-plan.zh-TW.md).

`maplestory-cx26-file-cache-hit-prewarm.patch` is the H2 opt-in hit-path
in-process prewarm (research only). It is **not** in the production
`--maplestory` apply list or `config/engine-release.json` after 2026-09-06
playtest／ablation／video review (no material first-hit benefit vs adaptive
cache alone). Host `CYDER_MAPLESTORY_PREWARM` remains a launcher experiment
only and is likewise not a next-engine product feature. Patch file kept for
repro. See
[`docs/maplestory-cx26-h2-file-cache-prewarm-spec.zh-TW.md`](../docs/maplestory-cx26-h2-file-cache-prewarm-spec.zh-TW.md)
and findings §5.3.

`maplestory-cx26-wz-readahead.patch` (2026-11, in the release stack since
Cyder014) adds
Windows-style read-ahead to the adaptive WZ cache. The first hit scans large
WZ files forward with 8–208 KiB gaps (`Sound/Sound_030.wz`,
`Etc/_Canvas/_Canvas_009.wz`); macOS only reads ahead for contiguous reads, so
each 8 KiB window fill waits for the SSD alone (~70 µs, ~370 ms per first hit).
With `CYDER_MAPLESTORY_READAHEAD=1`, once fills on a handle keep moving
forward (gaps ≤ 1 MiB, two in a row) it issues an asynchronous
`fcntl(F_RDADVISE)` for the next 2 MiB past a moving frontier, the way the NT
cache manager reads ahead. The engine keeps it off unless the variable is set;
Cyder sets it together with `CYDER_MAPLESTORY_FILE_CACHE` for MapleStory under
the single "MapleStory WZ read optimization" setting (on by default). It only
runs inside the adaptive cache's window fill, so it is inert when the cache is
off. Game test (2026-11-15, DXVK,
files evicted, one run): first-hit window fills 388 → 108 ms, longest frame
gap ~1 s → 291 ms. Measurements and the reasoning
are in CyderBits `docs/games/maplestory/stutter-test-plan.md`.

`maplestory-cx26-wz-lazy-position.patch` (2026-12) removes the host calls from
cached WZ reads. The first hit parses a WZ index with about 200,000 `ReadFile`
calls of a few bytes through the file pointer; each cache hit still cost two
host `lseek` calls (~270 ns each under Rosetta) and a walk over the 512 slots.
With `CYDER_MAPLESTORY_LAZY_POSITION=1` (needs `CYDER_MAPLESTORY_FILE_CACHE=1`)
the position of a cached read-only handle is kept in its cache entry and the
host fd is moved only when something else can see it: a read the cache does not
serve, `FileAllInformation`, `NtDuplicateObject`, an inheritable handle,
`wine_server_handle_to_fd`, or slot reuse. A small read that crosses an 8 KiB
window also starts a new window instead of bypassing the cache. The handle to
slot table is always on. The patch also adds the `NtClose` call that drops the
cache entry (the adaptive patch defines the function, but no patch called it, so
only trees with older leftovers had it). Not covered: another process duplicating the handle
and then using its file position. Cost per 4-byte read: 0.79 -> 0.24 us.

`maplestory-cx26-wz-prefetch.patch` (2026-12) removes the disk waits of the
first hit. The hit fills about 5,600 windows (46 MB) spread over 400 MB; the
read-ahead has to read 200-300 MB for them and the game still waits. With
`CYDER_MAPLESTORY_PREFETCH=/absolute/list/file` the engine records the 8 KiB
windows filled after loading ended (3 s below 100 fills/s) and, in the next run,
one background thread reads just those into the host page cache when loading
ends. macOS drops some of those pages within minutes when memory is short (109 of
4,111 after 140 s in the game), so the thread also locks them (`mlock`, the files
with the most listed windows first, at most 128 MB) until the game has read them,
and re-reads the rest every 30 s. The list holds offsets only,
tied to the size and modification time of each WZ file, at most 16,384 windows;
a changed file is learned again, so the first run after a game update has no
prefetch. Read-ahead is skipped for listed windows; if they turn out to have
been evicted the old read-ahead takes over for the rest of the process. The data
is never handed to the game, so a wrong list costs I/O, never wrong content. The thread has no
TEB and must not call Wine functions.

The following patches are development-only diagnostics and are not in the
release patch stack: `maplestory-cx26-io-ring.patch`,
`maplestory-cx26-io-ring-arm.patch`, `maplestory-cx26-io-summary.patch`,
`maplestory-cx26-io-timeline.patch`, `maplestory-cx26-io-cache-stats.patch`,
`maplestory-cx26-section-map-summary.patch`,
`maplestory-cx26-file-cache-fast-hit.patch`,
`maplestory-cx26-file-cache-hit-prewarm.patch` (H2), and the older Skill-pack
`maplestory-cx26-file-cache-prewarm*.patch` probes.

`maplestory-cx26-io-ring.patch` adds a separate, opt-in diagnostic ring buffer.
With `CYDER_MAPLESTORY_IO_RING=1`, it retains the latest 8192 regular-file
`NtReadFile`/host-read events in memory, including monotonic timestamps, offsets,
lengths, return values, durations, and paths. It emits the ring only through the
`+cyderio` channel during the Unix process termination path, so it does not write
one log line per read. The probe is intended for event-correlated experiments
and is disabled by default.

`maplestory-cx26-io-ring-arm.patch` adds a lower-noise phase control for that
probe. When `CYDER_MAPLESTORY_IO_RING_ARM_FILE` points to a file that does not
exist at startup, the ring stays disarmed and checks the file on the next
regular-file read. Creating the file arms and clears the ring, emitting a single
`CYDER_IO ring armed` marker per Wine process; after arming, the hot read path does not stat the
control file. With no arm-file variable, the original always-on ring behavior
is preserved. This lets a test load into a map first and capture WZ, graphics,
and other regular-file reads around a first attack without adding a background
thread to Wine.

`maplestory-cx26-io-summary.patch` adds a compact alternative for high-volume
captures. Set `CYDER_MAPLESTORY_IO_SUMMARY=1` (and optionally the same arm file)
to aggregate regular-file reads in memory by path instead of retaining every
event. At process termination it emits counts, bytes, host-read duration,
failure count, length buckets, offset range, sequential/nearby movement, and
first/last timestamps. The fixed 128-path table and summary output avoid the
ring-overflow and per-event log volume seen during the first-attack probe; raw
`CYDER_MAPLESTORY_IO_RING=1` remains available when exact tail events are needed.

`maplestory-cx26-io-timeline.patch` adds an optional 100 ms timeline to summary
mode. Set `CYDER_MAPLESTORY_IO_TIMELINE=1` to emit only non-empty buckets with
read counts, bytes, host duration, and failures. The timeline has 512 buckets
(about 51 seconds) and is reset by the arm file, so a first-attack run can show
the exact I/O burst without writing one line per read.

`maplestory-cx26-io-cache-stats.patch` adds an opt-in, arm-scoped view of the
adaptive WZ cache. Set `CYDER_MAPLESTORY_IO_CACHE_STATS=1` together with
`CYDER_MAPLESTORY_IO_SUMMARY=1`; it reports compact `CYDER_IO cache` lines with
cache hits, read-ahead fills, fill bytes, fill duration, fill failures, and
bypassed requests and `needs_close` skips per WZ path. Its compact decision
summary also separates cache attempts from `needs_close`, unregistered-handle,
and missing-offset skips. When an arm file is used, the telemetry counters
are reset at the arm boundary while already-filled cache windows remain warm,
so the result measures only the action under test without invalidating the
experiment. The mode is disabled unless summary mode is also enabled.

Set `CYDER_MAPLESTORY_FILE_CACHE_MMAP=1` only for the mmap-backed fill
experiment. It keeps the same cache/index behavior but sources each window from
an optional read-only mapping; it is disabled by default and is not a release
recommendation until the first-use hitch is re-tested.

`maplestory-cx26-section-map-summary.patch` is a low-overhead proof probe for
the mmap hypothesis. Set `CYDER_MAPLESTORY_IO_SECTION_MAP=1` to count regular
file section mappings and record whether the mapped file is a `.wz` resource.
It emits one aggregate line and one line per WZ path at process exit through
`+cyderio`; it does not log individual mappings or change the mapping path.

The older `maplestory-cx26-file-cache-prewarm*.patch` stack targeted Skill
packs and depended on the diagnostic io-ring arm path. It no longer applies
cleanly on the capacity／fast-hit tree and is kept only as historical
reference. New work uses `maplestory-cx26-file-cache-hit-prewarm.patch`.

CompatDB policy is no longer compiled into ntdll. `runtime/cxcompatdb/cxcompatdb.c`
builds as the open `cxcompatdb.so` loaded through CrossOver's existing loader
hook. The obsolete ntdll and executable-specific Steam patches have been removed;
incremental trees carrying them must be restored from a clean CrossOver source
archive before rebuilding.

`cyder-ntdll-mono-gs-last-error.patch` fixes `Marshal.GetLastWin32Error()` in Unity Mono
games on macOS. On macOS `%gs` is the host pthread TSD area, not the TEB;
CrossOver mirrors only `Self`, `ThreadLocalStoragePointer` and `Peb` there.
Unity Mono reads `TEB.LastErrorValue` inline as `mov r32, %gs:0x68`, both in
C code (for example `mono_marshal_set_last_error`) and in every P/Invoke
wrapper its JIT emits, so it got host TSD data (slot 13 is libc's `gmtime`
buffer) instead of the error, and managed file APIs threw (Cities: Skylines II
stopped at start-up with `IOException`). When a native `mono.dll` or
`mono-*.dll` is mapped on macOS, the PE loader rewrites each such read into a
call to a thunk that loads the value through `%gs:0x30` (the real TEB). Mono
also saves and restores the last error with `mov r32, %gs:0x68` stores; those
become calls to store thunks that write through the TEB, so the host `gmtime()`
pointer in that TSD slot is never overwritten. The loader also
redirects the JIT emitter (`emit_get_last_error`, matched by its body) to emit
the same TEB-based read. Writing the error into `%gs:0x68` instead was
rejected: it would corrupt the host `gmtime()` buffer pointer.
`CYDER_MONO_GS_LASTERROR=0` disables it. `WINEDEBUG=trace+module` logs the
number of rewritten sites.

`cyder-ntdll-native-ddraw-path.patch` adds `native-ddraw-path-v1` independently
of CompatDB. PE ntdll snapshots `CYDER_DDRAW_PATH` once before imports and
redirects only bare ddraw names to an absolute Windows ddraw.dll path. The
existing native/builtin load policy remains authoritative. No EXE filtering,
INI policy, registry mutation or child-context repair is introduced. Its stable
markers are `CYDER_NATIVE_DDRAW_PATH_V1`, the startup initialization call, and
the snapshot-based `find_dll_file` call. See `docs/native-ddraw-path.zh-TW.md`.

`cyder-wpcap-pcap-init-availability.patch` calls `pcap_init()` only on macOS 12.1 and later.
The SDK declares it from 12.1, so on the 10.15 floor it is a weak import and
an unguarded call would jump to NULL on older macOS. Earlier libpcap needs no
initialization, so the wrapper reports success there.
`tests/test-wpcap-pcap-init-availability.sh` compiles the patched wrapper at
the floor with availability warnings as errors.

`a6-final-same-view-backing-sync.patch` finalizes Retina/backing-size changes
on the same `NSView` before OpenGL presents again. It prevents the resize,
Alt+Enter, and minimize/restore black-screen path without forcing a view swap.

`wine-11.1-rtlwalkframechain-null-function.patch` is the minimal upstream
Wine 11.1–11.14 behavior backport: stop x86_64 frame walking when no runtime
function entry exists.

`cyder-ntdll-frame-walk-page-fault-guard.patch` is the narrowly scoped Cyder
addition for non-null but unreadable or concurrently invalidated unwind
metadata.

The two `cyder-wineserver-*` patches address a wineserver `abort()` that hangs
every client process in the prefix, observed as the game freezing while
entering a map:

    wineserver: server/fd.c:1665: set_fd_events: Assertion `poll_users[user] == fd' failed.

`cyder-wineserver-sock-reselect-pseudo-fd.patch` fixes the reachable cause.
An uninitialized socket still uses a pseudo-fd, whose `poll_index` is -1, so
`set_fd_events()` indexes `poll_users[-1]`. Upstream only guards the single
`sock_reselect_async()` call site; the ~30 remaining `sock_reselect()` callers
(including the `recv_socket`, `send_socket` and `socket_get_events` request
handlers) do not. Wine 2.0.1 still had an equivalent `sock->polling` guard
inside `sock_reselect()`; it was lost in the later socket rewrite.

`cyder-wineserver-poll-slot-guard.patch` is the containment layer: any stale or
missing poll slot reports one diagnostic line and skips instead of aborting.
This also covers the unrelated use-after-free path reported upstream in 2018
(<https://wine-devel.winehq.narkive.com/E13v3OXT>), which the sock.c fix cannot
address. Both are still unfixed in Wine 11.11 and have no Bugzilla entry.

`cyder-wineserver-exit-diagnostics.patch` is temporary diagnosis for silent
wineserver exits observed after the poll-slot work: SIGTERM/SIGINT/SIGHUP/SIGQUIT
handlers print `si_pid`/`si_uid` (and sender `path=` via `proc_pidpath` on
Apple), `main_loop` return dumps `active_users` and process counters, and the
stale-poll message is upgraded to `FATAL` with an immediate `fflush`. SIGSEGV
and SIGBUS handlers are installed unconditionally (not gated on
`core_dump_disabled()` / RLIMIT_CORE) so a crash still leaves `si_addr`/`si_code`
plus a `backtrace()` frame/symbol dump in the diag log before abort — even when
core dumps are enabled. An `atexit` breadcrumb records clean exits after the
master socket is up. Every diagnostic line is also appended to
`$WINEPREFIX/cyder-wineserver-diag.log` (via `config_dir_fd`) so a killed gzip
capture pipe cannot erase the death reason. Non-SEGV/BUS behavior otherwise
stays non-aborting.

`cyder-wineserver-fd-reselect-async-null-ops.patch` guards `fd_reselect_async()`
against a NULL `fd_ops` (or missing `reselect_async`) vtable. Confirmed SIGSEGV
at offset 0x58 (`si_addr=0x58`) on the path `sock_poll_event` →
`complete_async_poll` → `async_terminate` → `async_reselect` →
`fd_reselect_async`. Logs via `wineserver_diag_printf` (rate-limited) and returns
instead of aborting. Kept as a safety net after the proper rebind fix below.

`cyder-wineserver-sock-rebind-async-fd.patch` is the correctness fix for that
crash/livelock: `queue_async()` keeps a weak `async->fd`, but sock I/O asyncs
live on sock-local queues (`read_q`/`write_q`/`accept_q`/`connect_q`/`poll_q`/
`ifchange_q`), which `free_async_queue` only clears when the sock is destroyed.
`accept_into_socket` / `init_socket` used to `release_object(old fd)` and assign
a new fd without updating those weak pointers. The patch exports
`async_queue_rebind_fd()` and calls `sock_rebind_async_fds()` before releasing
the old fd so matching weak pointers become the new fd (still weak; no
grab/release). Soft-guards stay as belt-and-suspenders.

`cyder-wineserver-async-terminate-null-fd.patch` guards `async_terminate()` when
`async->fd` is already NULL (`free_async_queue` / pipe teardown). Without it,
`is_fd_overlapped(NULL)` SIGSEGVs (`si_addr=0`) on `STATUS_PIPE_BROKEN` wakeups.
Also exports `async_clear_weak_fd()` so `named_pipe.c` can clear opaque weak
pointers before terminate.

`cyder-wineserver-free-async-queue-null-fd.patch` guards `free_async_queue()` when
queued asyncs already have a NULL weak `async->fd`. Confirmed 2026-08-02: after
`pipe_end_disconnect` logged `null fd` and called `free_async_queue(&read_q)`,
unguarded `fd_get_completion(async->fd)` still SIGSEGVd (`si_addr=0`,
`pipe_end_disconnect+161`). Matches the safe pattern already used in
`add_async_completion`.

`cyder-wineserver-pipe-end-disconnect-null-fd.patch` guards
`pipe_end_disconnect()` when `pipe_end->fd` is NULL. Confirmed leave-game SIGSEGV
at `si_addr=0xf8` (`&fd->wait_q`) on `kill_process` → `handle_table_destroy` →
`pipe_end_destroy` → `pipe_end_disconnect` → `fd_async_wake_up`. Logs via
`wineserver_diag_printf` (rate-limited), skips `fd_async_wake_up` /
`set_fd_signaled`, and when fd is NULL uses `free_async_queue` instead of
`async_wake_up(STATUS_PIPE_BROKEN)` (which still hit null/dangling `async->fd`).
Also nulls weak `message->async->fd` before terminate and null-checks the peer fd
wake in `reselect_read_queue`.

`cyder-wineserver-add-completion-guard.patch` hardens `add_completion()` for
job teardown (`release_job_process` → `add_job_completion`) when
`job->completion_port` is a dangling pointer (`si_addr=0x18` / invalid wait).
Validates `completion_ops`, skips bad `completion_wait` entries, and logs via
`wineserver_diag_printf`.

`cyder-wineserver-wake-up-hold-object.patch` fixes a wineserver crash when a
Windows program is killed by a Unix signal (SIGTERM, force quit;
[issue #15](https://github.com/dspp779/cyder-wine-engine/issues/15)). The crash
showed as `SIGSEGV … event_sync_signal` under `main_loop`, with `si_addr` of
0x18, 0x1d or 0x47, and left Wine's system processes running with no server.
`wake_up()` walked `obj->wait_queue` without a reference to `obj`. Waking a
thread of the dying process fails with EPIPE, so `send_thread_wakeup()` calls
`kill_thread()`; the process's last thread then destroys its handle table, and
when one of those handles held the last reference to `obj`, `obj` was freed
while the loop still walked its queue (malloc stack logging: the 80-byte
`event_sync` is freed by `handle_table_destroy` ← `remove_process_thread` ←
`kill_thread` ← `send_thread_wakeup` ← `wake_thread` ← `wake_up`). The patch
holds `obj` for the loop. A non-empty queue proves `obj` is alive (each waiter
holds a reference), so an empty queue returns before the grab and an object
being destroyed is never resurrected. Upstream Wine 11 has the same loop.

`cyder-ntdll-qdo-optnone-NtQueryDirectoryObject.patch` is a **narrow bandage**
for the MapleStory Classic `grap-core64.aes` leave-game busy-loop that hammers
`NtQueryDirectoryObject` → `get_directory_entries(index=0)` on Wine’s virtual
HID mouse symlink (`VID_845E`). It marks only that function
`__attribute__((optnone))` under Clang so host `-O2` codegen cannot form the
livelock (same class as `-O0` / dead `fprintf` heisenbug bandages). **Not** a
semantic HID / directory-object fidelity fix. Evidence:
[`docs/grap-core-qdo-ab-findings.md`](../docs/grap-core-qdo-ab-findings.md).

`cyder-wineserver-macos-timezone-bias.patch` avoids `gmtime`/`localtime` on
macOS in `set_user_shared_data_time()`. Those libc calls initialize timezone
state on the wineserver hot path. Apple uses `gettimeofday` `tz_minuteswest`
at most once per second; other hosts keep the original libc bias. This is not
a process-lifetime cache, so DST can still refresh on the next second.

`cyder-wineserver-registry-fsync.patch` flushes and `fsync`s a registry branch
before `fclose` in `save_branch()`, so `user.reg` / `system.reg` are less
likely to stay in the libc buffer across an abnormal wineserver exit.

`cyder-winemac-gl-front-buffer-present.patch` backports upstream Wine b5ab3b15: winemac now handles
`GL_FLUSH_PRESENT` by flushing the NSOpenGLContext and calling
`client_surface_present`. Without it, OpenGL front-buffer rendering never reaches
the screen, so windowed DirectDraw games that also create a D3D device (wined3d
blits the primary surface into the GL front buffer) stay black. It retains A6's
conditional backing synchronization and guards a missing context during swap.
`tests/test-winemac-front-buffer.sh` compiles the actual flush/swap functions,
checks all flag combinations and presentation order, and verifies null-context
and pending/non-pending backing-sync behavior. GUI acceptance is still required
for BlueCG resize/fullscreen/minimize/restore and other GL consumers.

`cyder-winemac-hide-ime-only-klid.patch` stops encoding IME-only TIS sources as
KLID `0xe0000000`. `GetKeyboardLayoutNameW` otherwise leaks those values into
games that parse the layout id as a keyboard layout.

`cyder-kernelbase-disk-free-space-fallback.patch` retries `GetDiskFreeSpaceExW`
on a real mapped directory when `open_device_root` fails (typically `\\.\C:`
with `FILE_DIRECTORY_FILE`). It maps `\\.\X:` / `\\?\X:` to `X:\`, then the
current volume, then `windows_dir`, and returns those `NtQueryVolumeInformationFile`
sizes. If every open fails, the API still returns `FALSE`. It does not invent
capacity.

`cyder-wined3d-gl-sm5-feature-level-11.patch` adds the opt-in wined3d option
`CyderGLShaderModel5` (`WINE_D3D_CONFIG=renderer=gl,CyderGLShaderModel5=1`).
macOS OpenGL 4.1 lacks compute shaders, image load/store and atomic counters,
so the GL renderer stops at shader model 4 / feature level 10_1. Some D3D11
games (TMS MapleStory's `Gr2D_DX11.dll`) request only FL11_0 but draw with
plain SM5 vertex/pixel shaders. With the option set and GLSL 4.00 +
`ARB_gpu_shader5` present, the GLSL backend reports SM5 and the adapter
reports FL11_0. Compute dispatch remains a logged no-op. The patch also
replaces the integer `mix()` in `ftoi`/`ftou` with clamp/add/multiply when
`EXT_shader_integer_mix` is missing (Apple GL; CrossOver HACK 23019 dropped the
requirement), because those shaders otherwise fail to compile and their draws
are skipped (TMS skill effects). Likewise `deriv_rt[xy]_coarse/fine` fall back
to plain `dFdx`/`dFdy` when `ARB_derivative_control` (GL 4.5) is missing. This keeps the GL
path for Intel/NVIDIA/AMD Macs whose Metal lacks the 4-bit `B4G4R4A4` format
that DXVK/MoltenVK would need.

`cyder-ntdll-query-directory-object-trace.patch` remains for optional diagnosis
(`CYDER_QDO_TRACE=1`); copy also under `patches/experimental/`. It is **not**
in the default CX26 apply list (superseded by optnone). See
[`docs/grap-core-qdo-trace.md`](../docs/grap-core-qdo-trace.md).

### Idempotent apply markers

When a later patch rewrites an earlier hunk, `patch --reverse --dry-run` can fail
even though the feature is present. `scripts/build-wine.sh` then treats these
strings as “already applied”:

| Patch | Marker |
|-------|--------|
| `a6-final-same-view-backing-sync.patch` | `macdrv_finalize_window_backing_sync` (`cocoa_window.m`) |
| `wine-11.1-rtlwalkframechain-null-function.patch` | `if (!func) break;` (`signal_x86_64.c`) |
| `cyder-wineserver-poll-slot-guard.patch` | `stale poll slot` (`fd.c`) |
| `cyder-wineserver-exit-diagnostics.patch` | `wineserver_diag_printf` (`main.c`) |
| `cyder-wineserver-fd-reselect-async-null-ops.patch` | `fd_reselect_async: missing ops` (`fd.c`) |
| `cyder-wineserver-sock-rebind-async-fd.patch` | `cyder: sock_rebind_async_fds` (`sock.c`) |
| `cyder-wineserver-async-terminate-null-fd.patch` | `!async->fd || !is_fd_overlapped` (`async.c`) |
| `cyder-wineserver-free-async-queue-null-fd.patch` | `!async->completion && async->fd` (`async.c`) |
| `cyder-wineserver-pipe-end-disconnect-null-fd.patch` | `pipe_end_disconnect: null fd` (`named_pipe.c`) |
| `cyder-wineserver-add-completion-guard.patch` | `add_completion: invalid completion` (`completion.c`) |
| `cyder-wineserver-wake-up-hold-object.patch` | `cyder: wake_up holds obj` (`thread.c`) |
| `cyder-ntdll-query-directory-object-trace.patch` | `cyder QDO` (`dlls/ntdll/unix/sync.c`) — optional / not default |
| `cyder-ntdll-qdo-optnone-NtQueryDirectoryObject.patch` | `cyder QDO optnone` (`dlls/ntdll/unix/sync.c`) |
| `cyder-wineserver-macos-timezone-bias.patch` | `get_timezone_bias` (`server/fd.c`) |
| `cyder-wineserver-registry-fsync.patch` | `fsync( fileno( f ) )` (`server/registry.c`) |
| `cyder-winemac-gl-front-buffer-present.patch` | Both reverse hunks, with zero fuzz (`opengl.c`); no single marker |
| `cyder-winemac-hide-ime-only-klid.patch` | `leaks IME-only HKLs` (`dlls/winemac.drv/keyboard.c`) |
| `cyder-winemac-gl-front-buffer-present.patch` | `if (flags & GL_FLUSH_PRESENT)` (`dlls/winemac.drv/opengl.c`) |
| `cyder-kernelbase-disk-free-space-fallback.patch` | `retry a real mapped volume instead of inventing free space` (`dlls/kernelbase/volume.c`) |
| `cyder-wined3d-gl-sm5-feature-level-11.patch` | `CyderGLShaderModel5` (`dlls/wined3d/wined3d_main.c`) |
| `cyder-ntdll-native-ddraw-path.patch` | `CYDER_NATIVE_DDRAW_PATH_V1` (`dlls/ntdll/loader.c`) |
| `cyder-ntdll-mono-gs-last-error.patch` | `cyder: mono gs LastErrorValue` (`dlls/ntdll/loader.c`) |
| `cyder-wpcap-pcap-init-availability.patch` | `pcap_init() is macOS 12.1+` (`dlls/wpcap/unixlib.c`) |
| `maplestory-cx26-message-wait-handoff.patch` | `MapleStoryPort: preserve one driver wait result` (`dlls/win32u/message.c`) |
| `maplestory-cx26-kernelbase-charprev-null.patch` | `MapleStoryPort: CharPrev NULL start` (`dlls/kernelbase/string.c`) |
| `maplestory-cx26-win32u-spi-sticky-filter-keys.patch` | `MapleStoryPort: SPI sticky/filter success` (`dlls/win32u/sysparams.c`) |
| `maplestory-cx26-no-sched-yield.patch` | `if (is_maplestory_process()) return STATUS_NO_YIELD_PERFORMED;` (`dlls/ntdll/unix/sync.c`) |
| `maplestory-cx26-file-cache-adaptive.patch` | `CYDER_MAPLESTORY_FILE_CACHE_MIN_WINDOW` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-file-cache-capacity.patch` | `CYDER_MAPLESTORY_FILE_CACHE_SLOTS 512` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-wz-readahead.patch` | `CYDER_MAPLESTORY_READAHEAD_CHUNK` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-wz-lazy-position.patch` | `cyder_maplestory_lazy_position_enabled` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-wz-prefetch.patch` | `CYDER_MAPLESTORY_PREFETCH_WINDOW` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-file-cache-fast-hit.patch` | `CYDER_MAPLESTORY_FILE_CACHE_FAST_HIT_MARKER` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-file-cache-hit-prewarm.patch` | `CYDER_MAPLESTORY_FILE_CACHE_HIT_PREWARM_MARKER` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-io-cache-stats.patch` | `CYDER_MAPLESTORY_IO_CACHE_STATS` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-section-map-summary.patch` | `CYDER_MAPLESTORY_SECTION_MAP_PATH` (`dlls/ntdll/unix/virtual.c`) |
| `maplestory-cx26-file-cache-prewarm.patch` (obsolete Skill probe) | `CYDER_MAPLESTORY_FILE_CACHE_PREWARM_IN_PROCESS` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-file-cache-prewarm-followup.patch` (obsolete) | `CYDER_IO ring disarmed` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-file-cache-prewarm-host-path.patch` (obsolete) | `CYDER_IO prewarm item mode=host-path` (`dlls/ntdll/unix/file.c`) |
| `maplestory-cx26-file-cache-prewarm-deferred-start.patch` (obsolete) | `cyder_maplestory_file_cache_prewarm_requested` (`dlls/ntdll/unix/file.c`) |

New patches that may be amended in place should include a unique marker and a
matching detection branch. Operational steps:
[`docs/incremental-build-and-patches.md`](../docs/incremental-build-and-patches.md).

`obsolete/cyder-ntdll-frame-walk-guard.patch` is retained only to migrate an
incremental Cyder006 source tree. It is removed before the two replacement
patches are applied.

The frame-walk and wineserver patches apply to this CX26-only tree. CX25
source builds are retired.

## MoltenVK (graphics stack, not Wine patch order)

Applied under `$MOLTENVK_SRC` via
`scripts/rebuild-moltenvk-cyder-patches.sh --apply-patches` (capability, present
and legacy-GPU MSL cap; timeline-wait is **not** applied to the real):

| Patch | Intent |
|-------|--------|
| `cyder-moltenvk-crossover-capability-hacks.patch` | Port the three CrossOver DXVK compatibility advertisements (`geometryShader`, `pipelineStatisticsQuery`, `shaderCullDistance`) required for the D3D10/11 feature-level probe to reach 10_x/11_1. It deliberately does not fake `VK_EXT_transform_feedback` or the AMD bitwise-not compiler workaround. |
| `cyder-moltenvk-present-autoreleasepool.patch` | Drain `@autoreleasepool` on Metal present / presented-handler threads. |
| `cyder-moltenvk-legacy-gpu-msl-cap.patch` | Cap MSL at 2.4 on macOS GPUs below GPU Family Mac 2 (e.g. NVIDIA Kepler on macOS 13+ via OpenCore Legacy Patcher). Their Metal 2.x-era backend rejects `-std=metal3.2` and crashes `MTLCompilerService` (`GeForceAIRPlugin`) on some MSL 3.x shaders, which hangs DXVK pipeline creation. Supported Macs on macOS 13+ are all Mac 2 or Apple family and are unaffected. |
| `cyder-moltenvk-timeline-wait-poll.patch` | **Retained for reference / optional local experiments.** Dual-variant engines deliver the equivalent host-wait fix via `tools/cyder-mvk-timeline-wait-poll/` as `libMoltenVK.dylib` (shim) over versioned `.real` dylibs — do not bake this into the 1.4.2 real. |

The default graphics build is pinned to upstream MoltenVK **1.4.2** by
`scripts/ensure-moltenvk-source.sh` (SHA-256 is checked before extraction). The
1.4.2 real may declare minos 12.0; product floor for other host Mach-O remains
macOS 10.15. `MOLTENVK_SOURCE=crossover-foss` builds the CrossOver FOSS tree for comparison
only (its legacy real no longer ships); `custom` requires an explicit `MOLTENVK_SRC`.

CrossOver's other capability changes were reviewed but are not silently copied
into the 1.4.2 tree:

- The AMD `bitwiseNotCausesICE` flag is coupled to a CrossOver-only
  SPIRV-Cross `bitwise_not_causes_ice` option. Upstream MoltenVK and its
  pinned SPIRV-Cross revision do not define that option, so porting only the
  flag would not change generated MSL. It needs a separate SPIRV-Cross patch
  and AMD shader regression tests.
- CrossOver's `VK_EXT_transform_feedback` advertisement and no-op/stub entry
  points are not ported. They would advertise incomplete behavior and are not
  part of DXVK 2.7.1's required feature set.
- The ANGLE engine ID/synchronization path, texel-alignment emulation, and
  macOS 26 AMD concurrent-compilation guard are separate CrossOver behavior;
  they are not needed to solve the DXVK feature-level failure.

Markers: `Cyder: Metal scheduled-handler threads` (`MVKImage.mm`) and
`Cyder: GPUs below GPU Family Mac 2` (`MVKDevice.mm`) on the real;
wait-poll shim marker `cyder-moltenvk-timeline-wait-poll` on `libMoltenVK.dylib`.

The current engine ships:

```text
libMoltenVK-1.4.2.dylib                  # real
libMoltenVK.real.dylib -> libMoltenVK-1.4.2.dylib
libMoltenVK.dylib                        # wait-poll shim
```

For local development, build/install the re-export shim with Apple clang:

```bash
bash tools/cyder-mvk-timeline-wait-poll/install-shim.sh --install-runtime
```

Undo with `--undo --install-runtime`.

The former App-side RC overlay is retained only as historical documentation:
[`docs/moltenvk-timeline-wait-poll-app-overlay.md`](../docs/moltenvk-timeline-wait-poll-app-overlay.md).

## Full client visible rectangle

`wine-win32u-full-client-visible-rect.patch` backports Alexandre Julliard's
Wine commit 6cfa941df3f385ab025aa2c458753c017aa49ccc (2026-10-07), after
the disk-space fallback and before the MapleStory stack. If decoration
clipping excludes any client edge, get_visible_rect returns the full window
rectangle. This addresses frameless/CEF window geometry, not fullscreen
swapchain retirement or Steam authentication. The unchanged hunk has no later
overlap; forward/reverse patch checks provide idempotence.
Source: https://github.com/wine-mirror/wine/commit/6cfa941df3f385ab025aa2c458753c017aa49ccc
GUI and game acceptance are still required; see the upstream CS2 audit in docs.

`wine-winemac-initialize-style-masks.patch` backports Jactry Zeng's
48e2d50404d0b67f30cf0a149df361f4d50eac64 before the visible-rect fix. It
initializes both output masks, retaining the CX Quicken early return. This
prevents uninitialized extended-style bits affecting decoration calculations.
The independent hunk uses forward/reverse idempotence checks.

## Context binding must not present a frame

`wine-win32u-no-present-on-context-bind.patch` backports upstream
62da9c02a7b349e10601e4e2430ed824c1a074fe (Wine 11.3), before the b5ab3b15
winemac present backport (Wine 11.4). CX26 still sent GL_FLUSH_PRESENT while
binding a new drawable; after b5ab3b15 that notification invokes native
NSOpenGLContext.flushBuffer before an application frame exists. Keep the
binding synchronization but pass flags=0, matching the upstream predecessor.

A separate diagnostic engine retaining A6, the original present backport and
flushBuffer, with only this one-line win32u fix, restores BlueCG HD mode 1
loading/login. This supersedes the earlier no-buffer-swap workaround, which
also avoided startup black but removed legitimate presentation behavior.
That patch remains under `obsolete/` only for incremental-tree migration;
build-wine removes it when its marker is found and restores upstream flush.

Tests compile the actual context_sync_drawables function and cover same/split
read/draw bindings, current-context reuse, failed binding, no premature present,
patch idempotence/round-trip and legacy-workaround migration. The winemac tests
retain all 32 real flag combinations and native flush-before-present behavior.
The manifest writer reads the canonical ordered release config.
See `docs/upstream-wine-11/bluecg-a6-present-regression.md` for evidence/limits.

`wine-win32u-preserve-flush-flags.patch` backports Wine b3c408b3 (11.3),
before the context-bind and winemac presentation patches. Interval updates OR
`GL_FLUSH_INTERVAL` into the existing flags, preserving simultaneous PRESENT,
UPDATED, FINISHED and FORCE_SWAP notifications. The regression compiles the
actual patched function and covers every flag combination, changed/unchanged
intervals, updated surfaces and non-window drawables, plus patch round-trip.

`cyder-winemac-gl-profile.patch` follows the front-buffer patch. `CYDER_GL_PROFILE=1`
enables bounded per-context wall-time aggregates, every five seconds and at context
destruction. It preserves flush/swap/present ordering, A6 and NULL handling. Disabled
contexts perform no clock reads or log output. The build safely reverse-checks and
unwinds all profiler hunks before overlapping A6/present application and restores
profiling afterward; partial trees fail closed. See the profiling guide in docs.

`cyder-winemac-surface-profile.patch` follows GL profiling and adds opt-in
`CYDER_SURFACE_PROFILE=1` GDI submission counts, wall time and 1 ms interval
histograms. Five-second reports and destruction tails are bounded, disabled
surfaces have no allocation/clocks, and no drawing policy changes. These are
submission intervals, not display/GPU completion or logical game frames.

`wine-winemac-hide-client-view-on-gdi-flush.patch` backports upstream 1a1d1f3f.
After a D3D/OpenGL client surface has presented, switching the same window to
GDI must hide the previous client view; otherwise stale GL content can occlude
the newly drawn GDI image. Apply before GDI profiling; both patches remain
independently reversible. This fixes a b5ab3b15 presentation regression, not
flush cost. The regression compiles the actual flush body and covers missing
window data, NULL/non-NULL views and shape updates.

`cyder-winemac-reattach-hidden-gl-client-view.patch` completes the return to GL
after GDI hides a previously presented client view. A replacement context must
attach before its first drawing commands; waiting for viewWillDraw discards
that first frame. Only realized, nonempty, previously used hidden views get
the exception. First-use, unrealized, empty and clipped views remain deferred.
The actual Cocoa method is exercised with Foundation mocks and a visible
GL-red → GDI-green → recreated-GL-blue control verifies first-frame behavior.

### Native fullscreen: missing window-server ordering anchor

`cyder-winemac-missing-order-anchor.patch` follows the Cocoa client-view patches.
A sibling can be absent from `windowNumbersWithOptions:` during a native
fullscreen transition. The old `order:childWindow:relativeTo:` inserted at
`NSNotFound`, throwing `NSRangeException` from the run-loop request drain.
The fallback reorders known siblings using Cocoa's back-to-front child list;
normal snapshot ordering is unchanged and unknown children are not attached.
`tests/test-winemac-missing-order-anchor.sh` executes the actual Objective-C
method before/after application, exercises above/below, missing/self/unknown
anchors, and verifies patch reversal. Marker: `Use Cocoa's back-to-front child`.

### Accessibility restore after iconic style changes

`cyder-winemac-ax-unminimize.patch` follows the ordering fix. On macOS 27,
Win32's iconic geometry can clear the Cocoa Miniaturizable style; AppKit then
accepts AXMinimized=false without calling `deminiaturize:`. WineWindow explicitly
uses its existing native restore/notification path when AX requests restoration
of an actually miniaturized window. Minimize and already-restored requests still
delegate to AppKit. No renderer, game settings or driver ABI changes.
`tests/test-winemac-ax-unminimize.sh` compiles the actual added method, checks
delegation and restored/hidden/minimize-policy cases, and applies through the
production helper twice before a patch round-trip. Marker:
`Explicit AX unminimize uses Cocoa's restore path`.
