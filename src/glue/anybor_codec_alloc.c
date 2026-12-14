/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/* Shared codecs (SHARED_CODECS=1): one Ogg/Vorbis/libvpx copy for every
 * engine. Its allocations go to the selected engine's wrappers, so they stay
 * in that engine's snapshot arena. The build passes OBOR_CODEC_ENGINES as
 * X(<build>) entries. */
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include "anybor_runtime.h"

#ifndef OBOR_CODEC_ENGINES
#error "OBOR_CODEC_ENGINES must list the linked engine builds"
#endif

typedef struct {
    int build;
    void *(*malloc)(size_t);
    void *(*calloc)(size_t, size_t);
    void *(*realloc)(void *, size_t);
    void (*free)(void *);
} obor_codec_alloc;

#define X(b) \
    void *obor_codec_malloc_##b(size_t); \
    void *obor_codec_calloc_##b(size_t, size_t); \
    void *obor_codec_realloc_##b(void *, size_t); \
    void obor_codec_free_##b(void *);
OBOR_CODEC_ENGINES
#undef X

#define X(b) { b, obor_codec_malloc_##b, obor_codec_calloc_##b, \
               obor_codec_realloc_##b, obor_codec_free_##b },
static const obor_codec_alloc obor_codec_engines[] = { OBOR_CODEC_ENGINES };
#undef X

/* process state: kept out of snapshots */
static const obor_codec_alloc *obor_codec_active OBOR_RUNTIME;

void obor_codec_select(int build)
{
    obor_codec_active = NULL;
    for (size_t i = 0; i < sizeof(obor_codec_engines) / sizeof(obor_codec_engines[0]); ++i)
        if (obor_codec_engines[i].build == build)
            obor_codec_active = &obor_codec_engines[i];
}

void *obor_codec_malloc(size_t n)
{
    return obor_codec_active ? obor_codec_active->malloc(n) : NULL;
}

void *obor_codec_calloc(size_t n, size_t size)
{
    return obor_codec_active ? obor_codec_active->calloc(n, size) : NULL;
}

void *obor_codec_realloc(void *p, size_t n)
{
    return obor_codec_active ? obor_codec_active->realloc(p, n) : NULL;
}

void obor_codec_free(void *p)
{
    if (obor_codec_active) obor_codec_active->free(p);
}

/* engines read audio through callbacks: vorbisfile's own FILE paths
 * would escape the session's file wrappers */
FILE *obor_codec_fopen(const char *path, const char *mode)
{
    (void)path; (void)mode;
    errno = EACCES;
    return NULL;
}

size_t obor_codec_fread(void *buffer, size_t size, size_t count, FILE *fp)
{
    (void)buffer; (void)size; (void)count; (void)fp;
    errno = EBADF;
    return 0;
}

int obor_codec_fclose(FILE *fp)
{
    (void)fp;
    errno = EBADF;
    return EOF;
}
