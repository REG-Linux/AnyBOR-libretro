/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/* musl has no mallinfo() or mallinfo2(). Engines 6391-8028 call them on
 * Linux for memory diagnostics only (log lines); zeroes read as unknown.
 * tools/build.py force-includes this into engine units on musl targets. The
 * struct is dlmalloc's (size_t fields) and sets its guard, so the bundled
 * dlmalloc reuses it instead of declaring a second one. */
#ifndef OBOR_MUSL_COMPAT_H
#define OBOR_MUSL_COMPAT_H
#if defined(__linux__) && !defined(__GLIBC__) && !defined(__ANDROID__) && !defined(__cplusplus)
#include <stddef.h>
#define _STRUCT_MALLINFO
#define STRUCT_MALLINFO_DECLARED 1
struct mallinfo {
    size_t arena, ordblks, smblks, hblks, hblkhd;
    size_t usmblks, fsmblks, uordblks, fordblks, keepcost;
};
static inline struct mallinfo mallinfo(void)
{
    struct mallinfo mi = { 0 };
    return mi;
}
/* 8028 */
struct mallinfo2 {
    size_t arena, ordblks, smblks, hblks, hblkhd;
    size_t usmblks, fsmblks, uordblks, fordblks, keepcost;
};
static inline struct mallinfo2 mallinfo2(void)
{
    struct mallinfo2 mi = { 0 };
    return mi;
}
#endif
#endif
