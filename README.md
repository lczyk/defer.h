# defer.c

`defer` in C99 w.out relying on any compiler extensions or any particular
compiler features (no `__attribute__((cleanup))`), no inline assembly and in
a single compiler pass. because sometimes the voices in your head won't stop
bothering you until you #-re-define `return` keyword...

single-header library with built-in self-tests. tested with gcc and clang on macos and linux, arm64 and x86-64.

## usage

```c
#include <stdio.h>
#include <stdlib.h>
#include "defer.h" // *really* wants to be last

int work(const char *path) {
    char *buf = malloc(64);
    defer { free(buf); puts("freed buf"); };

    FILE *f = fopen(path, "r");
    if (!f) return 1;
    defer { fclose(f); puts("closed file"); };

    puts("working");
    return 0;
}
```

```
$ cc example.c -o example && ./example
working
closed file
freed buf
-> 0
freed buf
-> 1
```

deferred blocks run in LIFO order when the function returns, on every `return`.
they run in the function's own frame, so they see its locals by name, struct
members and `&x` included. recursion, nested deferring calls, `defer` in a
loop and `if (c) defer { ... };` all work, but don't let this lul you into a false
sense of security.

by including this library, you opt into the defer handling for every function in
this particular translation unit. if you want to save your other functions from
what's happening here, put then in a different tu.

## footguns 🦶🔫

`longjmp` restores registers so anythig we want defer to see needs to be `volatile`. 

```c
int x = 0; // should actually be volatile
defer { printf("defer sees x=%d\n", x); x = 7; };
x = 42;
return x;
// -O0: defer sees x=42, returned 7
// -O2: defer sees x=0,  returned 42
```

NOTE: gcc's `-Wclobbered` would catch this, but it fires on every function with a
`return` (they all call `setjmp` now), so `defer.h` turns it off.

the return expression is evaluated *after* the deferred blocks. `return p->len;`
next to `defer { free(p); };` is a use after free.

falling off the end of a function skips its defers. that's `void` functions
without a final `return`, and `main` without `return 0`. it also leaves stale
entries behind, and a later call at the same depth can jump into them. fun!

don't `break` or `return` out of a deferred block. `break` drops you back into
the function body halfway through unwinding. `exit()`, `abort()` and `longjmp`ing
out of a function also skip its defers. `continue` *is* kinda fine since it just
moves on to the next defered block.

funciton IDing assumes each frame keeps a fixed size and it definitely won't
survive asan and stack frame addresses scrambling.

## testing

```
make test          # c99 / c11 at -O0 / -O2 with the host compiler (CC=..)
make test-docker   # gcc and clang, linux arm64 + amd64, in docker
make test-rosetta  # as x86-64 under rosetta, macos only
make test-all
```
