# Upstream contribution plan

How to decide which engine findings go upstream, to which project, in what
form, in what order, and with what evidence. This is a plan: nothing here
has been filed. Every bug report, issue and pull request (PR) is
outward-facing, and the maintainer of this repo files it, or approves it per
item.

## 0. Policy: reports, not code, where AI code is refused

Many patches here were written with AI tools: 25 of the 60 commits touching
`patches/` carry an AI co-author trailer (Claude, Cursor), including
`wake-up-hold-object`, `sock-reselect-pseudo-fd` and
`moltenvk-legacy-gpu-msl-cap`. A missing trailer does not prove human
authorship.

**Decision (2026-12-10): for projects that refuse code made with LLM tools,
we send bug reports or issues only. We send no patches, no merge requests
and no code attachments.**

| Project | Policy (primary source, read 2026-12-10) | We send |
|---|---|---|
| Wine | *Clean Room Guidelines* (GitLab wiki): "Don't use an LLM tool to generate code." Enforced in practice: on bug 59926 a developer told the reporter not to use LLM tools, because "the diffs show that" | **Bugzilla reports** with root cause, reproducer and evidence. No patch, not even as an attachment: a maintainer who reads one is exposed to it |
| DXMT (3Shain/dxmt) | `CONTRIBUTING.md`: no contributions "made or co-authored by AI/LLM"; sharing AI-assisted research is fine, "but please don't create a PR" | **GitHub issues** with findings |
| MoltenVK (KhronosGroup) | `CONTRIBUTING.md`: Khronos CLA required. AI-assisted code is allowed if the contributor exercised "sufficient review, judgment, and creative direction" to consider it their original creation | **PRs**, after the user signs the CLA and reviews every line; otherwise issues |
| DXVK (doitsujin/dxvk) | No written contribution or AI policy found | Issues; ask before any PR |
| CodeWeavers / CrossOver | Not public | Contact only for CX-only problems |

A precise report is not a weak outcome. Bug 59926 (`CharPrevA` NULL start)
was fixed by a Wine developer's own change (`9c62f14e69`, "Search backwards
in CharPrevExA"), which matched Windows better than the reporter's one-line
NULL check. What moved it was the reporter's run of a probe on real Windows,
which showed what Windows returns.

Rules that follow from the policy:

- Describe the root cause **in prose**: function names, the call chain, the
  faulty assumption. Do not paste our diff, and do not quote our patched
  code.
- Reproducers and Windows probes that we write are **research**. Describe
  their result in the report. Attach a reproducer only as a program to run,
  never offered for inclusion in Wine's tests.
- **Disclosure (user decision, still open):** whether reports say that AI
  tools helped with the analysis. Recommended: one line saying so.
- Clean room: follow the checklist in section 10, while developing and
  before every filing.

The English PR dossiers in CyderBits `docs/upstream-prs/` (written before
this policy) hold most of the evidence for the MapleStory, BlueCG and
frame-walk items. Reuse their reproduction and evidence sections. Drop their
"suggested upstream title" and patch parts.

## 1. Facts checked against upstream

Checked against `wine-mirror/wine` master `f62d10f7ac` (2026-12-09):

- `wine-12.0-rc1` is tagged (last development release `wine-11.23`). The rc
  announcement could not be fetched (403). Bug reports are unaffected by any
  freeze.
- Bug 59926 is fixed by `9c62f14e69` (11.15); our patch is now a backport.
- Bug 59927 (`SPI_SETSTICKYKEYS`/`SPI_SETFILTERKEYS`) is UNCONFIRMED with
  its reporter's patch attached. Master still has `WINE_SPI_FIXME` for both.
- `wake_up()` (`server/thread.c`) still walks `obj->wait_queue` without
  holding `obj`.
- `sock_reselect()` (`server/sock.c`) still calls `set_fd_events()` with no
  pseudo-fd check, and `set_fd_events()` still asserts
  `poll_users[user] == fd`.
- `d3d11_device_context_ClearView()` is still a `FIXME` stub.
- `save_branch()` has no `fsync`; `set_user_shared_data_time()` still calls
  `gmtime`/`localtime`.
- `dlls/dbghelp/dwarf.c` already rejects `DW_OP_div`/`DW_OP_mod` by zero.
- `winemac` `GetDeviceCaps(BITSPIXEL)` deliberately uses the null-driver
  fallback (`1907a5b039`).
- `wpcap` calls `pcap_init()` unguarded.

Bugzilla and open MRs have **not** been searched for any item yet. That is
the first step for each row (section 4.1).

