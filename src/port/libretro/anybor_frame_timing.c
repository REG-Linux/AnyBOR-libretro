/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/*
 * Opt-in per-frame timing. Set OBOR_FRAME_TIMING=1 and every 300 presented
 * frames one line goes to stderr with the average and worst ms per frame of:
 *   logic    engine time not covered below (game logic, scripts, mixing)
 *   sprites  putsprite: plain, blend (drawmethod alpha), fx (other drawmethod)
 *   screens  putscreen (backgrounds, layers, panels, script screens)
 *   queue    spriteq_draw minus the sprites/screens it drew (sort, boxes)
 *   convert  engine screen -> XRGB8888 for the frontend
 *   frontend time outside the engine coroutine (RetroArch, glue, audio)
 * then "modes": ms per frame by blend mode for sprites (s) and screens (b):
 * 1 screen, 2 multiply, 3 overlay, 4 hardlight, 5 dodge, 6 half/channel,
 * t tint.
 *
 * On Linux the engine partial link wraps putsprite, putscreen and
 * spriteq_draw (DRAW_WRAPS in Makefile.libretro). All state sits in obor_rt,
 * which savestates and pristine resets never copy, and is only read for
 * reporting, so timing cannot change emulation.
 */
#include "libretroport.h"
#include "anybor_frame_timing.h"
#include "anybor_runtime.h"
#include "types.h"
#include "screen.h"
#include "sprite.h"
#include "spriteq.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { FT_PLAIN, FT_BLEND, FT_FX, FT_SCREEN, FT_QUEUE, FT_CONVERT,
       FT_LOGIC, FT_ENGINE, FT_FRONTEND, FT_N };
static const char *const ft_names[FT_N] = {
    "plain", "blend", "fx", "screens", "queue", "convert",
    "logic", "engine", "frontend" };

#define FT_MODES 8 /* drawmethod alpha 0-6, 7 tint */
#define FT_WINDOW 300
#define FT_GAP_NS 250000000ULL /* longer frontend pauses: menu, load */

static struct {
    int state; /* 0 unknown, 1 off, 2 on */
    int depth, in_queue, frame_pending;
    uint64_t slice_begin, out_at;
    uint64_t cur[FT_N], queue_total, queue_inner;
    unsigned cur_sprites, cur_blended;
    uint64_t sum[FT_N], max[FT_N];
    uint64_t mode_sprite[FT_MODES], mode_screen[FT_MODES];
    unsigned long sprites, blended;
    unsigned frames;
    int width, height, pixelformat;
} ft OBOR_RUNTIME;

static uint64_t ft_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int ft_on(void)
{
    if (!ft.state) {
        const char *value = getenv("OBOR_FRAME_TIMING");
        ft.state = value && *value && *value != '0' ? 2 : 1;
    }
    return ft.state == 2;
}

uint64_t obor_ft_begin(void)
{
    return ft_on() ? ft_now() : 0;
}

void obor_ft_convert(uint64_t begin, int width, int height, int pixelformat)
{
    if (!begin)
        return;
    ft.cur[FT_CONVERT] += ft_now() - begin;
    ft.width = width;
    ft.height = height;
    ft.pixelformat = pixelformat;
    ft.frame_pending = 1;
}

static double ft_ms(uint64_t ns) { return (double)ns / 1e6; }

