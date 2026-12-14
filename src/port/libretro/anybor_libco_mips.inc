/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/* 32-bit MIPS (o32) coroutines. Upstream libco has no MIPS backend.
 * Saves sp first for the snapshot readers, then ra, s0-s7, fp and gp,
 * and with hard float the callee-saved doubles f20-f30 and FCSR. */
#if !defined(__mips__) || defined(__mips64)
#error AnyBOR MIPS coroutines require a 32-bit MIPS target
#endif
#define LIBCO_C
#include "libco/libco.h"
#include "libco/settings.h"
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

typedef struct {
    uint32_t integer[12]; /* sp, ra, s0..s7, fp, gp; snapshot readers expect sp first */
    uint64_t floating[6]; /* f20, f22 .. f30 */
    uint32_t fcsr;
    void (*entry)(void);
} obor_co_mips_context;
typedef char obor_co_mips_layout[
    offsetof(obor_co_mips_context, floating) == 48 &&
    offsetof(obor_co_mips_context, fcsr) == 96 &&
    sizeof(obor_co_mips_context) == 104 ? 1 : -1];

#if defined(__mips_hard_float)
#define OBOR_CO_MIPS_SAVE_FP \
    "sdc1 $f20, 48($a1)\n sdc1 $f22, 56($a1)\n sdc1 $f24, 64($a1)\n" \
    "sdc1 $f26, 72($a1)\n sdc1 $f28, 80($a1)\n sdc1 $f30, 88($a1)\n" \
    "cfc1 $t0, $31\n sw $t0, 96($a1)\n"
#define OBOR_CO_MIPS_LOAD_FP \
    "ldc1 $f20, 48($a0)\n ldc1 $f22, 56($a0)\n ldc1 $f24, 64($a0)\n" \
    "ldc1 $f26, 72($a0)\n ldc1 $f28, 80($a0)\n ldc1 $f30, 88($a0)\n" \
    "lw $t0, 96($a0)\n ctc1 $t0, $31\n"
#else
#define OBOR_CO_MIPS_SAVE_FP ""
#define OBOR_CO_MIPS_LOAD_FP ""
#endif

static thread_local obor_co_mips_context co_active_buffer;
static thread_local cothread_t co_active_handle;

/* a0 = next, a1 = previous. A fresh context's ra is a PIC entry function,
 * which derives gp from t9, so jump through t9. */
static __attribute__((naked, noinline)) void obor_co_mips_swap(
    cothread_t next __attribute__((unused)), cothread_t previous __attribute__((unused)))
{
    __asm__ volatile(
        ".set push\n .set noreorder\n"
        "sw $sp, 0($a1)\n sw $ra, 4($a1)\n"
        "sw $s0, 8($a1)\n sw $s1, 12($a1)\n sw $s2, 16($a1)\n sw $s3, 20($a1)\n"
        "sw $s4, 24($a1)\n sw $s5, 28($a1)\n sw $s6, 32($a1)\n sw $s7, 36($a1)\n"
        "sw $fp, 40($a1)\n sw $gp, 44($a1)\n"
        OBOR_CO_MIPS_SAVE_FP
        "lw $sp, 0($a0)\n lw $ra, 4($a0)\n"
        "lw $s0, 8($a0)\n lw $s1, 12($a0)\n lw $s2, 16($a0)\n lw $s3, 20($a0)\n"
        "lw $s4, 24($a0)\n lw $s5, 28($a0)\n lw $s6, 32($a0)\n lw $s7, 36($a0)\n"
        "lw $fp, 40($a0)\n lw $gp, 44($a0)\n"
        OBOR_CO_MIPS_LOAD_FP
        "move $t9, $ra\n jr $t9\n nop\n"
        ".set pop\n");
}

static void obor_co_mips_enter(void)
{
    ((obor_co_mips_context *)co_active_handle)->entry();
    abort();
}

cothread_t co_active(void)
{
    if (!co_active_handle) co_active_handle = &co_active_buffer;
    return co_active_handle;
}

cothread_t co_derive(void *memory, unsigned int size, void (*entry)(void))
{
    uintptr_t begin = (uintptr_t)memory, end = begin + size;
    obor_co_mips_context *context = memory;
    if (!memory || !entry || begin % 16 || end < begin ||
        size < sizeof(*context) + 256) return NULL;
    co_active();
    memset(context, 0, sizeof(*context));
    /* o32 callers reserve 16 bytes of argument space above sp */
    context->integer[0] = (end & ~(uintptr_t)15) - 16;
    context->integer[1] = (uintptr_t)obor_co_mips_enter;
    context->entry = entry;
#if defined(__mips_hard_float)
    __asm__ volatile("cfc1 %0, $31" : "=r"(context->fcsr));
#endif
    return context;
}

cothread_t co_create(unsigned int size, void (*entry)(void))
{
    void *memory = LIBCO_MALLOC(size);
    cothread_t result = co_derive(memory, size, entry);
    if (!result) LIBCO_FREE(memory);
    return result;
}

void co_delete(cothread_t handle) { LIBCO_FREE(handle); }
void co_switch(cothread_t handle)
{
    cothread_t previous = co_active();
    co_active_handle = handle;
    obor_co_mips_swap(handle, previous);
}
int co_serializable(void) { return 1; }
