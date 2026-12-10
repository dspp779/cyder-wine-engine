# wpcap: pcap_init() called unconditionally crashes on macOS before 12.1

Queue #17 · S4 · To: Wine Bugzilla · Component: wpcap · Draft, not filed ·
Only if Wine supports macOS older than 12.1

## Report text

**Environment.** Wine master `<SHA>` built with a macOS SDK that declares
`pcap_init()`, run on macOS `<older than 12.1>`.

`dlls/wpcap/unixlib.c` calls `pcap_init()` unconditionally. The macOS SDK
declares it as available from macOS 12.1, so a build that targets an older
macOS links it as a weak import, which is NULL on older systems. Any program
that loads `wpcap` there jumps to NULL. libpcap before `pcap_init()` existed
needs no initialization, so the wrapper could report success when the
function is missing.

**Steps to reproduce.** Build master with a deployment target below 12.1,
run a program that loads `wpcap.dll` on such a macOS.

**Not known.** Whether this matters: it depends on Wine's supported macOS
floor.

## Before filing

- [ ] Find Wine's supported minimum macOS version (configure checks,
      release notes). If it is 12.1 or later, drop this item.
- [ ] Reproduce on that floor.
- [ ] Clean-room checklist (plan, section 10).

## Internal evidence (do not copy into the report)

- `patches/README.md`, `cyder-wpcap-pcap-init-availability` entry, and
  `tests/test-wpcap-pcap-init-availability.sh`.
- Found by the engine's weak-import scan, not by a program.
