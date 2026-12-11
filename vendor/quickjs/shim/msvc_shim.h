/* MSVC compatibility shims for the vendored QuickJS sources (not part of
 * upstream). Forced in via /FImsvc_shim.h when compiling QuickJS C files. */
#pragma once
#ifndef __attribute__
#define __attribute__(x)
#endif
#include <windows.h>
#include <malloc.h>
#include <time.h>

/* Real monotonic gettimeofday for the vendored QuickJS (MSVC lacks one). */
static inline int gettimeofday(struct timeval *tv, void *tz)
{
    LARGE_INTEGER freq, cnt;
    (void)tz;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&cnt);
    long long ms = (long long)(cnt.QuadPart * 1000 / freq.QuadPart);
    tv->tv_sec = (long)(ms / 1000);
    tv->tv_usec = (long)((ms % 1000) * 1000);
    return 0;
}