## 2. Triage gates

Run every patch through these in order; the first failing gate decides it.

| # | Gate | Fails → |
|---|------|---------|
| G0 | The form fits the project's policy (section 0) | Report or issue instead of code |
| G1 | Not already upstream (`git log -S`, Bugzilla, open MRs) | Drop. Mark the patch a backport and delete it at the next base bump |
| G2 | General correctness, not a game-specific branch, env-gated hack, diagnostic or profiler | Keep it local |
| G3 | Our finding. Work from GE-Proton, GameSir, CrossOver or a bug reporter stays theirs | Add our evidence to their bug, or leave it |
| G4 | Reproduces on **unpatched upstream master**, not only on CX26 (Wine 11.0 plus CrossOver changes) | CX-only code (`d3dmetal`, A6 backing, CX `%gs` mirror) goes to CodeWeavers or stays local |
| G5 | We know the root cause, not only a guard that stops the crash | Still report it, and say plainly that only a guard is known |

G4 has a practical problem: MapleStory's security module stops plain
upstream Wine before the game reaches the code paths where our wineserver
crashes happened (`docs/maplestory-classic-cx26-frame-walk-debug.md`). Those
bugs need a **synthetic reproducer**, a small Windows program, not the game.

## 3. Report queue, by severity and dependency

Severity:

- **S1, prefix-wide:** wineserver crashes or aborts, so every program in the
  prefix hangs.
- **S2, blocker:** the program crashes, cannot start, stalls, or shows a
  black window.
- **S3, degraded:** missing drawing, a lost frame, a leak, a window that
  will not restore.
- **S4, edge:** only on configurations upstream may not support.

Rows are in filing order: severity first, then dependency, so that a report
that others refer to goes first. "Status" is **verified** when the code was
read on master `f62d10f7ac`, **provisional** otherwise. "Games" names where
we saw it, not every program it can affect.

