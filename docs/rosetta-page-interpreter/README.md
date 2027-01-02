# The page library: Mabinogi's slow start under Rosetta

`cyder-pageinterp.so` shortens the start of Mabinogi's client (CyderBits#73) from about
230 s to 12 s. It is loaded only in that client. The name is from an earlier version that interpreted
the page; this one has no interpreter.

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
   own, and Rosetta runs the copy.
4. The page is kept only if Rosetta's thread goes quiet, not counting up to 12 us for each fault of ours. Otherwise it is given back.
5. A page unused for two seconds gets the protection Wine has on record. If Rosetta is quiet then, the copies are freed
   and the detector ends. Otherwise it looks for another page for up to 60 s. If it never took a page, it ends after ten minutes.

Code that cannot be copied gets the page back. That is as slow as without this library, but right.

### Copies

Rosetta is slow because code runs on a page that is written to. A copy on another page has the same effect at full speed, as
long as it is never out of date.

- Code is copied in blocks of up to 48 instructions, from the page and from the module around it. Blocks are joined as they are found.
- The program's bytes are read once for each block. The copy is made from them, and compares them with the memory each time before it runs,
  and again after an instruction that may have written to the rest of the block. When they differ, it is copied again.
- Only jumps, calls and returns are rewritten, and `lea` of an address that is too far away. Registers and the return
  addresses on the stack are the real ones.
- A fault or signal inside a copy is shown to Wine and the program with the real address and registers.
- The memory is writable or executable, never both. Each thread that uses the page gets 17.5 MB of address space from Wine when it first
  comes there, as close to the program as possible, so that Windows functions see it too. Mabinogi uses one, and about 4.5 MB of it. A full
  area is emptied and used again.
- To see whether a thread is still in a copy, the copies are made not executable for a moment; a thread in one goes back to the
  real address.
- `insn.h` finds the length and parts of an instruction. What it does not know, it refuses.

Transmeta's processors ("self-checking translations") and box64 treat such pages in a similar way.

## When it is on

Under Rosetta, in a 64-bit `client.exe` that has `Mabinogi.exe` in the same folder.
Other programs do not load the library, and Intel Macs never do.

| Variable | Meaning |
|---|---|
| `CYDER_PAGE_INTERP=0` | Off |
| `CYDER_PAGE_INTERP=<program>.exe` | On for that program instead of Mabinogi |
| `CYDER_PAGE_INTERP_LOG=<file>` | Append what the detector does to this file |
| `CYDER_PAGE_INTERP_PAGE=<hex>` | For tests: this page from the start, no detector |

## Files

| Where | What |
|---|---|
| `patches/cyder-ntdll-page-interpreter.patch` | Hooks in ntdll's Mac side; no Windows DLL changes |
| `runtime/page-interpreter/page_interp.c` | Fault handler and detector |
| `runtime/page-interpreter/page_copies.h` | Copies |
| `runtime/page-interpreter/insn.h` | Lengths of instructions |
| `scripts/build-cyder-page-interpreter.sh` | Builds the library |
| `tests/test-page-interpreter.sh` | Wiring, patch round-trip, and everything below that needs no Wine |

No code from other projects.

## Results

Apple M4, macOS 27.2.1, 2027-01-02.

| | No fix | This version | Earlier versions with copies |
|---|---|---|---|
| Client without an account, until it ends by itself | 228 s | 10, 9 and 9 s | 8, 9 and 10 s |
| With an account, client started to window | about 230 s | not tested | 11 s and 12 s (one login each) |

- **Memory:** import table, variables, work page and sort buffer at the end were identical to a run without the library in all three runs.
- **Instruction lengths:** compared with the decoder of Blink, used by earlier versions: 0 differences in 120,843 instructions
  that Mabinogi's client ran from copies. In 17 million random ones only `mov` to and from control and debug
  registers differed; those are refused now. LLVM agreed on 54,000 random ones, apart from prefixes it prints on their own.
