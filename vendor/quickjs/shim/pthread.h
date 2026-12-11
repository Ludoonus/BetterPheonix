/* Win32-backed pthread subset for the vendored QuickJS (CONFIG_ATOMICS
 * section). Real synchronization semantics via CRITICAL_SECTION /
 * CONDITION_VARIABLE / QueryPerformanceCounter — not no-op shims.
 * Used only when compiling the vendored C units (see HASHES-SHA256.txt). */
#pragma once
#include <windows.h>
#include <time.h>

#define PTHREAD_MUTEX_INITIALIZER { { 0 } }
#define ETIMEDOUT 110
#define CLOCK_MONOTONIC 0

typedef struct pthread_mutex_t_ {
    CRITICAL_SECTION cs;
} pthread_mutex_t;

typedef struct pthread_cond_t_ {
    CONDITION_VARIABLE cv;
} pthread_cond_t;

static inline int pthread_mutex_init(pthread_mutex_t *m, const void *attr)
{
    (void)attr;
    InitializeCriticalSection(&m->cs);
    return 0;
}
static inline int pthread_mutex_lock(pthread_mutex_t *m)
{
    EnterCriticalSection(&m->cs);
    return 0;
}
static inline int pthread_mutex_unlock(pthread_mutex_t *m)
{
    LeaveCriticalSection(&m->cs);
    return 0;
}
static inline int pthread_mutex_destroy(pthread_mutex_t *m)
{
    DeleteCriticalSection(&m->cs);
    return 0;
}

static inline int pthread_cond_init(pthread_cond_t *c, const void *attr)
{
    (void)attr;
    InitializeConditionVariable(&c->cv);
    return 0;
}
static inline int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m)
{
    SleepConditionVariableCS(&c->cv, &m->cs, INFINITE);
    return 0;
}
static inline int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m,
                                         const struct timespec *ts)
{
    /* QuickJS computes a relative deadline in ms against CLOCK_MONOTONIC
     * before calling; bounded sleep with that delta is sufficient here. */
    DWORD ms = (DWORD)((ts->tv_sec * 1000L) + (ts->tv_nsec / 1000000L));
    if (ms == 0)
        ms = 1;
    if (SleepConditionVariableCS(&c->cv, &m->cs, ms))
        return 0;
    return ETIMEDOUT;
}
static inline int pthread_cond_signal(pthread_cond_t *c)
{
    WakeConditionVariable(&c->cv);
    return 0;
}
static inline int pthread_cond_broadcast(pthread_cond_t *c)
{
    WakeAllConditionVariable(&c->cv);
    return 0;
}
static inline int pthread_cond_destroy(pthread_cond_t *c)
{
    (void)c;
    return 0;
}

static inline int clock_gettime(int clk, struct timespec *ts)
{
    LARGE_INTEGER freq, cnt;
    (void)clk;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&cnt);
    long long ms = (long long)(cnt.QuadPart * 1000 / freq.QuadPart);
    ts->tv_sec = (long)(ms / 1000);
    ts->tv_nsec = (long)((ms % 1000) * 1000000);
    return 0;
}