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
 * leaves it. NEON or SSE2 handles four pixels at a time; transparent
 * pixels are masked within each group of four.
 *
 * Little-endian SIMD only: without either, plain C loses to the tables on
 * fast cores, so callers keep the per-pixel path.
 */
#ifndef ANYBOR_BLEND32_H
#define ANYBOR_BLEND32_H

#include <stdint.h>
#include <string.h>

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

/* Lane mask, all ones where the index byte is 0 (four index bytes). */
#if OBOR_BLEND32_NEON
static inline uint32x4_t obor_blend32_clear4(uint32_t index4)
{
    uint16x8_t w = vmovl_u8(vreinterpret_u8_u32(vdup_n_u32(index4)));
    return vceqq_u32(vmovl_u16(vget_low_u16(w)), vdupq_n_u32(0));
}
#elif OBOR_BLEND32_SSE2
static inline __m128i obor_blend32_clear4(uint32_t index4)
{
    const __m128i zero = _mm_setzero_si128();
    __m128i w = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)index4), zero);
    return _mm_cmpeq_epi32(_mm_unpacklo_epi16(w, zero), zero);
}
#endif

/* Four destination pixels: blend s in, keep d where clear is set. The
 * colours go to the vector lanes straight from memory or registers, with
 * no scalar stores read back (the Cortex-A7 stalls on that). */
#if OBOR_BLEND32_NEON
static inline void obor_blend32_put4(int op, uint32_t *dst, uint32x4_t s,
                                     uint32x4_t clear)
{
    uint32x4_t d = vld1q_u32(dst);
    uint32x4_t r = vreinterpretq_u32_u8(obor_blend32_neon(
        op, vreinterpretq_u8_u32(s), vreinterpretq_u8_u32(d)));
    vst1q_u32(dst, vbslq_u32(clear, d, vandq_u32(r, vdupq_n_u32(0x00FFFFFFu))));
}
#elif OBOR_BLEND32_SSE2
static inline void obor_blend32_put4(int op, uint32_t *dst, __m128i s,
                                     __m128i clear)
{
    __m128i d = _mm_loadu_si128((const __m128i *)dst);
    __m128i r = _mm_and_si128(obor_blend32_sse2(op, s, d), _mm_set1_epi32(0x00FFFFFF));
    _mm_storeu_si128((__m128i *)dst,
                     _mm_or_si128(_mm_and_si128(clear, d), _mm_andnot_si128(clear, r)));
}
#endif

static inline uint32_t obor_blend32_load4(const unsigned char *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

/* dst[i] = blend(palette[index[i]], dst[i]); key skips index 0. */
static inline void obor_blend32_row_x8(int op, uint32_t *dst,
                                       const unsigned char *index,
                                       const uint32_t *palette, int n, int key)
{
    int i = 0;
#if OBOR_BLEND32_ROWS
    for (; i + 4 <= n; i += 4) {
        uint32_t k4 = obor_blend32_load4(index + i);
        if (key && !k4)
            continue;
#if OBOR_BLEND32_NEON
        uint32x4_t s = vld1q_dup_u32(palette + index[i]);
        s = vld1q_lane_u32(palette + index[i + 1], s, 1);
        s = vld1q_lane_u32(palette + index[i + 2], s, 2);
        s = vld1q_lane_u32(palette + index[i + 3], s, 3);
        obor_blend32_put4(op, dst + i, s,
                          key ? obor_blend32_clear4(k4) : vdupq_n_u32(0));
#else
        __m128i s = _mm_set_epi32((int)palette[index[i + 3]], (int)palette[index[i + 2]],
                                  (int)palette[index[i + 1]], (int)palette[index[i]]);
        obor_blend32_put4(op, dst + i, s,
                          key ? obor_blend32_clear4(k4) : _mm_setzero_si128());
#endif
    }
#endif
    for (; i < n; ++i)
        if (!key || index[i])
            dst[i] = obor_blend32_pixel(op, palette[index[i]], dst[i]);
}

/* dst[i] = blend(fill, dst[i]) where index[i] is not 0: a filled sprite
 * (shadows) needs no palette lookup at all. */
static inline void obor_blend32_row_fill(int op, uint32_t *dst,
                                         const unsigned char *index,
                                         uint32_t fill, int n)
{
    int i = 0;
#if OBOR_BLEND32_NEON
    const uint32x4_t s = vdupq_n_u32(fill);
#elif OBOR_BLEND32_SSE2
    const __m128i s = _mm_set1_epi32((int)fill);
#endif
#if OBOR_BLEND32_ROWS
    for (; i + 4 <= n; i += 4) {
        uint32_t k4 = obor_blend32_load4(index + i);
        if (k4)
            obor_blend32_put4(op, dst + i, s, obor_blend32_clear4(k4));
    }
#endif
    for (; i < n; ++i)
        if (index[i])
            dst[i] = obor_blend32_pixel(op, fill, dst[i]);
}

/* Mirrored source: dst[n-1-k] = blend(palette[index[k]], dst[n-1-k]). */
static inline void obor_blend32_row_x8_flip(int op, uint32_t *dst,
                                            const unsigned char *index,
                                            const uint32_t *palette, int n)
{
    int j = 0;
#if OBOR_BLEND32_ROWS
    /* Destination pixels j..j+3 take indexes n-1-j down to n-4-j. */
    for (; j + 4 <= n; j += 4) {
        const unsigned char *x = index + n - 1 - j;
#if OBOR_BLEND32_NEON
        uint32x4_t s = vld1q_dup_u32(palette + x[0]);
        s = vld1q_lane_u32(palette + x[-1], s, 1);
        s = vld1q_lane_u32(palette + x[-2], s, 2);
        s = vld1q_lane_u32(palette + x[-3], s, 3);
        obor_blend32_put4(op, dst + j, s, vdupq_n_u32(0));
#else
        __m128i s = _mm_set_epi32((int)palette[x[-3]], (int)palette[x[-2]],
                                  (int)palette[x[-1]], (int)palette[x[0]]);
        obor_blend32_put4(op, dst + j, s, _mm_setzero_si128());
#endif
    }
#endif
    for (; j < n; ++j)
        dst[j] = obor_blend32_pixel(op, palette[index[n - 1 - j]], dst[j]);
}

#endif
