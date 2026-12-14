/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/* 32-bit ARM (AAPCS) coroutines. Upstream libco's arm.c keeps sp ninth and
 * skips d8-d15; snapshot readers expect sp first, and hard-float callers
 * expect d8-d15 preserved. Builds in both ARM and Thumb-2 state. */
#if !defined(__arm__)
#error AnyBOR ARM coroutines require a 32-bit ARM target
#endif
#define LIBCO_C
#include "libco/libco.h"
#include "libco/settings.h"
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

typedef struct {
    uint32_t integer[10]; /* sp, lr, r4..r11; snapshot readers expect sp first */
    uint64_t floating[8]; /* d8..d15 */
    uint32_t fpscr;
    void (*entry)(void);
} obor_co_arm_context;
typedef char obor_co_arm_layout[
    offsetof(obor_co_arm_context, floating) == 40 &&
    offsetof(obor_co_arm_context, fpscr) == 104 &&
    sizeof(obor_co_arm_context) == 112 ? 1 : -1];

#if defined(__ARM_FP)
#define OBOR_CO_ARM_SAVE_FP \
    "add r3, r1, #40\n vstmia r3, {d8-d15}\n vmrs r2, fpscr\n str r2, [r1, #104]\n"
#define OBOR_CO_ARM_LOAD_FP \
    "add r3, r0, #40\n vldmia r3, {d8-d15}\n ldr r2, [r0, #104]\n vmsr fpscr, r2\n"
#else
#define OBOR_CO_ARM_SAVE_FP ""
#define OBOR_CO_ARM_LOAD_FP ""
#endif

static thread_local obor_co_arm_context co_active_buffer;
static thread_local cothread_t co_active_handle;

/* r0 = next, r1 = previous; r2/r3 are caller-saved scratch */
static __attribute__((naked, noinline)) void obor_co_arm_swap(
    cothread_t next __attribute__((unused)), cothread_t previous __attribute__((unused)))
{
    __asm__ volatile(
        "mov r2, sp\n str r2, [r1, #0]\n str lr, [r1, #4]\n"
        "add r3, r1, #8\n stmia r3, {r4-r11}\n"
        OBOR_CO_ARM_SAVE_FP
        "ldr r2, [r0, #0]\n mov sp, r2\n ldr lr, [r0, #4]\n"
        "add r3, r0, #8\n ldmia r3, {r4-r11}\n"
        OBOR_CO_ARM_LOAD_FP
        "bx lr\n");
}

static void obor_co_arm_enter(void)
{
    ((obor_co_arm_context *)co_active_handle)->entry();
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
    obor_co_arm_context *context = memory;
    if (!memory || !entry || begin % 16 || end < begin ||
        size < sizeof(*context) + 256) return NULL;
    co_active();
    memset(context, 0, sizeof(*context));
    context->integer[0] = end & ~(uintptr_t)15;
    context->integer[1] = (uintptr_t)obor_co_arm_enter; /* keeps the Thumb bit */
    context->entry = entry;
#if defined(__ARM_FP)
    __asm__ volatile("vmrs %0, fpscr" : "=r"(context->fpscr));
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
    obor_co_arm_swap(handle, previous);
}
int co_serializable(void) { return 1; }
