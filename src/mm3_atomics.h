/* The C11 atomics the job code uses (mm3_jobs.c, mm3_light_jobs.c). Microsoft's compiler has <stdatomic.h> for C only
 * behind an experimental switch, so it gets the few operations here. On x64 a volatile load acquires and a volatile store
 * releases (/volatile:ms, the default there); the Interlocked functions are full barriers. */
#ifndef MM3_ATOMICS_H
#define MM3_ATOMICS_H
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#include <stdint.h>

#define _Atomic volatile
#define atomic_load(at) (*(at))
#define atomic_load_explicit(at, order) (*(at))
#define atomic_store_explicit(at, value, order) ((void)(*(at) = (value)))
#define atomic_fetch_add_explicit(at, value, order) ((uint32_t)_InterlockedExchangeAdd((volatile long *)(at), (long)(value)))
#define atomic_fetch_sub_explicit(at, value, order) ((uint32_t)_InterlockedExchangeAdd((volatile long *)(at), -(long)(value)))
#define atomic_fetch_and_explicit(at, value, order) ((uint32_t)_InterlockedAnd((volatile long *)(at), (long)(value)))

static __inline int mm3_atomic_swap32(volatile void *at, void *expected, uint32_t value)
{
    const uint32_t want = *(uint32_t *)expected;
    const uint32_t was = (uint32_t)_InterlockedCompareExchange((volatile long *)at, (long)value, (long)want);
    if (was == want) return 1;
    *(uint32_t *)expected = was;
    return 0;
}
static __inline int mm3_atomic_swap8(volatile void *at, void *expected, uint8_t value)
{
    const uint8_t want = *(uint8_t *)expected;
    const uint8_t was = (uint8_t)_InterlockedCompareExchange8((volatile char *)at, (char)value, (char)want);
    if (was == want) return 1;
    *(uint8_t *)expected = was;
    return 0;
}
#define atomic_compare_exchange_strong_explicit(at, expected, value, order, other) \
    (sizeof *(at) == 1 ? mm3_atomic_swap8((at), (expected), (uint8_t)(value)) : mm3_atomic_swap32((at), (expected), (uint32_t)(value)))
#define atomic_compare_exchange_weak_explicit atomic_compare_exchange_strong_explicit
#else
#include <stdatomic.h>
#endif
#endif
