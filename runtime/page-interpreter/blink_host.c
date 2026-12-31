/*
 * Minimal direct-host-memory shim for embedding Blink's ISC-licensed x86-64
 * CPU interpreter core (the files listed in scripts/build-cyder-page-interpreter.sh) directly inside a live x86-64 process
 * (no page tables, no ELF loader, no Linux syscall layer).
 */
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "blink/assert.h"
#include "blink/bus.h"
#include "blink/flag.h"
#include "blink/machine.h"
#include "blink/macros.h"
#include "blink/signal.h"
#include "blink/syscall.h"
#include "blink/tunables.h"

/* Direct 1:1 linear mapping: guest virtual address == host virtual address */
int64_t g_skew = 0;

void SetReadAddr(struct Machine *m, i64 addr, u32 size) {
    (void)m; (void)addr; (void)size;
}

void SetWriteAddr(struct Machine *m, i64 addr, u32 size) {
    (void)m; (void)addr; (void)size;
}

u8 *LookupAddress2(struct Machine *m, i64 virt, u64 mask, u64 need) {
    (void)m; (void)mask; (void)need;
    return (u8 *)(uintptr_t)virt;
}

u8 *LookupAddress(struct Machine *m, i64 virt) {
    (void)m;
    return (u8 *)(uintptr_t)virt;
}

u8 *GetAddress(struct Machine *m, i64 v) {
    (void)m;
    return (u8 *)(uintptr_t)v;
}

u8 *ResolveAddress(struct Machine *m, i64 v) {
    (void)m;
    return (u8 *)(uintptr_t)v;
}

u8 *ReserveAddress(struct Machine *m, i64 v, size_t n, bool writable) {
    (void)m; (void)n; (void)writable;
    return (u8 *)(uintptr_t)v;
}

u8 *AccessRam(struct Machine *m, i64 v, size_t n, void *p[2], u8 *tmp, bool d) {
    (void)m; (void)n; (void)p; (void)tmp; (void)d;
    return (u8 *)(uintptr_t)v;
}

u8 *Load(struct Machine *m, i64 v, size_t n, u8 *b) {
    (void)m; (void)n; (void)b;
    return (u8 *)(uintptr_t)v;
}

u8 *BeginStore(struct Machine *m, i64 v, size_t n, void *p[2], u8 *b) {
    (void)m; (void)n; (void)p; (void)b;
    return (u8 *)(uintptr_t)v;
}

void EndStore(struct Machine *m, i64 v, size_t n, void *p[2], u8 *b) {
    (void)m; (void)v; (void)n; (void)p; (void)b;
}

void CommitStash(struct Machine *m) {
    m->stashaddr = 0;
}

int CopyFromUser(struct Machine *m, void *dst, i64 src, u64 n) {
    (void)m;
    memcpy(dst, (const void *)(uintptr_t)src, n);
    return 0;
}

int CopyFromUserRead(struct Machine *m, void *dst, i64 src, u64 n) {
    (void)m;
    memcpy(dst, (const void *)(uintptr_t)src, n);
    return 0;
}

int CopyToUser(struct Machine *m, i64 dst, void *src, u64 n) {
    (void)m;
    memcpy((void *)(uintptr_t)dst, src, n);
    return 0;
}

int CopyToUserWrite(struct Machine *m, i64 dst, void *src, u64 n) {
    (void)m;
    memcpy((void *)(uintptr_t)dst, src, n);
    return 0;
}

i64 ConvertHostToGuestAddress(struct System *s, void *host, u64 *pte) {
    (void)s;
    if (pte) *pte = PAGE_V | PAGE_U | PAGE_RW;
    return (i64)(uintptr_t)host;
}

void *AllocateBig(size_t n, int prot, int flags, int fd, off_t off) {
    (void)prot; (void)flags; (void)fd; (void)off;
    void *p = NULL;
    if (posix_memalign(&p, 4096, n) != 0) return NULL;
    memset(p, 0, n);
    return p;
}

void CollectGarbage(struct Machine *m, size_t n) { (void)m; (void)n; }
void CollectPageLocks(struct Machine *m) { (void)m; }
void CheckForSignals(struct Machine *m) { (void)m; }
int ConsumeSignal(struct Machine *m, int *sig, bool *restartable) {
    (void)m; (void)sig; (void)restartable; return 0;
}
void DeliverSignal(struct Machine *m, int sig, int code) {
    (void)sig; (void)code;
    siglongjmp(m->onhalt, m->trapno ? m->trapno : kMachineFatalSystemSignal);
}
void TerminateSignal(struct Machine *m, int sig, int code) {
    (void)sig; (void)code;
    siglongjmp(m->onhalt, m->trapno ? m->trapno : kMachineFatalSystemSignal);
}
int UnXlatSignal(int sig) { return sig; }
int UnXlatSiCode(int sig, int code) { (void)sig; return code; }

void OpSyscall(P) {
    (void)rde; (void)disp; (void)uimm0;
    /* In Wine, hitting SYSCALL inside the interpreter means hand back to native! */
    RestoreIp(m);
    HaltMachine(m, kMachineEscape);
}

int WriteErrorString(const char *s) {
    if (s) return (int)write(2, s, strlen(s));
    return 0;
}

void Abort(void) {
    abort();
}

void AssertFailed(const char *file, int line, const char *expr) {
    fprintf(stderr, "Blink assert failed: %s:%d: %s\n", file, line, expr);
    abort();
}

/* AVX is left to Rosetta: page_interp.c stops before such an instruction. */
bool IsVexNonVector(u64 rde) {
    (void)rde;
    return false;
}

void OpVex(P) {
    (void)rde; (void)disp; (void)uimm0;
    RestoreIp(m);
    HaltMachine(m, kMachineEscape);
}
