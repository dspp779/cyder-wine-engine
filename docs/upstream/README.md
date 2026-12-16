# Upstream report drafts

One draft per finding in the report queue of
[`../upstream-contribution-plan.md`](../upstream-contribution-plan.md)
(section 3), in filing order. Status is tracked on the
[status dashboard](https://claude.ai/artifact/CcNqspoGSWJHUBW9jhCjpP).

**Nothing here has been filed.** Ready for the user to read and file: #2,
#3, #11 (Wine), #15 (MoltenVK), #17 (Wine). Everything else is held, already
reported elsewhere, or not an upstream bug; each draft says why.

Reproductions ran on stock Wine master `f62d10f7ac` (wine-12.0-rc1-28),
built x86_64 with the project toolchain but no Cyder patches, on macOS
27.2.1 / Apple M4 under Rosetta 2. Every draft is a starting point: its
"Before filing" list must be done, and the clean-room checklist (plan,
section 10) ticked, before the user files it.

Rules for every draft:

- Wine and DXMT reports describe the root cause **in prose**. No patch, diff
  or quoted patched code, and no code attachment.
- Evidence comes from builtin Wine DLLs or the program's own code, never from
  native Microsoft DLLs.
- The report text says what was tested on **upstream Wine master**. Our
  results on the CrossOver-based engine go in as background, labelled as such.
- No account names, tokens, OTPs or local paths in report text.
- Drafts are English. "Internal evidence" sections point to our own files and
  are not copied into a report.

| # | Draft | Sev. | To | Status (2026-12-10) |
|---|---|---|---|---|
| 1 | [wineserver-wake-up-use-after-free](01-wineserver-wake-up-use-after-free.md) | S1 | Wine | Held: 0/20 on master (M4); retry on Intel |
| 2 | [wineserver-sock-reselect-pseudo-fd](02-wineserver-sock-reselect-pseudo-fd.md) | S1 | Wine | **Reproduced on master** |
| 3 | [wineserver-sock-dangling-async-fd](03-wineserver-sock-dangling-async-fd.md) | S1 | Wine | **Reproduced on master** |
| 4 | [wineserver-pipe-teardown-null-fd](04-wineserver-pipe-teardown-null-fd.md) | S1 | Wine | Held: not reproduced, cause unknown |
| 5 | [wineserver-job-completion-port](05-wineserver-job-completion-port.md) | S1 | Wine | Held: fold into #1 |
| 6 | [ntdll-frame-walk-unreadable-unwind](06-ntdll-frame-walk-unreadable-unwind.md) | S2 | Wine | Held: Rosetta blocks the test; needs Windows result |
| 7 | [ntdll-unity-mono-last-error](07-ntdll-unity-mono-last-error.md) | S2 | CodeWeavers, if at all | Not a Wine bug (CrossOver only) |
| 8 | [win32u-message-wait-handoff](08-win32u-message-wait-handoff.md) | S2 | Wine | Already bug 60482 |
| 9 | [winemac-retina-backing-resize](09-winemac-retina-backing-resize.md) | S2 | Wine or CodeWeavers | Held: needs a watched run |
| 10 | [winemac-child-order-nsrangeexception](10-winemac-child-order-nsrangeexception.md) | S2 | Wine | Held: code confirmed; needs a run |
| 11 | [d3d11-clearview-stub](11-d3d11-clearview-stub.md) | S3 | Wine | **Reproduced on master** |
| 12 | [wined3d-glsl-apple-gl](12-wined3d-glsl-apple-gl.md) | S3 | CodeWeavers, if at all | Not a Wine bug (CrossOver only) |
| 13 | [winemac-gl-first-frame-after-gdi](13-winemac-gl-first-frame-after-gdi.md) | S3 | Wine | Held: run inconclusive |
| 14 | [winemac-ax-unminimize](14-winemac-ax-unminimize.md) | S3 | Wine | Held: needs AX permission |
| 15 | [moltenvk-timeline-wait-port-leak](15-moltenvk-timeline-wait-port-leak.md) | S3 | MoltenVK | **Reproduced** (Metal, macOS 27) |
| 16 | [moltenvk-present-autoreleasepool](16-moltenvk-present-autoreleasepool.md) | S3 | MoltenVK | Held: no measurement |
| 17 | [wpcap-pcap-init-weak-import](17-wpcap-pcap-init-weak-import.md) | S4 | Wine | Confirmed by compiler and imports |
| 18 | [moltenvk-legacy-gpu-msl](18-moltenvk-legacy-gpu-msl.md) | S4 | MoltenVK #2603 | Dropped: already covered |

## Reproducers

`repro/` holds the research programs used for the drafts. They are ours
(written with LLM help), so they are **not** offered to Wine as tests or
attachments; a report describes the steps instead.

| File | For |
|---|---|
| `afd-poll-uninit.c` | #2 |
| `afd-accept-poll.c` | #3 |
| `teardown-pipe-job.c` | #4, #5 |
| `gs-lasterror.c` | #7 |
| `msgwait-invalid-handle.c` | #8 |
| `d3d11-clearview.c` | #11 |
| `gl-gdi-gl.c`, `winid.swift` | #13 |
| `moltenvk-port-leak/` (program + README) | #15 (native, not Wine) |
| `run-master.sh`, `run-sigterm.sh` | Run a program on an upstream build: fresh prefix per name, records version, wineserver and prefix, watchdog, stops the system processes it started. Set `WINE_BUILD`, `REPRO_OUT`, optional `DYLD_LIBS`, `PERSIST=1`, `MallocScribble=1`. #1 uses `run-sigterm.sh`. |

Build the Windows programs with the llvm-mingw toolchain in `build/`
(`x86_64-w64-mingw32-gcc`; each file's header has the line).

## Template

```markdown
# <Bugzilla summary: component: what goes wrong (program that shows it)>

Queue #N · S? · To: <project> · Component: <component> · Draft, not filed

## Report text

**Environment.** Wine <master SHA>, macOS <version>, <Mac model, CPU>.

<One paragraph: the problem in Windows/API terms.>

**Steps to reproduce.** <Standalone program or free program, on master.>

**Expected (Windows).** <…>  **Actual.** <…>

**Analysis.** <Call chain in one line; the faulty assumption in prose.>

**Not known.** <…>

## Before filing

- [ ] <specific open work>
- [ ] Clean-room checklist (plan, section 10)

## Internal evidence (do not copy into the report)

- <our docs, logs, patch file>
```
