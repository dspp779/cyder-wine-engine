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

#define CYDER_PAGE_INTERP_VERSION 1

struct cyder_page_interp_host
{
    unsigned int version;
    int  (*page_prot)( void *addr );    /* PROT_* bits the program sees, 0 if not committed */
    void (*restore)( void *addr );      /* put back the protection Wine has on record */
};

struct cyder_page_interp_ops
{
    int  (*fault)( ucontext_t *context, siginfo_t *info, void *teb ); /* 1: resume, 0: Wine handles it */
    void (*protect)( void *base, size_t size, int unix_prot );        /* after every protection change */
};

/* NULL if the interpreter cannot be used */
typedef const struct cyder_page_interp_ops *(*cyder_page_interp_start_func)( const struct cyder_page_interp_host *host );

#endif
