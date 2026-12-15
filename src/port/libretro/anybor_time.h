/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
#ifndef ANYBOR_TIME_H
#define ANYBOR_TIME_H
#include <stdint.h>
#include <time.h>
/* The date and time content reads. Under netplay every player gets the
 * session's agreed start plus engine time, in UTC; otherwise the device's. */
int obor_shared_time_ms(uint64_t *ms);
time_t obor_time(void);
char *obor_ctime(time_t t);
#endif
