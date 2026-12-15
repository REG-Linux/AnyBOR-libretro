/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
#ifndef ANYBOR_LIBM_H
#define ANYBOR_LIBM_H
/* The script maths, from one implementation (musl's) on every host: libcs
 * differ in the last bit, which lockstep netplay would turn into a desync.
 * Include after <math.h>; calls to the names below then use these. */
#include <math.h>
#include <stdint.h>

double obor_sin(double);
double obor_cos(double);
double obor_asin(double);
double obor_acos(double);
double obor_atan(double);
double obor_atan2(double, double);
double obor_pow(double, double);

/* x86 makes NaNs negative and ARM positive: return one NaN everywhere, so a
 * script that prints or tests one sees the same thing on every player. */
static inline double obor_libm_nan(double r)
{
    union { uint64_t i; double d; } nan = { UINT64_C(0x7ff8000000000000) };
    return r == r ? r : nan.d;
}

#ifndef ANYBOR_LIBM_INTERNAL_H
#define sin(x) obor_libm_nan(obor_sin(x))
#define cos(x) obor_libm_nan(obor_cos(x))
#define asin(x) obor_libm_nan(obor_asin(x))
#define acos(x) obor_libm_nan(obor_acos(x))
#define atan(x) obor_libm_nan(obor_atan(x))
#define atan2(y, x) obor_libm_nan(obor_atan2(y, x))
#define pow(x, y) obor_libm_nan(obor_pow(x, y))
#endif
#endif
