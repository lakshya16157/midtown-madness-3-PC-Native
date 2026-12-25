/* The register-passing body behind a generated function's entry (scripts/mm3_gen_fast.py). */
#ifdef MM3_GEN_FAST
#include "recomp_funcs.h"
#include "mm3_gen_fast.h"
#include <stdio.h>
#include <stdlib.h>

/* Asked once per call site and target, so a hash table built at the first question will do. */
RecompFastFn recomp_fast_of(void (*entry)(void))
{
    static const RecompFastEntry **published;
    static unsigned published_mask;
    const RecompFastEntry **table = __atomic_load_n(&published, __ATOMIC_ACQUIRE);
    unsigned i, mask;
    if (!table) {
        const RecompFastEntry **expected = NULL;
        for (mask = 1; mask < recomp_fast_table_count * 2; mask <<= 1) {}
        table = (const RecompFastEntry **)calloc(mask, sizeof *table);
        if (!table) return NULL;
        mask--;
        for (i = 0; i < recomp_fast_table_count; i++) {
            unsigned at = (unsigned)(((uintptr_t)recomp_fast_table[i].entry >> 2) * 0x9E3779B1u) & mask;
            while (table[at]) at = (at + 1) & mask;
            table[at] = &recomp_fast_table[i];
        }
        __atomic_store_n(&published_mask, mask, __ATOMIC_RELAXED);      /* every builder has the same */
        if (!__atomic_compare_exchange_n(&published, &expected, table, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            free(table);
            table = expected;
        }
    }
    mask = __atomic_load_n(&published_mask, __ATOMIC_RELAXED);
    for (i = (unsigned)(((uintptr_t)entry >> 2) * 0x9E3779B1u) & mask; table[i]; i = (i + 1) & mask)
        if (table[i]->entry == entry) return table[i]->fast;
    return NULL;
}

/* A callee outside the register-passing code left values on the emulated stack. */
void recomp_x87_taken(int top)
{
    RecompGuestFile *const f = recomp_guest_file();
    const int left = (top - f->r_fp_top) & 7;
    int i;
    if (left < 5)               /* more is a callee that took arguments and left nothing */
        for (i = 0; i < left; ++i) f->r_x87[i] = f->r_fp_stack[(f->r_fp_top + i) & 7];
    f->r_fp_top = top;
}

/* A callee left another number of values than this call takes; one that is missing is in r_x87. */
void recomp_x87_settle(int top, int net)
{
    RecompGuestFile *const f = recomp_guest_file();
    const int missing = (f->r_fp_top - top) & 7;
    f->r_fp_top = top & 7;
    if (net == 1 && missing == 1) f->r_fp_stack[top & 7] = f->r_x87[0];
}

void recomp_x87_control_log(unsigned value)
{
    static int said;
    if (!said++) fprintf(stderr, "[X87] the title set 24-bit precision (control word %04X); results may differ\n", value);
}
#endif