- **The interpreter was not needed:** the earlier version never used it in that client.
- **Right page kept at the first try** in all six starts with the rule in step 4. The rule before it compared Rosetta's load before and after, and
  turned the right page away once in both logins; the second try worked.
- **Logins** with the earlier versions: the game stayed connected at character selection for 8 min 30 s and 16 min 16 s and was
  closed normally. In the second one the page was given back after 5 s and the memory after 6 s, before BlackCipher started (9 s).
  The game world was not entered.

### Problems found in earlier versions, each with a test that failed on them

| Problem | Test |
|---|---|
| The program's bytes were read up to three times for one block. A change by another thread in between was missed for good: 16 of 40 | `changes.c` |
| `maskmovdqu` that wrote to the code just after it was not noticed | `changes.c` |
| The same for writes through `r12` | `flow.c` |
| A thread that was ended in the fault handler made the next one that came to the page hang | `takeover.c killed` |
| After about 58 random programs the area was full, and the rest of them were interpreted without notice | `flow.c`, now with 200 programs |

### Anti-cheat sessions

The game's anti-cheat (NGS) ended three sessions in the game world after about 7 minutes: two with an interpreter in place of the copies, one
with the normal engine without any of this. So this library is not needed for the disconnect, and does not
cure it. The cause is not known. Sessions at character selection were not cut off. The copies were not tested in the game world.

## Rules worth keeping

| Rule | Why |
|---|---|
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
| Look for the page whose bytes change | Samples alone can lead to wrong pages first |
| Read the program's bytes once for each block | See the problems above |
| No endless wait for a thread in the fault handler | It may have been ended there. After 2 s the memory is left in place instead of freed |
| Forget where the copies were 10 s after freeing them | The program may get memory at the same address |

## Limits

- Not tested: this version with an account, the game world with copies, playing by hand, other games, other Macs and macOS versions.
- No help for 32-bit programs (never enabled), for pages with AVX or x87 code, or for code that really changes all the time.
- No gain if the page is called very often from outside its module, for example generated code in memory of its own: every such call
  costs a fault of about 5 to 20 us. `detector-test.c` takes 1.1 s for each round, about as long as without the library.
- One page at a time.
- An area belongs to a thread until the detector ends. At most 32 threads can use the page; after that it is given back.
- BlackCipher started after the page was given back, so whether it accepts a page
  without execute permission is unknown.
- If taking the page needs a lock that a paused thread holds, the pause ends after 5 ms and the page is taken without it. Another thread on the page at that moment would still make Rosetta abort. Not seen in the tests.
- Taking a page can still crash the program, rarely: `takeover.c late` ended in Rosetta's `unexpectedly need to EmulateForward` once in 195
  runs, at an address on the page itself. The interpreter version takes pages with the same code and had it once in about 210. The other
  six cases of `takeover.c` had no failure in 30 runs each. The cause is not known.
- The signal that asks a thread for its position ends a `sleep()` in it early. Only threads that use a tenth of a core or more get it.
- A page whose thread never answers the signal is asked for again until the detector ends (10 minutes).

## Programs that need Wine

`tests/fixtures/page-interpreter/` also has five Windows programs. Build them with llvm-mingw, run them with
`CYDER_PAGE_INTERP=<name>.exe` and compare with `CYDER_PAGE_INTERP=0`.

| Program | Expected |
|---|---|
| `context.c` | All lines `OK`; nothing of ours near the program at the end |
| `safeguards.c`, with `CYDER_PAGE_INTERP_PAGE=146A13000` | Same output on and off, except the time |
| `detector-test.c` | Page found, used, given back; one write fault. Not faster: see "Limits" |
| `false-alarm-test.c` | Breakpoints only: the page is refused |
| `wrong-page-first.c` | The changing page is taken, not the one with breakpoints. Not faster: see "Limits" |
