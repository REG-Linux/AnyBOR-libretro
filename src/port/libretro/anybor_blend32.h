/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/*
 * Row kernels for the 32-bit screen, multiply and half blends.
 *
 * The engines blend one pixel per call through a function pointer, and with
 * the optional 64 KB per-channel tables every pixel costs three scattered
 * loads; on small-cache ARM cores (Cortex-A7) that dominates fog and shadow
 * layers. These kernels use the formulas the tables are built from, so the
 * result is bit-identical: bytes 0-2 blended, byte 3 cleared, as _color()
 * leaves it. NEON or SSE2 handles four pixels at a time.
 *
 * Little-endian SIMD only: without either, plain C loses to the tables on
 * fast cores, so callers keep the per-pixel path.
 */
#ifndef ANYBOR_BLEND32_H
#define ANYBOR_BLEND32_H

#include <stdint.h>

#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && \
    (!defined(__BYTE_ORDER__) || __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#include <arm_neon.h>
#define OBOR_BLEND32_NEON 1
#else
#define OBOR_BLEND32_NEON 0
#endif

#if !OBOR_BLEND32_NEON && defined(__SSE2__)
#include <emmintrin.h>
#define OBOR_BLEND32_SSE2 1
#else
#define OBOR_BLEND32_SSE2 0
#endif

#define OBOR_BLEND32_ROWS (OBOR_BLEND32_NEON || OBOR_BLEND32_SSE2)

enum { OBOR_BLEND32_NONE, OBOR_BLEND32_SCREEN, OBOR_BLEND32_MULTIPLY,
       OBOR_BLEND32_HALF };

/* Longest gathered run handed to a row kernel at once. */
#define OBOR_BLEND32_CHUNK 64

static inline uint32_t obor_blend32_channel(int op, uint32_t s, uint32_t d)
{
    switch (op) {
    case OBOR_BLEND32_SCREEN: {
        uint32_t x = (s ^ 255) * (d ^ 255);
        return ((x + (x >> 8) + 1) >> 8) ^ 255; /* x / 255, exact here */
    }
    case OBOR_BLEND32_MULTIPLY:
        return (s * d) >> 8;
    default:
        return (s + d) >> 1;
    }
}

static inline uint32_t obor_blend32_pixel(int op, uint32_t s, uint32_t d)
{
    return obor_blend32_channel(op, s & 0xFF, d & 0xFF) |
           obor_blend32_channel(op, (s >> 8) & 0xFF, (d >> 8) & 0xFF) << 8 |
           obor_blend32_channel(op, (s >> 16) & 0xFF, (d >> 16) & 0xFF) << 16;
}

#if OBOR_BLEND32_NEON
static inline uint8x16_t obor_blend32_neon(int op, uint8x16_t s, uint8x16_t d)
{
    uint16x8_t lo, hi;
    if (op == OBOR_BLEND32_HALF)
        return vhaddq_u8(s, d);
    if (op == OBOR_BLEND32_SCREEN) {
        s = vmvnq_u8(s);
        d = vmvnq_u8(d);
    }
    lo = vmull_u8(vget_low_u8(s), vget_low_u8(d));
    hi = vmull_u8(vget_high_u8(s), vget_high_u8(d));
    if (op == OBOR_BLEND32_SCREEN) {
        const uint16x8_t one = vdupq_n_u16(1);
        lo = vaddq_u16(vaddq_u16(lo, vshrq_n_u16(lo, 8)), one);
        hi = vaddq_u16(vaddq_u16(hi, vshrq_n_u16(hi, 8)), one);
        return vmvnq_u8(vcombine_u8(vshrn_n_u16(lo, 8), vshrn_n_u16(hi, 8)));
    }
    return vcombine_u8(vshrn_n_u16(lo, 8), vshrn_n_u16(hi, 8));
}
#endif

#if OBOR_BLEND32_SSE2
static inline __m128i obor_blend32_sse2(int op, __m128i s, __m128i d)
{
    const __m128i zero = _mm_setzero_si128(), ones = _mm_set1_epi8(-1);
    __m128i lo, hi;
    if (op == OBOR_BLEND32_HALF) /* avg rounds up; drop the odd bit */
        return _mm_sub_epi8(_mm_avg_epu8(s, d),
                            _mm_and_si128(_mm_xor_si128(s, d), _mm_set1_epi8(1)));
    if (op == OBOR_BLEND32_SCREEN) {
        s = _mm_xor_si128(s, ones);
        d = _mm_xor_si128(d, ones);
    }
    lo = _mm_mullo_epi16(_mm_unpacklo_epi8(s, zero), _mm_unpacklo_epi8(d, zero));
    hi = _mm_mullo_epi16(_mm_unpackhi_epi8(s, zero), _mm_unpackhi_epi8(d, zero));
    if (op == OBOR_BLEND32_SCREEN) {
        const __m128i one = _mm_set1_epi16(1);
        lo = _mm_add_epi16(_mm_add_epi16(lo, _mm_srli_epi16(lo, 8)), one);
        hi = _mm_add_epi16(_mm_add_epi16(hi, _mm_srli_epi16(hi, 8)), one);
        return _mm_xor_si128(_mm_packus_epi16(_mm_srli_epi16(lo, 8),
                                              _mm_srli_epi16(hi, 8)), ones);
    }
    return _mm_packus_epi16(_mm_srli_epi16(lo, 8), _mm_srli_epi16(hi, 8));
}
#endif

/* dst[i] = blend(src[i], dst[i]); key skips pixels whose source is 0. */
static inline void obor_blend32_row(int op, uint32_t *dst, const uint32_t *src,
                                    int n, int key)
{
    int i = 0;
#if OBOR_BLEND32_NEON
    const uint32x4_t rgb = vdupq_n_u32(0x00FFFFFFu);
    for (; i + 4 <= n; i += 4) {
        uint32x4_t s = vld1q_u32(src + i), d = vld1q_u32(dst + i);
        uint32x4_t r = vreinterpretq_u32_u8(obor_blend32_neon(
            op, vreinterpretq_u8_u32(s), vreinterpretq_u8_u32(d)));
        r = vandq_u32(r, rgb);
        if (key)
            r = vbslq_u32(vceqq_u32(s, vdupq_n_u32(0)), d, r);
        vst1q_u32(dst + i, r);
    }
#elif OBOR_BLEND32_SSE2
    const __m128i rgb = _mm_set1_epi32(0x00FFFFFF), zero = _mm_setzero_si128();
    for (; i + 4 <= n; i += 4) {
        __m128i s = _mm_loadu_si128((const __m128i *)(src + i));
        __m128i d = _mm_loadu_si128((const __m128i *)(dst + i));
        __m128i r = _mm_and_si128(obor_blend32_sse2(op, s, d), rgb);
        if (key) {
            __m128i k = _mm_cmpeq_epi32(s, zero);
            r = _mm_or_si128(_mm_and_si128(k, d), _mm_andnot_si128(k, r));
        }
        _mm_storeu_si128((__m128i *)(dst + i), r);
    }
#endif
    for (; i < n; ++i)
        if (!key || src[i])
            dst[i] = obor_blend32_pixel(op, src[i], dst[i]);
}

/* dst[i] = blend(palette[index[i]], dst[i]); key skips index 0. */
static inline void obor_blend32_row_x8(int op, uint32_t *dst,
                                       const unsigned char *index,
                                       const uint32_t *palette, int n, int key)
{
    uint32_t tmp[OBOR_BLEND32_CHUNK];
    while (n > 0) {
        int run = 0, skip = 0;
        if (key)
            while (skip < n && !index[skip])
                ++skip;
        dst += skip;
        index += skip;
        n -= skip;
        while (run < n && run < OBOR_BLEND32_CHUNK && (!key || index[run])) {
            tmp[run] = palette[index[run]];
            ++run;
        }
        obor_blend32_row(op, dst, tmp, run, 0);
        dst += run;
        index += run;
        n -= run;
    }
}

/* Mirrored source: dst[n-1-k] = blend(palette[index[k]], dst[n-1-k]). */
static inline void obor_blend32_row_x8_flip(int op, uint32_t *dst,
                                            const unsigned char *index,
                                            const uint32_t *palette, int n)
{
    uint32_t tmp[OBOR_BLEND32_CHUNK];
    while (n > 0) {
        int run = n < OBOR_BLEND32_CHUNK ? n : OBOR_BLEND32_CHUNK;
        /* The last `run` destination pixels take the first `run` indexes. */
        for (int k = 0; k < run; ++k)
            tmp[run - 1 - k] = palette[index[k]];
        obor_blend32_row(op, dst + n - run, tmp, run, 0);
        index += run;
        n -= run;
    }
}

#endif
