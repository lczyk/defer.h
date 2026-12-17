#include <stdio.h>
#include <stdlib.h>
#include "defer.h"

int work(const char *path) {
    char *buf = malloc(64);
    defer { free(buf); puts("freed buf"); };

    FILE *f = fopen(path, "r");
    if (!f) return 1;
    defer { fclose(f); puts("closed file"); };

    puts("working");
    return 0;
}

int main(void) {
    printf("-> %d\n", work("example.c"));
    printf("-> %d\n", work("/nonexistent"));
    return 0;
}
