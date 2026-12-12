/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/* Opt-in per-frame timing (OBOR_FRAME_TIMING=1): where an engine frame's
 * time goes, printed to stderr every 300 frames. Host-only measurement:
 * nothing it reads or keeps reaches the game or a savestate. */
#ifndef OBOR_FRAME_TIMING_H
#define OBOR_FRAME_TIMING_H
#include <stdint.h>

/* 0 when timing is off */
uint64_t obor_ft_begin(void);
/* colour conversion of the presented screen; marks a frame */
void obor_ft_convert(uint64_t begin, int width, int height, int pixelformat);
/* around the engine coroutine's yield to the frontend */
void obor_ft_yield_out(void);
void obor_ft_yield_in(void);

#endif
