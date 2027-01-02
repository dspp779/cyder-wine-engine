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

The page is in a section of the client that is both writable and executable: 2,650 pages, 10 MB. Of these, 2,643 change during
the start, nearly all of them only once, and 188 run. Only 12 are written to after they ran and then run again, which is
what makes Rosetta translate a page again:

| Page | Written to, then run again |
|---|---|
| `146A13000` | More than 1,000 times in the first 0.6 s, where the count stopped |
| `146AAE000` | 141 times in the whole start |
| `146AAF000` | 16 times |
| 9 others | 1 to 7 times each |

So one page causes nearly all of the delay: an earlier version that ran only this page from copies was about as fast as this one.

| Part of page `146A13000` | What was seen there |
|---|---|
| `483`-`5F6` | Variables: 128 bytes in this area changed |
| `623`-`FFB` | Code: 675 bytes ran, in pieces of 5 bytes, the size of a jump. Not confirmed that they are jumps |

The two do not overlap, so this code does not change itself. They are 45 bytes apart, and Rosetta keeps track of whole pages.
Measured on 2027-01-03 without an account: the pages in two runs, the parts of the page in one. Changes were found by
comparing the memory again and again, so short ones can be missing.

## What it does

1. Before the program starts, the largest block of memory that is both writable and executable loses its execute permission,
   on the Mac side only. Rosetta has nothing to translate there, so writes run at full speed. Windows still reports
   the block as executable and no byte of the program changes.
2. A jump into the block raises a fault. The fault handler copies the code that is about to run to an area of our
   own, and Rosetta runs the copy.
3. The block gets the protection Wine has on record after two seconds without such a fault, and 5 s after the start in any case.
   Then the copies are freed. Mabinogi uses the block until about 3 s after the start.

Code that cannot be copied gets the whole block back at once. That is as slow as without this library, but right.

**The permission is never taken away while the program runs.** Rosetta aborts if another thread is on a page at that moment.
At the start there is only one thread, and it is in the library. Giving the permission back is safe at any time.

### Copies

Rosetta is slow because code runs on a page that is written to. A copy on another page has the same effect at full speed, as
long as it is never out of date.

- Code is copied in blocks of up to 48 instructions, from the block and from the module around it. Blocks are joined as they are found.
- The program's bytes are read once for each block. The copy is made from them, and compares them with the memory each time before it runs,
  and again after an instruction that may have written to the rest of the block. When they differ, it is copied again.
- Only jumps, calls and returns are rewritten, and `lea` of an address that is too far away. Registers and the return
  addresses on the stack are the real ones.
- A fault or signal inside a copy is shown to Wine and the program with the real address and registers.
- The memory is writable or executable, never both. Each thread that uses the block gets 17.5 MB of address space from Wine when it first
  comes there, as close to the program as possible, so that Windows functions see it too. Mabinogi uses one, and about 6 MB of it. A full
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
| `CYDER_PAGE_INTERP_LOG=<file>` | Append what the library does to this file |
| `CYDER_PAGE_INTERP_PAGE=<hex>` | For tests: only this page, for as long as the program runs |

## Files

| Where | What |
|---|---|
| `patches/cyder-ntdll-page-interpreter.patch` | Hooks in ntdll's Mac side; no Windows DLL changes |
| `runtime/page-interpreter/page_interp.c` | Fault handler; takes the block and gives it back |
| `runtime/page-interpreter/page_copies.h` | Copies |
| `runtime/page-interpreter/insn.h` | Lengths of instructions |
| `scripts/build-cyder-page-interpreter.sh` | Builds the library |
| `tests/test-page-interpreter.sh` | Wiring, patch round-trip, and everything below that needs no Wine |

No code from other projects. `try_lock` and `unlock` in the hooks are not used by this version.

## Results

Apple M4, macOS 27.2.1, 2027-01-02.

| | No fix | This version |
|---|---|---|
| Client without an account, until it ends by itself | 228 s | 9, 9 and 9 s |
| With an account, client started to window | about 230 s | 12 s (one login) |

- **Memory:** import table, variables, work page and sort buffer at the end were identical to a run without the library in all three runs.
- **Login:** done with the prototype of this version, which differs in cleanup and in what happens if the program frees a part of the block.
  The block was last used 3.1 s after the start and given back after 5.1 s. BlackCipher started after 11 s. The game stayed
  connected at character selection for 8 min 28 s and was closed normally. The game world was not entered.
