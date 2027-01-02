# The page interpreter: Mabinogi's slow start under Rosetta

`cyder-pageinterp.so` shortens the start of Mabinogi's client (CyderBits#73) from about
230 s to 40 s (69 s in the slowest run). It is loaded only in that client. An automated play test was cut off by the
anti-cheat after 10 minutes, cause unknown: see "Anti-cheat sessions".

## The problem

Rosetta drops its translation of a 4 KB page when the program writes to it. A program
that keeps writing to and running code on the same page has the page translated again
each time, about 19,000 times slower than normal. Before it opens a window, Mabinogi's
protection sorts name lists with its working variables next to its code, on page
`0x146A13000`. On Windows this takes no noticeable time.

## What it does

1. A thread watches Rosetta's `com.apple.rosetta.exceptionserver` thread. When that uses more than
   12% of a core, it samples where the program's threads run, and considers only pages the program
   may both write and run. Of those it tries first the one whose bytes change most often in ten looks, 2 ms
   apart. If none changes, it goes by where most samples were.
2. The thread that uses the page takes away its execute permission, on the Mac side
   only. Rosetta has nothing to translate there, so writes run at full speed. Windows
   still reports the page as executable and no byte of the program changes.
3. The next jump into the page raises a fault. The fault handler copies the code that is about to run to an area of our
   own, and Rosetta runs the copy: see "Copies". What cannot be copied is interpreted instead: the handler runs the program in
   the x86-64 core of [Blink](https://github.com/jart/blink), on the live memory, until 1,500
   instructions in a row were off the page or 4 million have run in all. It never follows calls into Wine's
   Mac-side code.
4. The page is kept only if Rosetta's thread goes quiet. Otherwise it is given back.
5. A page unused for two seconds gets the protection Wine has on record. The detector ends 60 s later,
   or after ten minutes if it never took a page.

### Copies

Rosetta is slow because code runs on a page that is written to. A copy on another page has the same effect at full speed, as
long as it is never out of date.

- Code is copied in blocks of up to 48 instructions, from the page and from the module around it. Blocks are joined as they are found.
- Each block first compares the program's bytes in memory with what was copied, and again after an instruction that may have
  written to the rest of the block. When they differ, it is copied again.
- Only jumps, calls and returns are rewritten. Registers and the return addresses on the stack are the real ones.
- A fault or signal inside a copy is shown to Wine and the program with the real address and registers.
- The memory is writable or executable, never both. 36 MB of address space are reserved near the program through Wine, so
  that Windows functions see them too. Mabinogi uses about 4.5 MB of it. It is given back once the page has been unused for about 3 s.
  Pages found after that are interpreted.
- A copy reaches 2 GB at most. Programs further away than that, and instructions that point further, are interpreted.
- To see whether a thread is still in a copy, the copies are made not executable for a moment; a thread in one goes back to the
  real address.

Transmeta's processors ("self-checking translations") and box64 treat such pages in a similar way.

## When it is on

Under Rosetta, in a 64-bit `client.exe` that has `Mabinogi.exe` in the same folder.
Other programs do not load the library, and Intel Macs never do.

| Variable | Meaning |
|---|---|
| `CYDER_PAGE_INTERP=0` | Off |
| `CYDER_PAGE_INTERP=<program>.exe` | On for that program instead of Mabinogi |
| `CYDER_PAGE_INTERP_MODE=interpret` | No copies, only the interpreter |
| `CYDER_PAGE_INTERP_LOG=<file>` | Append what the detector does to this file |
| `CYDER_PAGE_INTERP_PAGE=<hex>` | For tests: this page from the start, no detector |

## Files

| Where | What |
|---|---|
| `patches/cyder-ntdll-page-interpreter.patch` | Hooks in ntdll's Mac side; no Windows DLL changes |
| `runtime/page-interpreter/page_interp.c` | Fault handler, interpreter and detector |
| `runtime/page-interpreter/page_copies.h` | Copies |
| `runtime/page-interpreter/blink_host.c` | What Blink's core needs from its surroundings: direct memory access |
| `runtime/page-interpreter/blink-fixes.patch` | Fixes to Blink's instructions |
| `scripts/build-cyder-page-interpreter.sh` | Fetches Blink at a pinned commit and builds the library |
| `tests/test-page-interpreter.sh` | Wiring, patch round-trip, random instructions, random jumps, calls and returns, edges of the page |

The library contains Blink (ISC) and its decoder (Apache 2.0). Their licenses go into
`share/licenses/blink/` of the engine.

## Results

### With copies

Apple M4, macOS 27.2.1, 2027-01-02.

| | No fix | Interpreter | Copies |
|---|---|---|---|
| Client without an account, until it ends by itself | 228 s | 37 s | 8, 9 and 10 s |
| With an account, client started to window | about 230 s | 38 to 40 s | 11 s (one login); 12 s with the prototype (one login) |

- The import table, work page and sort buffer at the end were identical to a run without the library in all three runs. Of the
  variables only the working number described below differed.
- In the login with this code the game stayed connected at character selection for 8 min 30 s and was closed normally. The page
  was given back and the copies were freed.
- In the login with the prototype the page was given back after 5 s and the memory after 6 s, before BlackCipher started (9 s). The game stayed
  connected at character selection for 16 min 16 s and was closed normally.
- The game world was not entered in either login.
- Between the two logins the code was cleaned up and the distance check in "Copies" was added.
- After both, writes through `r12` were fixed: they were taken for stack writes, so a block could go on with old code after it
  had changed the rest of itself. That version has not been used with an account.

### Interpreter only


Apple M4, macOS 27.2.1, 2027-01-01.

With an account, a complete engine built and packed from the version before the review fixes
(commit `b7b96c1`) logged in on its one
attempt: window 40 s and login server 73 s after the client started (before: about 230 s to
the window). It stayed about 75 s at character creation and was closed normally. The
detector tried page `0x146A21000` first, gave it back at once, and then kept the right one.
Of two earlier attempts with an experimental build, one ended in an account error of
unknown cause and one logged in.

That version, without an account (the client then ends by itself):

| Check | Result |
|---|---|
| Client's run time | 32 to 39 s with the interpreter, 217 s with `CYDER_PAGE_INTERP=0` (about 249 s with other clients running) |
| Import table, work page and sort buffer in the game's memory at the end | Identical to a run without the interpreter in 9 of 9 runs |
| 369 bytes of variables on the page at the end | Identical in 6 of 9 runs; one or two bytes differed in the others |
| 120,000 random instructions, against Rosetta | 0 differences |
| Four of the Windows programs below | As expected |

The packed engine: 32 s with the interpreter, 228 s without, and all four areas identical. Its
very first start in a bottle took 57 s and had DLLs loaded at other addresses, so that run's tables differ by
whole 64 KB steps.

The bytes that differ belong to one working number at `0x146A135E6`, which the client changes over a
thousand times. Runs without the interpreter left it at 2, except a later one at 0x40. With the interpreter it is sometimes 2 and sometimes another single
bit (0x40, 0x80, 0x10000), in streaks, also with the same library file. It is not a mistake of the interpreter: in
recordings of runs that ended at 0x40 and at 0x10000, the last 60,000 interpreted instructions were the same ones, and the
value was already on the stack when the interpreter took over from native code. Why the native code leaves another
value there is not known. The client behaved the same in all runs.

After the review fixes (the rules on signals, permissions and freed memory below) the client without an account ran
36, 31 and 31 s from the build folder, and 57, 34 and 32 s from the packed engine, without a crash or a give-up.
The first run of each was the first start with a new engine in that bottle. The import table, work page and sort
buffer were identical in the four later runs that were compared; in the first one DLLs were at other addresses. The working
number above was left at 0x40 in all five runs that were compared, more often than before the fixes (3 of 9).

With the pause described below added: 32, 33 and 32 s, same memory except for that number.

The packed engine with the pause (commit `4c31f72`) logged in with an account on its one attempt: page given back
33 s, window 40 s and login server 72 s after the client started. The right page was the first one tried. It stayed
connected at character creation for 5 minutes, with BlackCipher running, and was closed normally.

### Anti-cheat sessions

2027-01-01, one run each. Times count from the start of BlackCipher64, part of the game's anti-cheat (NGS).

| | Play test | Idle, without this change | Idle, with this change |
|---|---|---|---|
| Engine | `4c31f72` | the normal engine, without the interpreter | `4c31f72` |
| Small `api-ms-win-crt-*` DLLs | no | yes | no |
| Automated input and screen capture | yes | no | no |
| Where | in the village | character selection | character selection |
| Result | cut off at 10 min 1 s, security message | still connected at 15 min 30 s | still connected at 15 min 31 s |
| Window after the client started | about 40 s | 72 s | 69 s |

The interpreter alone did not cause a disconnect at character selection.

2027-01-02: two more sessions in the game world ended with the same message. In both, one automated click entered the
world, and there was no input or screen capture after that. Times count from the connection to the world's server.

| | Play test above | Without this change | With this change |
|---|---|---|---|
| Engine | `4c31f72` | the normal engine | `b0a0ea9` |
| Small `api-ms-win-crt-*` DLLs | no | yes | no |
| Input and screen capture in the world | yes | no | no |
| Cut off after | 6 min 48 s | 6 min 47 s | 7 min 5 s |

So neither this change, nor the small DLLs, nor input or capture in the world is needed for the disconnect. All three ran under
Cyder on the same Mac with the same account, and were started with automated clicks. The cause is not known.
This change makes the start faster; it does not cure the disconnect. Playing by hand was not tested.

In the 69 s start the detector tried seven wrong pages before the right one.

### Choosing and taking the page

2027-01-02, with an experimental build that has the same check as commit `5b67760`. In 5 of 22 starts without an account, the right page was chosen but could not be taken: once for 32 s, twice for
the whole 55 s of the run. One waiting thread had no registers to read (`KERN_INVALID_ARGUMENT`) and had used no
processor time, and it was counted as being on the page. Such a thread is skipped now.

In one start, 22 pages had samples. Only the right one changed, in 10 of 10 looks.

The experimental build with both changes started with an account once: right page first, window 37 s after the client
started, still connected at character selection after 15 min 33 s, closed normally. One of those threads was there.
The version here differs slightly: it goes by samples when no page changes, and skips a thread without processor time for any
error. It also logged in once (`b0a0ea9`): right page first, window after 38 s.
Without an account it took the right page at the first try in 19 of 19 starts. Three full runs took 37, 37 and 38 s, and all four areas
of memory were the same at the end as in a run without the interpreter.

## Rules worth keeping

| Rule | Why |
|---|---|
| Stay until 1,500 instructions passed off the page | Leaving as soon as the function returns gains almost nothing when the caller is on another page: 421 ms to 370 ms, against 1.9 ms |
| The thread that uses the page takes it | Done from another thread, Rosetta aborts with `unexpectedly need to EmulateForward` (4 of 4 runs) |
| Pause all other threads while the page is taken, and only take it if none of them is on it | Same abort: `takeover.c shared` ended in it in 3 of 3 runs without the pause and in 0 of 14 with it |
| The thread that pauses them takes no lock, and ends the pause after 5 ms at most | A paused thread may hold a lock of Wine or Rosetta |
| Skip a paused thread that has no registers to read and has used no processor time, but no other one that cannot be read | It has not run, so it is not on the page. Counting it kept the page from being taken. No test program reproduces such a thread: `thread_create` and `pthread_create_suspended_np` give readable registers |
| Number each request to take a page, and let only the thread it names answer | Wine blocks the signal during server calls, so it can arrive when another page is being tried. Without the check, `takeover.c late` ended in the same abort in one of two runs |
| Take the page while holding Wine's memory lock | Otherwise Wine can change its protection at the same moment and undo it |
| Change protections around the page, never with execute permission on it first | Another thread could start to run on it in between |
| Forget the page when the program frees it | The address can belong to something else later |
| Find out where a thread is by asking it in a signal handler, not with `thread_get_state` | Under Rosetta that call can abort or hang the process when a signal comes for the thread at the same moment, with no code of ours involved. Without a signal, 4 runs of more than 83,000 reads each were fine. The pause still reads registers, but only of threads that are not asleep. Test: `takeover.c signals` |
| Resume when a fault on the page is reported at `_sigtramp` | Another signal came at the same moment. Its handler runs first, then the thread faults again at the right place. Without this the fault counts as the program's own. Test: `flow.c` with `signals` |
| Give the page back when the trap flag is set | Only the processor can raise the single-step exception |
| A nested fault handler returns into `landing()` | Under Rosetta, `siglongjmp` out of a nested handler breaks the process |
| Look for the page whose bytes change | Samples alone can lead to wrong pages first |
| Compare the bytes in memory on every use of a decoded instruction | The program may change its own code |
| Keep the decoded instructions | 99% of the instructions run are off the page; without the cache (25 M/s, not 100 M/s) nothing is gained |
| Answer `cpuid` with the processor's own answer | Blink claims AVX |
| Leave AVX, x87 and MMX to Rosetta | Their registers are not carried over |

## Limits

- Not tested: playing by hand, playing for longer than 10 minutes, fighting, other games, 32-bit programs (never enabled).
- BlackCipher started after the page was given back, so whether it accepts a page
  without execute permission is unknown.
- If taking the page needs a lock that a paused thread holds, the pause ends after 5 ms and the page is taken without it. Another thread on the page at that moment would still make Rosetta abort. Not seen in the tests.
- `takeover.c late` ended once in Rosetta's `unexpectedly need to EmulateForward` in about 210 runs with this version, and not at all in
  about 210 with the one before (`b0a0ea9`). The cause is not known, and neither is whether the older one can do it too.
- The signal that asks a thread for its position ends a `sleep()` in it early. Only threads that use a tenth of a core or more get it.
- `GetThreadContext` and `SuspendThread` on an interpreted thread wait up to about 40 ms: a test program stopped one 1,601 times in 8 s, and always saw an address of its own.
- A page whose thread never answers the signal is asked for again until the detector ends (10 minutes).
- Most SSE instructions were not compared with Rosetta.
- `movsxd r32` without REX.W and the flags of a failed `cmpxchg` differ between Rosetta and Blink.
  Blink follows Intel's manual as I read it; not checked on an Intel machine.

## Programs that need Wine

`tests/fixtures/page-interpreter/` also has five Windows programs. Build them with llvm-mingw, run them with
`CYDER_PAGE_INTERP=<name>.exe` and compare with `CYDER_PAGE_INTERP=0`.

| Program | Expected |
|---|---|
| `context.c` | All lines `OK`; nothing of ours near the program at the end |
| `safeguards.c`, with `CYDER_PAGE_INTERP_PAGE=146A13000` | Same output on and off, except the time |
| `detector-test.c` | Page found, used, given back; one write fault |
| `false-alarm-test.c` | Breakpoints only: the page is refused |
| `wrong-page-first.c` | The breakpoint page is refused; later rounds take 0 to 20 ms instead of about 1.8 s |
