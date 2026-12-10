# Upstream report drafts

One draft per finding in the report queue of
[`../upstream-contribution-plan.md`](../upstream-contribution-plan.md)
(section 3), in filing order. Status is tracked on the
[status dashboard](https://claude.ai/artifact/CcNqspoGSWJHUBW9jhCjpP).

**Nothing here has been filed.** Every draft is a starting point: its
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

| # | Draft | Sev. | To |
|---|---|---|---|
| 1 | [wineserver-wake-up-use-after-free](01-wineserver-wake-up-use-after-free.md) | S1 | Wine |
| 2 | [wineserver-sock-reselect-pseudo-fd](02-wineserver-sock-reselect-pseudo-fd.md) | S1 | Wine |
| 3 | [wineserver-sock-dangling-async-fd](03-wineserver-sock-dangling-async-fd.md) | S1 | Wine |
| 4 | [wineserver-pipe-teardown-null-fd](04-wineserver-pipe-teardown-null-fd.md) | S1 | Wine |
| 5 | [wineserver-job-completion-port](05-wineserver-job-completion-port.md) | S1 | Wine |
| 6 | [ntdll-frame-walk-unreadable-unwind](06-ntdll-frame-walk-unreadable-unwind.md) | S2 | Wine |
| 7 | [ntdll-unity-mono-last-error](07-ntdll-unity-mono-last-error.md) | S2 | Wine or CodeWeavers |
| 8 | [win32u-message-wait-handoff](08-win32u-message-wait-handoff.md) | S2 | Wine |
| 9 | [winemac-retina-backing-resize](09-winemac-retina-backing-resize.md) | S2 | Wine or CodeWeavers |
| 10 | [winemac-child-order-nsrangeexception](10-winemac-child-order-nsrangeexception.md) | S2 | Wine |
| 11 | [d3d11-clearview-stub](11-d3d11-clearview-stub.md) | S3 | Wine |
| 12 | [wined3d-glsl-apple-gl](12-wined3d-glsl-apple-gl.md) | S3 | Wine |
| 13 | [winemac-gl-first-frame-after-gdi](13-winemac-gl-first-frame-after-gdi.md) | S3 | Wine |
| 14 | [winemac-ax-unminimize](14-winemac-ax-unminimize.md) | S3 | Wine |
| 15 | [moltenvk-timeline-wait-port-leak](15-moltenvk-timeline-wait-port-leak.md) | S3 | MoltenVK |
| 16 | [moltenvk-present-autoreleasepool](16-moltenvk-present-autoreleasepool.md) | S3 | MoltenVK |
| 17 | [wpcap-pcap-init-weak-import](17-wpcap-pcap-init-weak-import.md) | S4 | Wine |
| 18 | [moltenvk-legacy-gpu-msl](18-moltenvk-legacy-gpu-msl.md) | S4 | MoltenVK #2603 |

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
