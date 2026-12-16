/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/* Kept apart from the engine headers: some #define time as a game variable. */
#include "anybor_time.h"

time_t obor_time(void)
{
    uint64_t ms;
    return obor_shared_time_ms(&ms) ? (time_t)(ms / 1000u) : time(NULL);
}

char *obor_ctime(time_t t)
{
    uint64_t ms;
    return obor_shared_time_ms(&ms) ? asctime(gmtime(&t)) : ctime(&t);
}