static void ft_report(void)
{
    double n = (double)ft.frames;
    int bpp = ft.pixelformat == PIXEL_32 ? 32 : ft.pixelformat == PIXEL_16 ? 16 : 8;
    uint64_t sprites = ft.sum[FT_PLAIN] + ft.sum[FT_BLEND] + ft.sum[FT_FX];
    fprintf(stderr,
        "[AnyBOR timing] engine %d (game %u) %dx%d %dbpp, %u frames, ms avg/max:"
        " logic %.3f/%.3f sprites %.3f (plain %.3f blend %.3f fx %.3f)",
        OBOR_ENGINE_BUILD, (unsigned)obor_profile_build, ft.width, ft.height,
        bpp, ft.frames, ft_ms(ft.sum[FT_LOGIC]) / n, ft_ms(ft.max[FT_LOGIC]),
        ft_ms(sprites) / n, ft_ms(ft.sum[FT_PLAIN]) / n,
        ft_ms(ft.sum[FT_BLEND]) / n, ft_ms(ft.sum[FT_FX]) / n);
    for (int i = FT_SCREEN; i < FT_N; ++i) {
        if (i == FT_LOGIC)
            continue;
        fprintf(stderr, " %s %.3f/%.3f", ft_names[i], ft_ms(ft.sum[i]) / n,
                ft_ms(ft.max[i]));
    }
    fprintf(stderr, " | %.0f sprites/frame, %.0f blended, engine %.0f%% of 16.7 ms",
            (double)ft.sprites / n, (double)ft.blended / n,
            ft_ms(ft.sum[FT_ENGINE]) / n / 16.667 * 100.0);
    static const char mode_names[FT_MODES] = "0123456t";
    int any = 0;
    for (int kind = 0; kind < 2; ++kind)
        for (int m = 1; m < FT_MODES; ++m) {
            uint64_t v = kind ? ft.mode_screen[m] : ft.mode_sprite[m];
            if (ft_ms(v) / n < 0.05)
                continue;
            fprintf(stderr, "%s %c%c %.2f", any++ ? "," : " | modes",
                    kind ? 'b' : 's', mode_names[m], ft_ms(v) / n);
        }
    fputc('\n', stderr);
    memset(ft.mode_sprite, 0, sizeof(ft.mode_sprite));
    memset(ft.mode_screen, 0, sizeof(ft.mode_screen));
    memset(ft.sum, 0, sizeof(ft.sum));
    memset(ft.max, 0, sizeof(ft.max));
    ft.sprites = ft.blended = 0;
    ft.frames = 0;
}

static void ft_close_frame(void)
{
    uint64_t *c = ft.cur;
    uint64_t queue = ft.queue_total > ft.queue_inner ? ft.queue_total - ft.queue_inner : 0;
    uint64_t drawn = c[FT_PLAIN] + c[FT_BLEND] + c[FT_FX] + c[FT_SCREEN] + queue + c[FT_CONVERT];
    c[FT_QUEUE] = queue;
    c[FT_LOGIC] = c[FT_ENGINE] > drawn ? c[FT_ENGINE] - drawn : 0;
    for (int i = 0; i < FT_N; ++i) {
        ft.sum[i] += c[i];
        if (c[i] > ft.max[i])
            ft.max[i] = c[i];
    }
    ft.sprites += ft.cur_sprites;
    ft.blended += ft.cur_blended;
    memset(ft.cur, 0, sizeof(ft.cur));
    ft.queue_total = ft.queue_inner = 0;
    ft.cur_sprites = ft.cur_blended = 0;
    ft.frame_pending = 0;
    if (++ft.frames >= FT_WINDOW)
        ft_report();
}

void obor_ft_yield_out(void)
{
    if (!ft_on())
        return;
    uint64_t now = ft_now();
    if (ft.slice_begin)
        ft.cur[FT_ENGINE] += now - ft.slice_begin;
    ft.out_at = now;
    if (ft.frame_pending)
        ft_close_frame();
}

void obor_ft_yield_in(void)
{
    if (!ft_on())
        return;
    uint64_t now = ft_now();
    if (ft.out_at && now - ft.out_at < FT_GAP_NS)
        ft.cur[FT_FRONTEND] += now - ft.out_at;
    ft.slice_begin = now;
}

#if defined(OBOR_DRAW_TIMING) && OBOR_DRAW_TIMING