| # | Finding (our patch) | Sev. | Depends on | Games | To / form | Status |
|---|---|---|---|---|---|---|
| 1 | `wake_up()` use-after-free when the woken process dies and frees the object (`wake-up-hold-object`) | S1 | — | Any program killed by a signal; reproduced with `winver.exe` and SIGTERM (engine issue #15) | Wine bug | verified unfixed; 2/2 repro, malloc stack log |
| 2 | `set_fd_events` assert through `poll_users[-1]` when `sock_reselect()` runs on a not-yet-initialized socket (`sock-reselect-pseudo-fd`). Mention the second, 2018-reported path that `poll-slot-guard` contains | S1 | — | MapleStory Classic (新楓之谷經典版): freezes entering a map or the cash shop | Wine bug | verified unfixed |
| 3 | Weak `async->fd` left dangling when `accept_into_socket()`/`init_socket()` replace a socket's fd; the `fd_reselect_async` SIGSEGV (`si_addr=0x58`) is its symptom (`sock-rebind-async-fd`, `fd-reselect-async-null-ops`) | S1 | #2: same game session and component; refer to it | MapleStory Classic | Wine bug | provisional |
| 4 | NULL `fd` crashes in named-pipe teardown: `async_terminate`, `free_async_queue`, `pipe_end_disconnect` (`si_addr` 0, 0xf8) (`async-terminate-null-fd`, `free-async-queue-null-fd`, `pipe-end-disconnect-null-fd`) | S1 | #3: same weak-`async->fd` analysis. Root cause unknown (G5) | MapleStory Classic: leaving the game, `wineserver -k` | Wine bug, one for the chain | provisional |
| 5 | Dangling job completion port in `add_completion()` on job teardown (`si_addr=0x18`) (`add-completion-guard`) | S1 | — ; root cause unknown (G5) | MapleStory Classic: leaving the game | Wine bug | provisional |
| 6 | `RtlWalkFrameChain()` faults on unreadable or concurrently freed unwind data (`frame-walk-page-fault-guard`) | S2 | G4 on master (master has the NULL-function stop) | MapleStory Classic (GRAP security-module stack walk) | Wine bug if it reproduces on master | provisional; dossier `cyder-ntdll-frame-walk-page-fault.md` |
| 7 | Unity Mono reads `TEB.LastErrorValue` as `%gs:0x68`, which is host TSD on macOS, so `GetLastWin32Error()` is wrong (`mono-gs-last-error`) | S2 | G4: is upstream's macOS `%gs` setup the same as CX's? | Cities: Skylines II (start-up `IOException`); likely other Unity Mono games | Wine bug, or CodeWeavers if CX-only | provisional |
| 8 | Message wait with a ready queue validates a handle list that is not ready yet (`message-wait-handoff`) | S2 | G4 and a Windows probe of the expected order | MapleStory (TMS): black screen at launch on CX26 | Wine bug if both pass | provisional |
| 9 | Retina backing size not finalized on the same `NSView` before the next GL present (`a6-final-same-view-backing-sync`) | S2 | G4: CX or upstream? | BlueCG (魔力寶貝): black window after resize, Alt+Enter, minimize/restore | Wine bug or CodeWeavers | provisional; dossiers `a6-r3`, `a6-r5` |
| 10 | `NSRangeException` from `order:childWindow:relativeTo:` when a sibling is missing from the window list during a native-fullscreen transition (`missing-order-anchor`) | S2 | — | BlueCG: leaving native fullscreen stalls request handling; clipped screen | Wine bug | provisional; read master's method first |
| 11 | `ID3D11DeviceContext1::ClearView` is a stub, so render targets, depth buffers and UAVs stay uncleared (`d3d11-full-clear`) | S3 | Search for an existing bug first; it is an old stub | MapleStory (TMS): missing map and UI parts without it | Wine bug with the standalone ClearView probe result | verified stub; dossier `maplestory-d3d11-full-clear.md` |
| 12 | wined3d GLSL uses integer `mix()` and `dFdxCoarse/Fine` without checking `EXT_shader_integer_mix` / `ARB_derivative_control`, so shaders fail on Apple GL 4.1 (fallback parts of `wined3d-gl-sm5-feature-level-11`) | S3 | — | MapleStory (TMS) skill effects not drawn, Intel/NVIDIA/AMD Macs on the GL renderer | Wine bug | provisional |
| 13 | First GL frame lost after GDI hid a previously presented client view (`reattach-hidden-gl-client-view`) | S3 | Upstream `1a1d1f3f` (on master) | Seen in a GL→GDI→GL control during the BlueCG soak | Wine bug | provisional |
| 14 | On macOS 27 an iconic style change clears Miniaturizable, so Accessibility unminimize does not restore the window (`ax-unminimize`) | S3 | — | BlueCG | Wine bug | provisional |
| 15 | Mach port receive rights grow ~80/s in host `vkWaitSemaphores` timeline waits (`moltenvk-timeline-wait-poll`) | S3 | — | MapleStory Classic with DXVK: stutter in long sessions | MoltenVK issue with a reproducer (our fix is a shim) | provisional |
| 16 | Metal present and presented-handler threads lack `@autoreleasepool` (`moltenvk-present-autoreleasepool`) | S3 | G1: `MVKImage.mm` on main already has six pools | MapleStory Classic with DXVK | MoltenVK PR (CLA) or issue | partly verified |
| 17 | `pcap_init()` called unguarded; NULL weak import below macOS 12.1 (`wpcap-pcap-init-availability`) | S4 | Wine's supported macOS floor; report only if below 12.1 | None; any program loading `wpcap` on older macOS | Wine bug | verified unguarded |
| 18 | MSL 3.x on GPUs below GPU Family Mac 2 crashes `MTLCompilerService` (`moltenvk-legacy-gpu-msl-cap`) | S4 | MoltenVK #2603: maintainer says OCLP is likely unsupported | MapleStory (TMS) on an iMac 2011, GTX 780M, OCLP | At most a comment on #2603 | verified: #2603 open |

### Not ours to report (G3)

| Finding (our patch) | Origin | Games | Do |
|---|---|---|---|
| `SPI_SETSTICKYKEYS`/`SPI_SETFILTERKEYS` fail (`spi-sticky-filter-keys`) | Bug 59927 (reporter's patch), GE-Proton PR #601 | MapleStory (TMS, Steam 216150) launch | Comment only with new evidence, such as Windows' return value |
| Timezone bias via libc on the hot path (`macos-timezone-bias`) | GameSir Wine `eb7c7d14e43`, `316bf39a51e` | MapleStory Classic | Leave it to GameSir |
| Registry `fsync` before close (`registry-fsync`) | GameSir Wine | MapleStory Classic | Leave it to GameSir |
| IME-only input source reported as KLID `0xe0000000` (`hide-ime-only-klid`) | GameSir Wine | MapleStory | Leave it to GameSir |
| `GetDiskFreeSpaceExW` on `\\.\C:` (`disk-free-space-fallback`) | GameSir Wine | MapleStory | Leave it to GameSir |
| Capability advertisements (`moltenvk-crossover-capability-hacks`) | CrossOver | DXVK feature-level probe | None; it advertises features MoltenVK does not fully implement |

### Not going upstream

| Patches | Gate | Reason |
|---|---|---|
| `wine-win32u-full-client-visible-rect`, `wine-win32u-no-present-on-context-bind`, `wine-win32u-preserve-flush-flags`, `wine-winemac-hide-client-view-on-gdi-flush`, `wine-winemac-initialize-style-masks`, `wine-11.1-rtlwalkframechain-null-function`, `cyder-winemac-gl-front-buffer-present` | G1 | Backports of upstream commits |
| `maplestory-cx26-kernelbase-charprev-null` | G1 | Fixed by `9c62f14e69` |
| `maplestory-cx26-dbghelp-dwarf-guard` | G1 | Master already rejects division by zero |
| `maplestory-cx26-gdi-bits-per-pixel` | G2 | Reverses upstream's deliberate choice (`1907a5b039`) |
| `maplestory-cx26-core`, `-window-resizable-flag`, `-tmp-module-name`, `-blackxchg-foreground`, `-fullscreen-restore` | G2 | Match MapleStory window classes, BlackCipher or BlackXchg |
| `maplestory-cx26-keep-foreground`, `-disable-shared-kmt`, `-plain-metal-layer`, `-no-sched-yield`, `-file-cache-*`, `-wz-readahead` | G2 | `CYDER_MAPLESTORY_*` switches or `MapleStory.exe` checks |
| `maplestory-cx26-d3dmetal-*`, `-d3d11-shared-texture-test`, `-dxgi-shared-handle`, `-texture-user-memory-reload` | G2/G4 | CX D3DMetal path, a private DwarfAxe protocol, or CrossOver hacks |
| `maplestory-cx26-io-*`, `-section-map-summary`, `-dbghelp-symbol-init-ab`, `cyder-winemac-gl-profile`, `cyder-winemac-surface-profile`, `cyder-wineserver-exit-diagnostics`, `cyder-ntdll-query-directory-object-trace`, `experimental/*` | G2 | Diagnostics and A/B probes |
| `cyder-ntdll-qdo-optnone-NtQueryDirectoryObject` | G2/G5 | Compiler-heisenbug bandage; a reduced C case would belong to LLVM, not Wine |
| `cyder-ntdll-native-ddraw-path`, `w1-win32u-vulkan-soname`, cxcompatdb | G2/G4 | Cyder or CX build features |
| DXMT prefix discovery (`docs/upstream-wine-11/dxmt-prefix-discovery-fix.md`) | G2 | Fixed in our launcher, not in DXMT |

Re-run `for f in patches/*.patch` against these tables whenever a patch is
added, so nothing goes untriaged.

## 4. Validate each row before filing

1. **Prior art (G1, G3).** `git log -S'<key line>' -- <file>` on a current
   clone, then Bugzilla and open MRs searched by function name and crash
   message. GitLab blocks automated fetching (Anubis), so search MRs in a
   browser. Read the current function, not only the log.
2. **Reproduce on master (G4).** Build plain master for macOS x86_64 in a
   separate prefix with the project environment (`scripts/env-x86_64.sh`).
   Run the same reproducer on unpatched master. Record engine SHA, prefix
   and wineserver.
3. **Reduce.** Turn the game scenario into the smallest standalone program
   that shows it, or exact steps with a free program. For wineserver races,
   give the code path and the stack even when no program triggers it
   reliably.
4. **Windows behaviour.** Where Windows has defined behaviour (message
   waits, ClearView, `GetLastError`), run the probe on real Windows (a VM or
   a CI Windows runner) and quote the result.
5. **Root cause (G5).** State it in one line, or say plainly that only a
   guard is known.

MoltenVK PRs additionally: build `main` and reproduce there (Cyder pins
1.4.2, which is older); make sure someone can test on the affected hardware;
the user signs the Khronos CLA and reviews every line.

## 5. Materials per row

Keep them in `docs/upstream/<patch-name>.md` (English), reusing the
CyderBits dossier where one exists:

- the problem in Windows/API terms, not game terms;
- the reproducer and its output on master;
- evidence: crash signature, `si_addr`, backtrace or malloc stack log, with
  account names, tokens and local paths removed;
- root cause in prose, or the statement that it is unknown;
- the upstream state: master SHA checked, related commits, bugs, MRs;
- after filing: the bug or issue link and its outcome.

## 6. Writing a report

The two reports from 2026-06-28 make the case. Bug 59926 (root cause, steps,
then a Windows probe result) was fixed in a month. Bug 59927 (a stub change
with no Windows evidence) has had no developer reply in five months.

- **Summary:** `component: what goes wrong (program that shows it)`, for
  example `wineserver: use-after-free in wake_up() when a waiting process is
  killed`.
- **Component** set correctly (`wineserver`, `winemac.drv`, `win32u`,
  `d3d11`, `wined3d`).
- **Body**, in this order: Wine version (master SHA), macOS version and Mac
  model; steps to reproduce; expected (Windows) versus actual; the call
  chain in one line; the root cause in prose, or "unknown"; what is not
  known.
- **Attachments:** logs and the reproducer program, not pasted in full. No
  patches.
- One bug per root cause. Search first; add to an existing bug instead of
  filing a duplicate.

For a MoltenVK PR, match PR #2829 "Fix VkDeviceMemory imported from a
MTLTexture." (+18/−10): two short paragraphs, each saying what was wrong and
what the change does.

## 7. Working through the queue

- **Setup, once.** A durable blobless clone
  (`git clone --filter=blob:none https://github.com/wine-mirror/wine.git
  ~/ogom/wine-upstream`); a plain master build in a separate prefix; a
  Bugzilla account; the disclosure decision. Still to confirm: Wine's
  supported macOS floor (row 17) and DXVK's contribution policy.
- **Then the queue in order,** one report at a time. Rows 1 and 2 need no
  other row and have the strongest evidence. File #2 before #3 and #3 before
  #4, because each later report builds on the earlier analysis.
- Before each filing, run the clean-room checklist (section 10). After it,
  record the status and link on the
  [status dashboard](https://claude.ai/artifact/CcNqspoGSWJHUBW9jhCjpP).

## 8. After filing

- Answer questions on a bug within days. A maintainer who asks for a test
  run is close to fixing it.
- When upstream fixes something, turn our patch into a backport: rename it
  `wine-<topic>.patch`, cite the upstream SHA in `patches/README.md`, and
  delete it at the next base bump.
- When a bug is closed WONTFIX or INVALID, record why in its
  `docs/upstream/` file so nobody files it again.
- Re-run G1 on all remaining rows at every Wine release we rebase onto.

## 9. Not covered

- No row has been reproduced on upstream master yet (step 4.2). Every
  "provisional" row may still move or drop out.
- Bugzilla and open MRs have not been searched for any row.
- Game behaviour on upstream master has not been tested. "Games" lists where
  we saw each problem on Cyder, not proof that it occurs on upstream Wine.

## 10. Clean-room checklist

Source: Wine's [Clean Room Guidelines](https://gitlab.winehq.org/wine/wine/-/wikis/Clean-Room-Guidelines),
read 2026-12-10. Re-read the page before each wave, since it can change.
DXMT and MoltenVK have their own rules (section 0).

### While developing or diagnosing

Any finding may become a report, so these apply from the first debugging
session, not only at filing time.

- [ ] Do not disassemble or decompile Microsoft code: system DLLs, drivers,
  redistributables. The rule names Microsoft code. For a game's own code,
  describe behaviour in a report, not disassembly.
- [ ] Do not look at Microsoft source code, even if it is published under a
  licence, such as the C runtime sources that ship with MSVC. Code under MIT
  or another LGPL-compatible licence is allowed, with attribution.
- [ ] Do not look at ReactOS code, headers included.
- [ ] Do not examine debug symbols (PDBs) of Microsoft code.
- [ ] Do not use `+relay` with native Microsoft DLLs, and avoid debugging
  with native Microsoft components at all (native `d3dcompiler_47`,
  `msvcp`/`vcruntime`, `mscoree` and similar overrides).
- [ ] Do not write a test program that prints an internal Windows table.
- [ ] Learn what Windows does from a test program run on Windows. MSDN is
  allowed, with care. If a test program will do, read no Microsoft docs or
  headers.
- [ ] When unsure, ask on wine-devel before going further.

### Before filing a Wine report

- [ ] Every trace in the report comes from builtin Wine DLLs or the program's
  own code, not from native Microsoft DLLs.
- [ ] No patch, diff or quoted patched code. The root cause is in prose.
- [ ] Any Windows behaviour cited comes from our own probe on Windows (name
  the Windows version) or from MSDN.
- [ ] No account names, tokens, OTPs or local paths.
- [ ] The AI-assistance disclosure line is present, if the user decided on it
  (section 0).
- [ ] The row is marked "Clean-room checked" on the
  [status dashboard](https://claude.ai/artifact/CcNqspoGSWJHUBW9jhCjpP).
