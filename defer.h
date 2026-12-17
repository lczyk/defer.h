#ifndef DEFER_H
#define DEFER_H

#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>

#define DEFER_H_VERSION "0.1.0"

#ifndef DEFER_MAX
#define DEFER_MAX 256
#endif

/* the keyword is part of C11 itself, whether or not <threads.h> exists */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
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
/* with nothing pending the switch jumps straight to the real return. this skips the frame
 * lookup and the setjmp */
#define DEFER_RETURN_                                                           \
    for (defer_unit_ *defer_r_ = defer_nu_ ? defer_ret_(__func__, defer_here_()) \
                                           : &defer_noop_;;)                     \
        switch (defer_r_->done)                                                  \
        case 0:                                                                  \
            for (; setjmp(defer_r_->jb) >= 0; defer_next_())                     \
                while (defer_r_->done)                                           \
                default:                                                         \
                    return
#define return DEFER_RETURN_
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

/**************************** self-test ****************************/
/* `#define DEFER_SELFTEST_IMPL` before including this to get the tests. run them from
 * your own main() with `return defer_selftest(argc, argv);` */

#ifdef DEFER_SELFTEST_IMPL

/* system headers must not see the `return` macro */
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#undef return
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define return DEFER_RETURN_
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

/* each test is a `test_*` function returning 0 on pass, listed in `defer_st_tests` at the bottom.
 * the functions under test sit right above the test that calls them.
 * the runner forks once per test, so no test sees state left behind by another */

static char defer_st_log[256], defer_st_why[600];
static const char *defer_st_cur;
static int defer_st_verbose;
static void say(const char *s) { strcat(defer_st_log, s); }

/* compares what was said so far against `want`, then clears it */
static int logged(const char *want) {
    int ok = !strcmp(defer_st_log, want);
    if (!ok) sprintf(defer_st_why, "want \"%s\", got \"%s\"", want, defer_st_log);
    defer_st_log[0] = 0;
    return ok;
}

/* -v has already printed the `Running ...` half of the line */
static void defer_st_failed(void) {
    if (!defer_st_verbose) printf("Running %s... ", defer_st_cur);
    puts("fail");
}

static int defer_st_expect_failed(const char *file, int line, const char *expr) {
    defer_st_failed();
    printf("    %s:%d: %s\n", file, line, expr);
    if (defer_st_why[0]) printf("    %s\n", defer_st_why);
    return 1;
}

#define expect(cond)                                                    \
    do {                                                                \
        if (!(cond)) return defer_st_expect_failed(__FILE__, __LINE__, #cond); \
    } while (0)

/**************************** basics ****************************/

static void lifo(void) {
    defer say("3");
    defer say("2");
    defer say("1");
    say("0");
    return;
}
static int test_lifo(void) {
    lifo();
    expect(logged("0123"));
    return 0;
}

static int early(int bail) {
    defer say("d");
    if (bail) return 1; /* the else must still bind to this if */
    else say("w");
    return 2;
}
static int test_early_return(void) {
    expect(early(1) == 1);
    expect(logged("d"));
    expect(early(0) == 2);
    expect(logged("wd"));
    return 0;
}

static void conditional(int c) {
    defer say("a");
    if (c) defer say("c");
    return;
}
static int test_conditional_defer(void) {
    conditional(0);
    expect(logged("a"));
    conditional(1);
    expect(logged("ca"));
    return 0;
}

struct point { int x, y; };
static struct point halved(struct point p) {
    defer say("d");
    return (struct point){p.x / 2, p.y / 2};
}
static int test_struct_return_value(void) {
    struct point h = halved((struct point){4, 6});
    expect(h.x == 2 && h.y == 3);
    expect(logged("d"));
    return 0;
}

static int sees_defer(void) {
    volatile int x = 1;
    defer x = 2;
    return x;
}
static int test_return_value_evaluated_after_defers(void) {
    expect(sees_defer() == 2);
    return 0;
}

static void late_write(void) {
    volatile int x = 0;
    defer say(x == 42 ? "42" : "stale");
    x = 42;
    return;
}
static int test_volatile_late_write(void) {
    late_write();
    expect(logged("42"));
    return 0;
}

/**************************** frames ****************************/

static void inner(void) {
    defer say("i");
    return;
}
static void no_defers(void) { say("n"); return; }
static void nested(void) {
    defer { say("a"); inner(); };
    no_defers(); /* its return must not run our defer */
    say("b");
    return;
}
static int test_nested_frames(void) {
    nested();
    expect(logged("nbai"));
    return 0;
}

static int depth(int n) {
    char tag[2];
    tag[0] = (char)('0' + n);
    tag[1] = 0;
    defer say(tag);
    if (n < 3) depth(n + 1);
    return n;
}
static int test_recursion(void) {
    expect(depth(0) == 0);
    expect(logged("3210"));
    return 0;
}

/**************************** functions without defers ****************************/
/* nothing is deferred in these, but every return still goes through the macro */

static int find(const int *xs, int n, int want) {
    int i;
    for (i = 0; i < n; i++)
        if (xs[i] == want) return i;
    return -1;
}
static int test_plain_return_in_loop(void) {
    int xs[] = {7, 8, 9};
    expect(find(xs, 3, 9) == 2);
    expect(find(xs, 3, 1) == -1);
    return 0;
}

static const char *name(int k) {
    switch (k) {
    case 0: return "zero";
    default: return "many";
    }
}
static int test_plain_return_in_switch(void) {
    expect(!strcmp(name(0), "zero"));
    expect(!strcmp(name(5), "many"));
    return 0;
}

static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int test_plain_recursion(void) {
    expect(fib(15) == 610);
    return 0;
}

static int plain_calls_in_block(void) {
    volatile int r = 0;
    defer r = fib(10);
    return r;
}
static int test_plain_calls_during_unwind(void) {
    expect(plain_calls_in_block() == 55);
    return 0;
}

/**************************** limits ****************************/

static int count_;
static void fill(int n) {
    int i;
    for (i = 0; i < n; i++) defer count_++;
    return;
}
static int test_defer_max_fits(void) {
    fill(DEFER_MAX);
    expect(count_ == DEFER_MAX);
    return 0;
}
static int test_overflow_aborts(void) {
    fill(DEFER_MAX + 1);
    return 0;
}

/**************************** runner ****************************/

#define T(fn) {#fn, fn, 0}
#define T_ABORTS(fn) {#fn, fn, 1}
static const struct defer_st_test {
    const char *name;
    int (*fn)(void);
    int aborts;
} defer_st_tests[] = {
    T(test_lifo),
    T(test_early_return),
    T(test_conditional_defer),
    T(test_struct_return_value),
    T(test_return_value_evaluated_after_defers),
    T(test_volatile_late_write),
    T(test_nested_frames),
    T(test_recursion),
    T(test_plain_return_in_loop),
    T(test_plain_return_in_switch),
    T(test_plain_recursion),
    T(test_plain_calls_during_unwind),
    T(test_defer_max_fits),
    T_ABORTS(test_overflow_aborts),
};

enum { DEFER_ST_ABORTED = 86, DEFER_ST_TIMEOUT_S = 10 };

/* exiting from the handler reports the abort without macos writing a crash report for it */
static void defer_st_on_abort(int sig) {
    (void)sig;
    _exit(DEFER_ST_ABORTED);
}

static int defer_st_run_forked(const struct defer_st_test *t) {
    int st, code;
    fflush(stdout);
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return 1;
    }
    if (pid == 0) {
        signal(SIGABRT, defer_st_on_abort);
        alarm(DEFER_ST_TIMEOUT_S);
        code = t->fn() != 0;
        fflush(stdout);
        _exit(code);
    }
    if (waitpid(pid, &st, 0) < 0) {
        perror("waitpid");
        return 1;
    }
    if (WIFSIGNALED(st)) {
        defer_st_failed();
        printf("    killed by signal %d%s\n", WTERMSIG(st), WTERMSIG(st) == SIGALRM ? " (timed out)" : "");
        return 1;
    }
    code = WEXITSTATUS(st);
    if (code == DEFER_ST_ABORTED && !t->aborts) {
        defer_st_failed();
        puts("    called abort()");
    }
    if (code == 0 && t->aborts) {
        defer_st_failed();
        puts("    expected it to abort()");
    }
    return t->aborts ? code != DEFER_ST_ABORTED : code != 0;
}

