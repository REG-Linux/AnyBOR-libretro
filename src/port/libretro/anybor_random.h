/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 retrodiv <retrodiv@proton.me> */
#ifndef OBOR_RANDOM_IMPLEMENTATION_H
#define OBOR_RANDOM_IMPLEMENTATION_H
#include <stdint.h>
#include <stdlib.h>

/* libc's global rand state lives outside the core's snapshot regions.
 * Keep the game's generator in engine-owned data instead. The Windows
 * sequence and glibc's default 128-byte sequence match their libc controls;
 * the early Android family uses its libc's additive sequence. */
#if defined(__ANDROID__) && defined(OBOR_ENGINE_BUILD) && OBOR_ENGINE_BUILD == 4086
#include "anybor_random_additive.h"
#elif defined(_WIN32)
static unsigned int obor_random_seed = 1;

void obor_srand(unsigned int seed)
{
    obor_random_seed = seed;
}

int obor_rand(void)
{
    obor_random_seed = obor_random_seed * 214013u + 2531011u;
    return (int)((obor_random_seed >> 16) & 32767u);
}
#else
/* glibc's random() with its default 128-byte state, in portable code: musl,
 * macOS and the rest get the same sequence (lockstep netplay pairs devices
 * across libcs), and it is the one the original Linux builds had. */
static int32_t obor_random_state[31];
static int obor_random_front, obor_random_rear, obor_random_initialized;

static int32_t obor_random_next(void)
{
    uint32_t value = (uint32_t)obor_random_state[obor_random_front] +
                     (uint32_t)obor_random_state[obor_random_rear];
    obor_random_state[obor_random_front] = (int32_t)value;
    if (++obor_random_front == 31) obor_random_front = 0;
    if (++obor_random_rear == 31) obor_random_rear = 0;
    return (int32_t)(value >> 1);
}

void obor_srand(unsigned int seed)
{
    int32_t word = (int32_t)(seed ? seed : 1u);
    obor_random_state[0] = word;
    for (int i = 1; i < 31; ++i) {
        /* state[i] = 16807 * state[i - 1] % 2147483647, as glibc wraps it */
        int32_t hi = word / 127773, lo = word % 127773;
        word = (int32_t)(uint32_t)((int64_t)16807 * lo - (int64_t)2836 * hi);
        if (word < 0) word += 2147483647;
        obor_random_state[i] = word;
    }
    obor_random_front = 3;
    obor_random_rear = 0;
    for (int i = 0; i < 310; ++i) obor_random_next();
    obor_random_initialized = 1;
}

int obor_rand(void)
{
    if (!obor_random_initialized) obor_srand(1);
    return obor_random_next();
}
#endif
#endif
