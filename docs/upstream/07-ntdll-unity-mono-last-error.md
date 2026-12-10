# ntdll: Unity Mono gets the wrong GetLastError value on macOS because it reads the TEB through %gs

Queue #7 · S2 · To: Wine Bugzilla, or CodeWeavers if CrossOver-only ·
Component: ntdll · Draft, not filed

## Report text

**Environment.** Wine master `<SHA>`, macOS `<version>`, `<Mac model, CPU>`.

Unity games that use Mono read `TEB.LastErrorValue` directly as
`%gs:0x68`, both in Mono's C code and in every P/Invoke wrapper its JIT
emits. On macOS, `%gs` points at the host pthread thread-specific data, not
the TEB; Wine mirrors only a few TEB fields there (`Self`,
`ThreadLocalStoragePointer`, `Peb`). So `Marshal.GetLastWin32Error()`
returns unrelated host data (slot 13 is libc's `gmtime` buffer), and
managed file APIs throw.

**Steps to reproduce.** `<a small Unity Mono test, or the free Mono runtime
build that uses the same inline TEB access, calling a Win32 API that sets
an error and reading Marshal.GetLastWin32Error(); to be found>`.
Seen with Cities: Skylines II, which stops at start-up with an
`IOException`.

**Expected.** `GetLastWin32Error()` returns the Win32 error the API set.

**Actual.** It returns a host value; file APIs fail.

**Not known.** Whether upstream Wine's macOS `%gs` setup differs from
CrossOver's (if upstream already points `%gs` at the TEB, this is a
CrossOver report). Whether Wine wants to handle this at all, since the
program assumes the Windows `%gs` layout.

## Before filing

- [ ] Check how upstream master sets up `%gs` on macOS x86_64. If the TEB is
      reachable at `%gs:0x68` upstream, send this to CodeWeavers instead.
- [ ] Find a free reproducer; a paid game alone is not enough.
- [ ] Describe the problem only. Our fix rewrites Mono's machine code at
      load time; leave it out of the report entirely.
- [ ] Clean-room checklist (plan, section 10). Mono is open source, so
      reading its code is allowed.

## Internal evidence (do not copy into the report)

- `patches/README.md`, `cyder-ntdll-mono-gs-last-error` entry.
- CyderBits `docs/games/` notes for Cities: Skylines II.
