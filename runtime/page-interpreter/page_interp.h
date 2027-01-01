/*
 * Interface between ntdll.so and cyder-pageinterp.so.
 * patches/cyder-ntdll-page-interpreter.patch carries the same declarations;
 * change CYDER_PAGE_INTERP_VERSION in both when they change.
 */
#ifndef CYDER_PAGE_INTERP_H
#define CYDER_PAGE_INTERP_H

#include <signal.h>
#include <stddef.h>
#include <sys/ucontext.h>

#define CYDER_PAGE_INTERP_VERSION 2

struct cyder_page_interp_host
{
    unsigned int version;
    int  (*page_prot)( void *addr );    /* PROT_* bits the program sees, 0 if not committed */
    void (*restore)( void *addr );      /* put back the protection Wine has on record */
    int  (*try_lock)( void );           /* Wine's memory lock, which it holds for every change; 0 if busy */
    void (*unlock)( void );
};

struct cyder_page_interp_ops
{
    int  (*fault)( ucontext_t *context, siginfo_t *info, void *teb ); /* 1: resume, 0: Wine handles it */
    int  (*protect)( void *base, size_t size, int unix_prot );        /* instead of mprotect() */
    void (*mapped)( void *base, size_t size, int unix_prot );         /* after memory was mapped */
    void (*unmapped)( void *base, size_t size );                      /* before it is freed */
};

/* NULL if the interpreter cannot be used */
typedef const struct cyder_page_interp_ops *(*cyder_page_interp_start_func)( const struct cyder_page_interp_host *host );

#endif
