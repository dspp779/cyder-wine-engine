# Upstream contribution plan

How to decide which engine findings go upstream, to which project, in what
form (bug report, issue or merge request), in what order, and with what
evidence. This is a plan: nothing here has been filed. Every bug report,
issue, merge request (MR) and pull request (PR) is outward-facing, and the
maintainer of this repo files it, or approves it per item.

## 0. The rule that decides the form

Patch provenance comes before anything else. Many patches here were written
with AI tools: 25 of the 60 commits touching `patches/` carry an AI co-author
trailer (Claude, Cursor), including `wake-up-hold-object`,
`sock-reselect-pseudo-fd` and `moltenvk-legacy-gpu-msl-cap`. A missing
trailer does not prove human authorship.

Project policies, read on 2026-12-10:

| Project | Policy (primary source) | What we can send |
|---|---|---|
| Wine | *Clean Room Guidelines* (GitLab wiki): "Don't use an LLM tool to generate code." Also: real name in Git and GitLab, verified GitLab account, no disassembly of Microsoft code, no debugging with native Microsoft components. Enforced in practice: on bug 59926 a developer told the reporter not to use LLM tools, because "the diffs show that" | **Bug reports** with root cause, reproducer and evidence, and no patch. Do not attach AI-written patches to Bugzilla either, since a maintainer who reads one is exposed to it. Whoever has read our AI-written fix is not in a clean position to rewrite it; before anyone sends Wine code for one of these bugs, ask on wine-devel, as the guidelines say to do when in doubt |
| DXMT (3Shain/dxmt) | `CONTRIBUTING.md`: no contributions "made or co-authored by AI/LLM"; sharing AI-assisted research is fine, "but please don't create a PR". Semantic commits, legal-name sign-off | **Issues** with findings only |
| MoltenVK (KhronosGroup) | `CONTRIBUTING.md`: Khronos CLA required. AI-assisted code is allowed if the contributor exercised "sufficient review, judgment, and creative direction" to consider it their original creation | **PRs**, after the user signs the CLA and reviews each line enough to make that representation |
| DXVK (doitsujin/dxvk) | No written contribution or AI policy found in the repository | Ask in an issue before any PR |
| CodeWeavers / CrossOver | Not public | Contact only for CX-only problems |

Consequence: the **Wine and DXMT tracks are report tracks.** That is not a
weak outcome. Bug 59926 (`CharPrevA` NULL start) was fixed by a Wine
developer's own change (`9c62f14e69`, "Search backwards in CharPrevExA"),
which matched Windows better than the reporter's one-line NULL check. What
moved it was the reporter's run of a probe on real Windows, which showed
what Windows returns. A precise report gets the bug fixed by the people who
know the component best.

**User decision:** whether our reports say that AI tools helped with the
analysis. Recommended: say so in one line. Reviewers notice anyway (bug
59926), and saying it keeps trust.

Reproducers and Windows probes that we write are **research**, not
contributions. Describe their result in the report, and do not offer them
for inclusion in Wine's test suite.

Clean-room check on evidence: before quoting any trace in a Wine bug, make
sure it does not come from `+relay` or other debugging of **native Microsoft**
DLLs. Traces from builtin Wine DLLs and from the game's own code are fine.

## 1. Facts checked against upstream

Checked against `wine-mirror/wine` master `f62d10f7ac` (2026-12-09):

- `wine-12.0-rc1` is tagged (last development release `wine-11.23`), so
  Wine is in its release-candidate phase. The rc announcement could not be
  fetched (403), so its exact freeze rules are unverified. Bug reports are
  unaffected by the freeze.
- Bug 59926 is fixed by `9c62f14e69` (11.15). Our patch is now a backport.
- Bug 59927 (`SPI_SETSTICKYKEYS`/`SPI_SETFILTERKEYS`) is UNCONFIRMED with
  its reporter's patch attached. Master still has `WINE_SPI_FIXME` for both.