/* no fork here, so a debugger stays on the test */
static int defer_st_run_one(const char *name) {
    for (size_t i = 0; i < sizeof defer_st_tests / sizeof *defer_st_tests; i++) {
        const char *full = defer_st_tests[i].name;
        if (strcmp(full, name) && strcmp(full + strlen("test_"), name)) continue;
        defer_st_cur = full;
        defer_st_verbose = 1;
        printf("Running %s... ", full);
        fflush(stdout);
        int rc = defer_st_tests[i].fn();
        if (!rc) puts("pass");
        return rc;
    }
    fprintf(stderr, "no such test: %s (see --list)\n", name);
    return 2;
}

static void defer_st_usage(FILE *to, const char *argv0) {
    fprintf(to,
            "usage: %s [-v] [-l] [test_name]\n"
            "  -v, --verbose  print a line per test\n"
            "  -l, --list     list the tests and exit\n"
            "  -h, --help     show this help\n"
            "  test_name      run just this test, without forking\n",
            argv0);
}

static int defer_st_is(const char *arg, const char *short_, const char *long_) {
    return !strcmp(arg, short_) || !strcmp(arg, long_);
}

int defer_selftest(int argc, char **argv) {
    const size_t n = sizeof defer_st_tests / sizeof *defer_st_tests;
    size_t nfailed = 0;
    const char *only = NULL;

    for (int a = 1; a < argc; a++) {
        if (defer_st_is(argv[a], "-v", "--verbose")) {
            defer_st_verbose = 1;
        } else if (defer_st_is(argv[a], "-l", "--list")) {
            for (size_t i = 0; i < n; i++) puts(defer_st_tests[i].name);
            return 0;
        } else if (defer_st_is(argv[a], "-h", "--help")) {
            defer_st_usage(stdout, argv[0]);
            return 0;
        } else if (argv[a][0] != '-' && !only) {
            only = argv[a];
        } else {
            defer_st_usage(stderr, argv[0]);
            return 2;
        }
    }
    if (only) return defer_st_run_one(only);

    for (size_t i = 0; i < n; i++) {
        defer_st_cur = defer_st_tests[i].name;
        if (defer_st_verbose) printf("Running %s... ", defer_st_cur);
        if (defer_st_run_forked(&defer_st_tests[i])) nfailed++;
        else if (defer_st_verbose) puts("pass");
    }
    if (nfailed) printf("Self-test failed (%zu of %zu tests)\n", nfailed, n);
    else printf("Self-test passed (%zu tests)\n", n);
    return nfailed != 0;
}

/* clean up our defs */
#undef expect
#undef T
#undef T_ABORTS

#endif /* DEFER_SELFTEST_IMPL */

#endif /* DEFER_H */