/* The enable test each engine's own putsprite applies. */
static int ft_drawmethod_enabled(const s_drawmethod *dm)
{
    if (!dm)
        return 0;
#if OBOR_ENGINE_BUILD >= 8028
    return (dm->config & DRAWMETHOD_CONFIG_ENABLED) != 0;
#elif OBOR_ENGINE_BUILD >= 7533
    return obor_profile_build >= 7567 ? (dm->config & DRAWMETHOD_CONFIG_ENABLED) != 0
                                      : dm->flag != 0;
#elif OBOR_ENGINE_BUILD == 3400
    return !(obor_profile_build >= 3451 && !dm->flag);
#else
    return dm->flag != 0;
#endif
}

/* Blend mode of an enabled drawmethod: alpha 1-6, FT_MODES-1 for tint. */
static int ft_mode(const s_drawmethod *dm)
{
    if (!ft_drawmethod_enabled(dm))
        return 0;
#if OBOR_ENGINE_BUILD != 3400
    if (dm->tintmode > 0)
        return FT_MODES - 1;
#endif
    return dm->alpha > 0 && dm->alpha < FT_MODES - 1 ? dm->alpha : 0;
}

static uint64_t ft_add(int bucket, uint64_t begin)
{
    uint64_t spent = ft_now() - begin;
    ft.cur[bucket] += spent;
    if (ft.in_queue)
        ft.queue_inner += spent;
    return spent;
}

void __real_putsprite(int x, int y, s_sprite *sprite, s_screen *screen, s_drawmethod *drawmethod);
void __wrap_putsprite(int x, int y, s_sprite *sprite, s_screen *screen, s_drawmethod *drawmethod)
{
    if (!ft_on() || ft.depth) {
        __real_putsprite(x, y, sprite, screen, drawmethod);
        return;
    }
    int bucket = FT_PLAIN, mode = ft_mode(drawmethod);
    if (ft_drawmethod_enabled(drawmethod))
        bucket = drawmethod->alpha > 0 ? FT_BLEND : FT_FX;
    ++ft.cur_sprites;
    ft.cur_blended += bucket == FT_BLEND;
    ++ft.depth;
    uint64_t begin = ft_now();
    __real_putsprite(x, y, sprite, screen, drawmethod);
    ft.mode_sprite[mode] += ft_add(bucket, begin);
    --ft.depth;
}

void __real_putscreen(s_screen *dest, s_screen *src, int x, int y, s_drawmethod *drawmethod);
void __wrap_putscreen(s_screen *dest, s_screen *src, int x, int y, s_drawmethod *drawmethod)
{
    if (!ft_on() || ft.depth) {
        __real_putscreen(dest, src, x, y, drawmethod);
        return;
    }
    int mode = ft_mode(drawmethod);
    ++ft.depth;
    uint64_t begin = ft_now();
    __real_putscreen(dest, src, x, y, drawmethod);
    ft.mode_screen[mode] += ft_add(FT_SCREEN, begin);
    --ft.depth;
}

#if OBOR_ENGINE_BUILD == 3400
#define FT_QUEUE_PARAMS s_screen *screen, int newonly, int minz, int maxz
#define FT_QUEUE_ARGS screen, newonly, minz, maxz
#else
#define FT_QUEUE_PARAMS s_screen *screen, int newonly, int minz, int maxz, int dx, int dy
#define FT_QUEUE_ARGS screen, newonly, minz, maxz, dx, dy
#endif

void __real_spriteq_draw(FT_QUEUE_PARAMS);
void __wrap_spriteq_draw(FT_QUEUE_PARAMS)
{
    if (!ft_on() || ft.in_queue || ft.depth) {
        __real_spriteq_draw(FT_QUEUE_ARGS);
        return;
    }
    ft.in_queue = 1;
    uint64_t begin = ft_now();
    __real_spriteq_draw(FT_QUEUE_ARGS);
    ft.queue_total += ft_now() - begin;
    ft.in_queue = 0;
}

#endif /* OBOR_DRAW_TIMING */
