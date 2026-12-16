#ifndef DEFER_H
#define DEFER_H

#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>

#define DEFER_H_VERSION "0.1.0"

#ifndef DEFER_MAX
#define DEFER_MAX 256
#endif

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && !defined(__STDC_NO_THREADS__)
#define DEFER_TLS_ _Thread_local
#else
#define DEFER_TLS_
#endif

typedef struct {
    jmp_buf jb;
    const char *func;
    uintptr_t frame;
    int done;
} defer_unit_;

/* stacks (as in, LIFOs) to keep track of defers, and which returns are
* currently unwinding them */
static DEFER_TLS_ defer_unit_ defer_units_[DEFER_MAX], defer_rets_[DEFER_MAX];
static DEFER_TLS_ int defer_nu_, defer_nr_;
static DEFER_TLS_ defer_unit_ defer_noop_ = {.func = "", .done = 1};

/* get the pointer of a char one call frame down from this func's caller. c will
* (hopefully) land at a the same offset from the caller's stack pointer (so far
* that indeed seems to be true) and so every defer can identify where it is. */
static uintptr_t defer_here_impl_(void) {
    char c;
    volatile uintptr_t here = (uintptr_t)(void *)&c;
    return here;
}
/* call through volatile pointer to stop inlining which would royally mess this up */
static uintptr_t (*volatile defer_here_)(void) = defer_here_impl_;

static defer_unit_ *defer_push_(defer_unit_ *stk, int *n, const char *func, uintptr_t frame) {
    if (*n == DEFER_MAX) abort();
    stk[*n].func = func;
    stk[*n].frame = frame;
    stk[*n].done = 0;
    return &stk[(*n)++];
}

/* check whether the defer on top of the stack belongs to this caller */
static int defer_pending_(const char *func, uintptr_t frame) {
    return defer_nu_ && defer_units_[defer_nu_ - 1].frame == frame
        && defer_units_[defer_nu_ - 1].func == func;
}


static defer_unit_ *defer_ret_(const char *func, uintptr_t frame) {
    /* top defer is not ours. we're done here */
    if (!defer_pending_(func, frame)) return &defer_noop_;
    return defer_push_(defer_rets_, &defer_nr_, func, frame);
}

/* jump into the returning frame's next defer, or back to its return once none are left */
static void defer_next_(void) {
    defer_unit_ *r = &defer_rets_[defer_nr_ - 1];
    if (defer_pending_(r->func, r->frame))
        longjmp(defer_units_[--defer_nu_].jb, 1);
    defer_nr_--;
    r->done = 1;
    longjmp(r->jb, 1);
}

/* on first pass setjmp gives 0 so the block is skipped. defer_next_ later
* longjmps back with 1 */
#define defer                                                                       \
    switch (setjmp(defer_push_(defer_units_, &defer_nu_, __func__, defer_here_())->jb)) \
    case 1:                                                                         \
        for (;; defer_next_())

/* let's redefine 'return'. what could possibly go wrong(?). this expands `return <expr>;` into a single statement ending in the real `return`. the outer `for (;;)` scopes defer_r_ and tells the compiler control never falls off the end. <expr> is evaluated after all defers have run */
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#elif defined(__GNUC__)
/* gcc flags every local in any function that calls setjmp, which is now every function
 * with a return. hence the digagnostic is left off for the rest of the TU. ``*/
#pragma GCC diagnostic ignored "-Wclobbered"
#endif
#define return                                                                  \
    for (defer_unit_ *defer_r_ = defer_ret_(__func__, defer_here_());;)          \
        for (; setjmp(defer_r_->jb) >= 0; defer_next_())                        \
            while (defer_r_->done)                                               \
                return
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#endif
