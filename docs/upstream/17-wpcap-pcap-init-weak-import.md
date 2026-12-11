# wpcap: DllMain calls pcap_init(), which is NULL on macOS before 12.1

Queue #17 · S4 · To: Wine Bugzilla · Component: wpcap · Ready to file once
the user has checked it (no runtime reproduction: no Mac below 12.1)

## Report text

**Environment.** Wine master `f62d10f7ac`, built for x86_64 with the macOS
27.2 SDK and `-mmacosx-version-min=10.15` (the floor in Wine's README).

`wpcap.dll` calls `pcap_init()` from `DllMain` on process attach (through
the `init` unix call, to set UTF-8 encoding). The macOS SDK marks
`pcap_init()` as available from macOS 12.1, so when Wine is built for an
older deployment target the call is linked as a weak import, which is NULL
on macOS 10.15 to 12.0. Any program that loads `wpcap.dll` there would jump
to address 0.

clang says so when the file is compiled for 10.15:

    dlls/wpcap/unixlib.c:249:12: warning: 'pcap_init' is only available on
    macOS 12.1 or newer [-Wunguarded-availability-new]

and the linked library imports `_pcap_init [weak-import] (from libpcap)`.

libpcap releases older than `pcap_init()` need no initialization, so
treating a missing function as success would match their behaviour.

**Not tested.** We have no Mac running 10.15–12.0, so the crash itself was
not observed; this report is from the compiler warning and the import table.

## Before filing

- [ ] The user reads the report and decides to file (no Windows-side
      question here).
- [ ] Clean-room checklist (plan, section 10): nothing Microsoft involved.

## Internal evidence (do not copy into the report)

- Checked 2026-12-10: compiled master's `dlls/wpcap/unixlib.c` against the
  master build tree with `-mmacosx-version-min=10.15
  -Wunguarded-availability`; `nm -m` shows the weak import. Bugzilla search
  "pcap_init": only bug 54795 (configure, closed invalid), unrelated.
- `patches/README.md`, `cyder-wpcap-pcap-init-availability` entry;
  `tests/test-wpcap-pcap-init-availability.sh`.
