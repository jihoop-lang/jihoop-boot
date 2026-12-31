#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#if !defined(__linux__) || !defined(__x86_64__) || defined(__ILP32__)
#error The bootstrap host must be x86-64 Linux with 64-bit pointers
#endif

#define BOOT_LENGTH(a) ((int64_t)(sizeof(a) / sizeof((a)[0])))

static inline int64_t boot_syscall(int64_t n, int64_t a, int64_t b, int64_t c,
                                   int64_t d, int64_t e, int64_t f) {
    long r = syscall(n, a, b, c, d, e, f);
    return r == -1 ? -errno : r;
}

static inline int64_t boot_div(int64_t x, int64_t y, int rem) {
    if (!y || (x == INT64_MIN && y == -1)) abort();
    return rem ? x % y : x / y;
}

static inline uint64_t boot_udiv(uint64_t x, uint64_t y, int rem) {
    if (!y) abort();
    return rem ? x % y : x / y;
}