- `wake_up()` (`server/thread.c`) still walks `obj->wait_queue` without
  holding `obj`.
- `sock_reselect()` (`server/sock.c`) still calls `set_fd_events()` with no
  pseudo-fd check, and `set_fd_events()` still asserts
  `poll_users[user] == fd`.
- `save_branch()` (`server/registry.c`) has no `fsync`.
- `set_user_shared_data_time()` (`server/fd.c`) still calls
  `gmtime`/`localtime`.
- `dlls/dbghelp/dwarf.c` already rejects `DW_OP_div`/`DW_OP_mod` by zero.
- `winemac` `GetDeviceCaps(BITSPIXEL)` deliberately uses the null-driver
  fallback (`1907a5b039`).
- `wpcap` calls `pcap_init()` unguarded.

The code part of the `patches/README.md` claims ("still unfixed in 11.11") is
re-confirmed for `wake_up` and `sock_reselect`. Bugzilla and open MRs have
**not** been searched for any item yet. Do that at stage 4.1.

## 2. Triage gates

Run every patch through these in order; the first failing gate decides it.

| # | Gate | Fails → |
|---|------|---------|
| G0 | Provenance and project policy allow the planned form (section 0) | Change the form: bug report or issue instead of code |
| G1 | Not already upstream (`git log -S`, Bugzilla, open MRs) | Drop. Mark the patch a backport and delete it at the next base bump |
| G2 | General correctness, not a game-specific branch, env-gated hack, diagnostic or profiler | Keep it local |
| G3 | Our finding. Work from GE-Proton, CrossOver or a bug reporter stays theirs | Add our evidence to their bug or PR, or leave it |
| G4 | Reproduces on **unpatched upstream master**, not only on CX26 (Wine 11.0 plus CrossOver changes) | CX-only code (`d3dmetal`, A6 backing, CX `%gs` mirror, cxcompatdb) goes to CodeWeavers or stays local |
| G5 | We know the root cause, not only a guard that stops the crash | Report it as a crash with the evidence, and say that the root cause is unknown |

G4 has a practical problem: MapleStory's security module stops plain
upstream Wine before the game reaches the code paths where our wineserver
crashes happened (`docs/maplestory-classic-cx26-frame-walk-debug.md`). Those
bugs need a **synthetic reproducer**, a small Windows program or a
`server/` test, not the game.

## 3. Inventory

Status: **verified** means read on master `f62d10f7ac`; **provisional**
means taken from our own docs.

### Candidates

