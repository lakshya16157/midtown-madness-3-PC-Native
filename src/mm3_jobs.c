#include "mm3_jobs.h"
#include "mm3_atomics.h"
#include <stdio.h>
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#if defined(__linux__)
#include <linux/futex.h>
#include <limits.h>
#include <sys/syscall.h>
#endif
#ifndef _WIN32
#include <unistd.h>
#else
#include <immintrin.h>
#pragma comment(lib, "synchronization.lib")         /* WaitOnAddress */
#endif
#include "xbox_memory_layout.h"

DWORD_PTR xbox_GuestCpuMask(void);              /* kernel_thread.c: 0 when the title may run anywhere */

static struct {
    _Atomic uint32_t batch;                     /* counts up with each batch; workers sleep on it */
    _Atomic uint32_t state;                     /* bit 31: open; below: workers inside */
    Mm3JobFunction function;
    void *context;
    Mm3JobWorker worker[MM3_JOB_WORKERS];
    int count;                                  /* -1 before the first use */
} s_jobs = { .count = -1 };
#define OPEN 0x80000000u

static void sleep_while(_Atomic uint32_t *at, uint32_t value)
{
#if defined(__linux__)
    syscall(SYS_futex, (uint32_t *)at, FUTEX_WAIT_PRIVATE, value, NULL, NULL, 0);
#elif defined(_WIN32)
    WaitOnAddress((volatile VOID *)at, &value, sizeof value, INFINITE);
#else
    if (atomic_load(at) == value) Sleep(1);
#endif
}

static void wake_all(_Atomic uint32_t *at)
{
#if defined(__linux__)
    syscall(SYS_futex, (uint32_t *)at, FUTEX_WAKE_PRIVATE, INT_MAX, NULL, NULL, 0);
#elif defined(_WIN32)
    WakeByAddressAll((PVOID)at);
#else
    (void)at;
#endif
}

void mm3_jobs_pause(unsigned round)
{
    if (round > 4000u) { Sleep(0); return; }
#if defined(__aarch64__)
    __asm__ volatile("isb");                    /* longer than yield, which phones treat as nothing */
#elif defined(_WIN32)
    _mm_pause();
#elif defined(__x86_64__)
    __builtin_ia32_pause();
#endif
}

static DWORD WINAPI worker_main(void *argument)
{
    const Mm3JobWorker *worker = argument;
    uint32_t seen = 0;
    /* The thread that made this one may be held to a single core, which this must keep off. */
    DWORD_PTR process = 0, system = 0, guest = xbox_GuestCpuMask();
    if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) && (process & ~guest))
        SetThreadAffinityMask(GetCurrentThread(), process & ~guest);
    for (;;) {
        uint32_t batch, state;
        while ((batch = atomic_load_explicit(&s_jobs.batch, memory_order_acquire)) == seen) sleep_while(&s_jobs.batch, seen);
        seen = batch;
        state = atomic_load_explicit(&s_jobs.state, memory_order_relaxed);
        while (state & OPEN)
            if (atomic_compare_exchange_weak_explicit(&s_jobs.state, &state, state + 1u, memory_order_acquire, memory_order_relaxed)) {
                s_jobs.function(s_jobs.context, worker);
                atomic_fetch_sub_explicit(&s_jobs.state, 1u, memory_order_release);
                break;
            }
    }
    return 0;
}

int mm3_jobs_workers(void)
{
    if (s_jobs.count < 0) {
        const char *setting = getenv("MM3_JOBS");
        int want, i;
        long cores;
#ifdef _WIN32
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        cores = (long)info.dwNumberOfProcessors;
#else
        cores = sysconf(_SC_NPROCESSORS_CONF);
#endif
        /* The title's thread, the renderer and the sound keep a core each. */
        want = setting && *setting ? atoi(setting) : (int)cores - 4;
        if (want > MM3_JOB_WORKERS) want = MM3_JOB_WORKERS;
        s_jobs.count = 0;
        for (i = 0; i < want; ++i) {
            HANDLE thread;
            s_jobs.worker[i].index = i;
            s_jobs.worker[i].stack = xbox_AllocThreadStackSized(0x10000u);
            if (!s_jobs.worker[i].stack) break;
            thread = CreateThread(NULL, 0, worker_main, &s_jobs.worker[i], 0, NULL);
            if (!thread) break;
            CloseHandle(thread);
            ++s_jobs.count;
        }
        fprintf(stderr, "[MM3_JOBS] %d workers share the main thread's work (MM3_JOBS=0 disables)\n", s_jobs.count);
    }
    return s_jobs.count;
}

void mm3_jobs_begin(Mm3JobFunction function, void *context)
{
    s_jobs.function = function;
    s_jobs.context = context;
    atomic_store_explicit(&s_jobs.state, OPEN, memory_order_release);
    atomic_fetch_add_explicit(&s_jobs.batch, 1u, memory_order_release);
    wake_all(&s_jobs.batch);
}

void mm3_jobs_end(void)
{
    unsigned round = 0;
    atomic_fetch_and_explicit(&s_jobs.state, ~OPEN, memory_order_acq_rel);
    while (atomic_load_explicit(&s_jobs.state, memory_order_acquire)) mm3_jobs_pause(round++);
}