- **Stress:** `takeover.c shared` 120 runs, `killed` 40, `part` 40: no abort.
- **Instruction lengths:** compared with the decoder of Blink, used by earlier versions: 0 differences in 120,843 instructions
  that Mabinogi's client ran from copies. In 17 million random ones only `mov` to and from control and debug
  registers differed; those are refused now. LLVM agreed on 54,000 random ones, apart from prefixes it prints on their own.

### Tried and given up

| Idea | Result |
|---|---|
| Interpret the page | 37 s instead of 9 s, and needs an interpreter |
| Find the page while the program runs, by watching Rosetta's `com.apple.rosetta.exceptionserver` thread and sampling the program's threads | As fast, but twice the code in `page_interp.c`, and a rare abort when the page is taken |
| Each page of the block either writable or executable, and only the one that switches most runs from copies | Finds the page after 0.6 s. With a second thread on the page Rosetta aborted in 40 of 40 runs. Switching only while other threads sleep did not help |

### Problems found in earlier versions, each with a test that failed on them

| Problem | Test |
|---|---|
| The program's bytes were read up to three times for one block. A change by another thread in between was missed for good: 16 of 40 | `changes.c` |
| `maskmovdqu` that wrote to the code just after it was not noticed | `changes.c` |
| The same for writes through `r12` | `flow.c` |
| A thread that was ended in the fault handler made the next one that came to the page hang | `takeover.c killed` |
| After about 58 random programs the area was full, and the rest of them were interpreted without notice | `flow.c`, now with 200 programs |
| A page was taken while the program ran. Rosetta aborted once in 375 test runs, and the right page had to be guessed | `takeover.c shared`: the block is taken before the program starts |

### Anti-cheat sessions

The game's anti-cheat (NGS) ended three sessions in the game world after about 7 minutes: two with an interpreter in place of the copies, one
with the normal engine without any of this. So this library is not needed for the disconnect, and does not
cure it. The cause is not known. Sessions at character selection were not cut off. The copies were not tested in the game world.

## Rules worth keeping

| Rule | Why |
|---|---|
| Never take the execute permission away while the program runs | Rosetta aborts with `unexpectedly need to EmulateForward` if another thread is on the page |
| Give the block back before BlackCipher starts, at 9 to 11 s | Whether it accepts a block without execute permission is unknown |
| Change protections around the block, never with execute permission on it first | A thread could start to run there in between, and taking the permission away again would abort |
| Give back the whole block when the program frees a part of it | The address can belong to something else later, and the rest still has to run. Test: `takeover.c part` |
| Do not ask for another thread's registers with `thread_get_state` | Under Rosetta that call can abort or hang the process when a signal comes for the thread at the same moment, with no code of ours involved |
| Resume when a fault in the block is reported at `_sigtramp` | Another signal came at the same moment. Its handler runs first, then the thread faults again at the right place. Without this the fault counts as the program's own. Test: `flow.c` with `signals` |
| Give the block back when the trap flag is set | Only the processor can raise the single-step exception |
| Read the program's bytes once for each block of code | See the problems above |
| No endless wait for a thread in the fault handler | It may have been ended there. After 2 s the memory is left in place instead of freed |
| Forget where the copies were 10 s after freeing them | The program may get memory at the same address |

## Limits

- Not tested: the game world with copies, playing by hand, other games, other Macs and macOS versions.
- A Mac that needs more than 5 s for the slow part runs the rest of it slowly. Here it takes about 3 s.
- Only one block, and only memory that is writable and executable when the program starts. Generated code is not helped.
- No help for 32-bit programs (never enabled), for a block with AVX or x87 code that runs in the first seconds, or for code that really changes all the time.
- Every call into the block from outside its module costs a fault of about 5 to 20 us. Mabinogi makes about 1,500.
- At most 32 threads can use the block; after that it is given back.

## Programs that need Wine

`tests/fixtures/page-interpreter/` also has two Windows programs. Build them with llvm-mingw, run them with
`CYDER_PAGE_INTERP=<name>.exe` and compare with `CYDER_PAGE_INTERP=0`.

| Program | Expected |
|---|---|
| `context.c` | All lines `OK`; nothing of ours near the program at the end |
| `safeguards.c`, with `CYDER_PAGE_INTERP_PAGE=146A13000` | Same output on and off, except the time |