| Patch | To | Form | Status | Wave |
|---|---|---|---|---|
| `cyder-wineserver-wake-up-hold-object` | Wine | bug: use-after-free when a killed process frees the object being woken | verified unfixed; have malloc stack log (issue #15) | 1 |
| `cyder-wineserver-sock-reselect-pseudo-fd` | Wine | bug: `set_fd_events` assert via `poll_users[-1]` on an uninitialized socket | verified unfixed | 1 |
| `cyder-wineserver-sock-rebind-async-fd` | Wine | bug: weak `async->fd` left dangling when `accept_into_socket`/`init_socket` replace the fd | provisional | 1 |
| `maplestory-cx26-win32u-spi-sticky-filter-keys` | Wine | G3: bug 59927 is someone else's. Add a comment only if we observe something new, such as Windows' return value from a probe run | verified open; no developer has replied | 1 |
| null-fd guards (`async-terminate`, `free-async-queue`, `pipe-end-disconnect`, `fd-reselect-async-null-ops`), `add-completion-guard`, `poll-slot-guard` | Wine | one bug per crash signature (stack, `si_addr`); root cause unknown (G5) | provisional | 2 |
| `cyder-winemac-missing-order-anchor` | Wine | bug: `NSRangeException` when a sibling is missing from the window list during a native-fullscreen transition | provisional; master's `order:childWindow:relativeTo:` must be read first | 2 |
| `cyder-winemac-hide-ime-only-klid` | Wine | bug: IME-only input sources reported as KLID `0xe0000000` | provisional; master still builds `0xe000` ids, so check what reaches `GetKeyboardLayoutNameW` | 2 |
| `cyder-wpcap-pcap-init-availability` | Wine | bug: unguarded weak import on old macOS. Only if Wine's supported macOS floor is below 12.1; find that out first | verified unguarded | 2 |
| `cyder-winemac-ax-unminimize` | Wine | bug: macOS 27 Accessibility unminimize does not restore | provisional | 3 |
| `cyder-winemac-reattach-hidden-gl-client-view` | Wine | bug: first GL frame lost after GDI hid the client view (follow-up to `1a1d1f3f`) | provisional | 3 |
| `cyder-wineserver-macos-timezone-bias` | Wine | bug with measurements of the per-second libc cost | verified still libc | 3 |
| `cyder-wineserver-registry-fsync` | Wine | bug: registry lost after an abnormal exit; durability versus fsync cost is the maintainers' choice | verified no fsync | 3 |
| `cyder-kernelbase-disk-free-space-fallback` | Wine | bug: `GetDiskFreeSpaceExW` fails because `\\.\C:` cannot be opened as a directory; our patch is a fallback (G5) | provisional | 3 |
| `cyder-wined3d-gl-sm5-feature-level-11`, fallback parts only | Wine | bug: shaders fail to compile on Apple GL because of integer `mix()` and derivative-control functions | provisional | 3 |
| `maplestory-cx26-message-wait-handoff` | Wine? | needs a Windows conformance test that shows the expected order; otherwise local | provisional | 3 |
| `a6-final-same-view-backing-sync` | Wine or CX | G4 decides | provisional | 3 |
| `cyder-ntdll-frame-walk-page-fault-guard` | Wine? | guard for unreadable unwind data; report only if it reproduces on master | provisional | 3 |
| `cyder-ntdll-mono-gs-last-error` | Wine bug / CodeWeavers | report the Unity Mono `%gs:0x68` problem; the code-rewriting fix is not a candidate | provisional | 4 |
| `cyder-moltenvk-legacy-gpu-msl-cap` | MoltenVK | Probably none. In issue #2603 (`-std=metal3.2` on an OCLP Mac) a maintainer said OCLP is likely not supported. At most a comment on #2603 with our GPU-family measurement | verified: #2603 open | 4 |
| `cyder-moltenvk-present-autoreleasepool` | MoltenVK | PR (CLA, user review), but G1 first: `MVKImage.mm` on main already has six `@autoreleasepool` blocks; check whether the present and presented-handler paths are covered | partly verified | 4 |
| `cyder-moltenvk-timeline-wait-poll` | MoltenVK | issue with a reproducer; our fix is a shim | provisional | 4 |

### Not going upstream

| Patches | Gate | Reason |
|---|---|---|
| `wine-win32u-full-client-visible-rect`, `wine-win32u-no-present-on-context-bind`, `wine-win32u-preserve-flush-flags`, `wine-winemac-hide-client-view-on-gdi-flush`, `wine-winemac-initialize-style-masks`, `wine-11.1-rtlwalkframechain-null-function`, `cyder-winemac-gl-front-buffer-present` | G1 | Backports of upstream commits |
| `maplestory-cx26-kernelbase-charprev-null` | G1 | Fixed by `9c62f14e69` |
| `maplestory-cx26-dbghelp-dwarf-guard` | G1 | Master already rejects division by zero |
| `maplestory-cx26-gdi-bits-per-pixel` | G2 | Reverses upstream's deliberate choice (`1907a5b039`) |
| `maplestory-cx26-core`, `-window-resizable-flag`, `-tmp-module-name`, `-blackxchg-foreground`, `-fullscreen-restore` | G2 | Match MapleStory window classes, BlackCipher or BlackXchg |
| `maplestory-cx26-keep-foreground`, `-disable-shared-kmt`, `-plain-metal-layer`, `-no-sched-yield`, `-file-cache-*`, `-wz-readahead` | G2 | `CYDER_MAPLESTORY_*` switches or `MapleStory.exe` checks |
| `maplestory-cx26-d3dmetal-*`, `-d3d11-full-clear`, `-d3d11-shared-texture-test`, `-dxgi-shared-handle`, `-texture-user-memory-reload` | G2/G4 | CX D3DMetal path or CrossOver hacks |
| `maplestory-cx26-io-*`, `-section-map-summary`, `-dbghelp-symbol-init-ab`, `cyder-winemac-gl-profile`, `cyder-winemac-surface-profile`, `cyder-wineserver-exit-diagnostics`, `cyder-ntdll-query-directory-object-trace`, `experimental/*` | G2 | Diagnostics and A/B probes |
| `cyder-ntdll-qdo-optnone-NtQueryDirectoryObject` | G2/G5 | Compiler-heisenbug bandage; a reduced C case would belong to LLVM, not Wine |
| `cyder-ntdll-native-ddraw-path`, `w1-win32u-vulkan-soname`, cxcompatdb | G2/G4 | Cyder or CX build features |
| `cyder-moltenvk-crossover-capability-hacks` | G3 | Ported from CrossOver, and it advertises features MoltenVK does not fully implement |
| DXMT prefix discovery (`docs/upstream-wine-11/dxmt-prefix-discovery-fix.md`) | G2 | Fixed in our launcher, not in DXMT |

Re-run `for f in patches/*.patch` against both tables whenever a patch is
added, so nothing goes untriaged.

## 4. Validate each candidate

1. **Prior art (G1, G3).** `git log -S'<key line>' -- <file>` on a current
   clone, then Bugzilla and open MRs searched by function name and by crash
   message. GitLab blocks automated fetching (Anubis), so search MRs in a
   browser. Read the current function, not only the log.
2. **Reproduce on master (G4).** Build plain master for macOS x86_64 in a
   separate prefix with the project environment (`scripts/env-x86_64.sh`).
   Run the same reproducer on unpatched master and on master plus our patch.
   Record engine SHA, prefix and wineserver for both runs.
3. **Reduce.** Turn the game scenario into the smallest standalone program
   that shows it (kept with our evidence, not offered upstream), or exact
   steps with a free program. For wineserver races, give the code path and
   the stack even when no program triggers it reliably.
4. **Windows behaviour.** Where Windows has defined behaviour (SPI return
   values, `GetKeyboardLayoutNameW`, `GetDiskFreeSpaceExW`, message waits),
   run the probe on real Windows (a VM or a CI Windows runner) and quote the
   result. This was the turning point on bug 59926, where Windows' answer
   differed from the reporter's guess.
5. **Root cause (G5).** State it in one line, or say plainly that only a
   guard is known.

MoltenVK (the only code track):

1. G1 against `main`: read the current function (for example, the
   `@autoreleasepool` blocks in `MVKImage.mm`) and search issues and PRs.
2. Build MoltenVK `main` and reproduce there with a small Vulkan program or
   a free game through DXVK. Cyder's own stack pins 1.4.2, which is older.
3. Make sure someone can test the change on the affected hardware (the
   GPU family, or the macOS version) before opening the PR.
4. The user signs the Khronos CLA and reviews every line before the PR, as
   the contributing rules require.

## 5. Materials per candidate

Keep them in `docs/upstream/<patch-name>.md` (English), so the evidence stays
with the patch after filing:

- the problem in Windows/API terms, not game terms;
- the reproducer and its output on master, before and after;
- evidence: crash signature, `si_addr`, backtrace or malloc stack log;
- root cause, or the explicit statement that it is unknown;
- the upstream state: master SHA checked, related commits, bugs, MRs;
- for Wine and DXMT: the analysis **in prose**, with function names and the
  call chain, and no patch;
- after filing: the bug, issue or PR link, and its outcome.

## 6. Writing it

### Wine bug report

The two reports from 2026-06-28 make the case. Bug 59926 (root cause,
steps, then a Windows probe result) was fixed in a month. Bug 59927 (a stub
change with no Windows evidence) has had no developer reply in five months.
Bug 59926 also drew a developer's objection to LLM-made patches, and its
first two test versions were rejected for not exercising the bug and not
passing on Windows.

- **Summary:** `component: what goes wrong (program that shows it)`, for
  example `server: use-after-free in wake_up() when a waiting process is
  killed`.
- **Component** set correctly (`wineserver`, `winemac.drv`, `win32u`).
- **Body:** Wine version (master SHA), macOS version and Mac model, the
  reproducer, expected (Windows) versus actual behaviour, the call chain in
  one line, and the evidence as an attachment, not pasted in full.
- State what is not known.
- One bug per root cause. Search first, and add to an existing bug instead of
  filing a duplicate.

### Code

MoltenVK only, unless wine-devel has agreed to Wine code (section 0). For
reference, the Wine rules from *Submitting Patches* (GitLab wiki) are:

- subject `component: Imperative sentence.`, at most 72 characters, with no
  bug number in it;
- body explains why, in the imperative, wrapped at 72 characters, and
  understandable without links;
- `Wine-Bug:` trailer;
- tests in a separate commit **before** the fix, marked `todo_wine`, which the
  fix removes;
- one component per commit, at most 5 commits per MR, the simplest code
  possible;
- update review feedback by rewriting the commits and force-pushing, not by
  adding fix-up commits.

Reference Wine commits on master: `d0ae314156` (server, short rationale and
`Wine-Bug:`), `cbb3cf81d2` and `1a139434dc` (server use-after-free fixes),
and `9c62f14e69` (the CharPrevExA fix that came from bug 59926).

MoltenVK reference: PR #2829 "Fix VkDeviceMemory imported from a
MTLTexture." (+18/−10). Its body is two short paragraphs, each saying what
was wrong and what the change does. Match that length.

## 7. Waves

Each wave ends with every item filed, demoted or dropped, and its row above
updated.

- **Wave 0, setup.**
  1. Make a durable blobless clone: `git clone --filter=blob:none
     https://github.com/wine-mirror/wine.git ~/ogom/wine-upstream`.
  2. Build plain master for macOS x86_64 in a separate prefix.
  3. User decisions: Bugzilla account; whether reports disclose AI help;
     Khronos CLA for MoltenVK.
  4. Still to confirm: Wine's supported macOS floor (decides the `wpcap`
     item) and whether DXVK has a contribution or AI policy.
- **Wave 1: wineserver bugs with the strongest evidence,** one at a time,
  starting with `wake_up`.
- **Wave 2: crash signatures without a root cause, and small macOS
  correctness bugs.**
- **Wave 3: items that first need a measurement, a Windows test or a
  re-diagnosis** (the table says which).
- **Wave 4: MoltenVK PRs and issues; the Mono `%gs` report.**

## 8. After filing

- Answer questions on a bug within days. A maintainer who asks for a test
  run is close to fixing it.
- When upstream fixes something, turn our patch into a backport: rename it
  `wine-<topic>.patch`, cite the upstream SHA in `patches/README.md`, and
  delete it at the next base bump.
- When something is rejected or closed WONTFIX, record why in its
  `docs/upstream/` file so nobody files it again.
- Re-run G1 on all remaining candidates at every Wine release we rebase
  onto.

## 9. Not covered

- No candidate has been reproduced on upstream master yet (stage 4.2).
  Every "provisional" row may still move.
- Bugzilla and open MRs have not been searched for any candidate.
- Game behaviour on upstream master has not been tested.
