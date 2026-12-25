"""Generated functions that pass their registers in host registers
(scripts/mm3_gen_fast.py) behave exactly as the generated originals.

Every function is compiled twice from the generated chunks: as generated, and
through the x87-locals and register-passing passes. Both run from the same random
registers, x87 state and guest memory; every callee is a stub that pops its return
address, takes the x87 arguments and leaves the x87 results the analysis found for it
(or for that call, scripts/mm3_gen_x87_static.py) and changes the registers the same
way for both, reached through the register file by the original and in host registers
by the converted one. A callee follows what scripts/mm3_gen_frames.py and mm3_gen_live.py
say of it: it takes its arguments off the stack, keeps the saved registers if it is one that
does, and only the registers it reads are compared; what nobody should use holds a marker.
RECOMP_FAST_CHECK checks every restored register against the entry's as it is popped. An indirect call reaches a stub of either kind, or
none, by its address. Guest memory is 4 GiB filled on first touch from the page
address. All registers, the x87 state and every touched byte must match.

    python3 tests/mm3_gen_fast_regression.py [--every N] [--cases K] [--jobs J] [--keep DIR]
        [--arch x86_64|aarch64] [--only sub_X] [--bench N] [--profile COUNTS]

Linux, clang. aarch64 builds a static program with the NDK and runs it in qemu-user.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import mm3_gen_fast as fast  # noqa: E402
import mm3_gen_register_cache as cache  # noqa: E402
import mm3_gen_x87_locals as x87  # noqa: E402
import mm3_gen_x87_static as depth  # noqa: E402

NDK = os.environ.get("ANDROID_NDK", "/root/android/sdk/ndk/30.0.16248370")
CLANG = NDK + "/toolchains/llvm/prebuilt/linux-x86_64/bin/clang"
QEMU = os.environ.get("QEMU", "/root/android/qemu/usr/bin/qemu-aarch64")
CALLEE = re.compile(r"\bsub_[0-9A-F]{8}(?:_original)?\b")

HARNESS = r"""
#define _GNU_SOURCE
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <time.h>
#include "recomp_types.h"
#include "mm3_gen_cache_off.h"
ptrdiff_t g_xbox_mem_offset;
uint32_t g_xbox_code_lo, g_xbox_code_hi;
static RecompGuestFile s_file;
#ifndef __aarch64__
__thread RecompGuestFile *recomp_guest_slot = &s_file;
#endif
void recomp_icall_not_code_log(uint32_t va) { (void)va; }
static uint64_t s_fail_logs;
void recomp_icall_fail_log(uint32_t va) { s_fail_logs = s_fail_logs * 31 + va; }

typedef void (*fn_t)(void);
static unsigned char *base;
static uint32_t s_seed;
static unsigned s_profile;
#define TOUCHED 4096
static uint32_t touched[TOUCHED];
static int touched_count, s_stop, s_calls, s_outside, s_above;
static uint64_t s_call_hash;
static sigjmp_buf s_out;

static uint32_t mix(uint32_t v)
{
    v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; v ^= v >> 16;
    return v;
}
static void fill_at(uint32_t *p, uint32_t page)
{
    uint32_t i;
    for (i = 0; i < 1024; ++i) {
        uint32_t r = mix(page * 1024 + i + s_seed * 0x9E3779B9u);
        switch (r & 3) {
        case 0: { float f = (float)((int)(r >> 8 & 0xFFFF) - 32768) / 256.0f; memcpy(&p[i], &f, 4); break; }
        case 1: p[i] = s_profile ? r >> 29 : r >> 24; break;
        case 2: p[i] = 0x00100000u + (r >> 8 & 0xFFFC); break;
        default: { float f = (float)(r >> 8 & 0xFFF) / 64.0f + 0.5f; memcpy(&p[i], &f, 4); break; }
        }
    }
}
static void fill(uint32_t page) { fill_at((uint32_t *)(base + (size_t)page * 4096), page); }
static void on_fault(int sig, siginfo_t *si, void *context)
{
    uintptr_t a = (uintptr_t)si->si_addr;
    (void)context;
    if (sig == SIGSEGV && a >= (uintptr_t)base && a - (uintptr_t)base < 0x100001000ull && touched_count < TOUCHED) {
        uint32_t page = (uint32_t)((a - (uintptr_t)base) / 4096);
        mprotect(base + (size_t)page * 4096, 4096, PROT_READ | PROT_WRITE);
        touched[touched_count++] = page;
        if (a - (uintptr_t)base < 0x100000000ull) fill(page); else s_above = 1;
        return;
    }
    s_outside = sig == SIGSEGV && touched_count < TOUCHED;
    s_stop = sig == SIGSEGV && touched_count >= TOUCHED ? 1000 : sig;
    siglongjmp(s_out, 1);
}
typedef struct {
    RecompGuestFile f; int stop, calls, touched, unproven; uint64_t call_hash, memory, canonical, logs;
} Result;
/* The pages that were written: the converted function skips a load nothing uses. */
static uint64_t memory_hash(int canonical)
{
    uint64_t sum = 0;
    int i, j;
    for (i = 0; i < touched_count; ++i) {
        uint64_t ph = 1469598103934665603ull ^ touched[i];
        const uint32_t *w = (const uint32_t *)(base + (size_t)touched[i] * 4096);
        uint32_t fresh[1024];
        if (touched[i] < 0x100000u) { fill_at(fresh, touched[i]); if (!memcmp(fresh, w, 4096)) continue; }
        for (j = 0; j < 1024; ++j) {
            uint32_t v = w[j];
            if (canonical && (v & 0x7F800000u) == 0x7F800000u && (v & 0x007FFFFFu)) v = 0x7FC00000u;
            ph ^= v; ph *= 1099511628211ull;
        }
        sum += ph * 0x9E3779B97F4A7C15ull;
    }
    return sum;
}
/* As in src/mm3_gen_fast.c. */
void recomp_x87_taken(int top)
{
    const int left = (top - g_fp_top) & 7;
    int i;
    if (left < 5) for (i = 0; i < left; ++i) s_file.r_x87[i] = g_fp_stack[(g_fp_top + i) & 7];
    g_fp_top = top;
}
void recomp_x87_control_log(unsigned value) { (void)value; }
/* The calls that leave a value, by their return address; a callee known for itself says so. */
#define BY_SITE 99
extern const uint32_t one_result[];
extern const unsigned one_result_count;
static int s_tail, s_handed;
static int site_result(uint32_t va)
{
    unsigned lo = 0, hi = one_result_count;
    /* A jump through a pointer: the function's own return address, or what the stubs left in its place. */
    if (va < 0x00011000u || va >= 0x00380000u) return s_tail;
    while (lo < hi) { unsigned m = (lo + hi) / 2; if (one_result[m] < va) lo = m + 1; else hi = m; }
    return lo < one_result_count && one_result[lo] == va;
}
static int s_trace, s_dump;
#define LOST 0xDEADC0DEu
/* The stack bytes a call through a pointer took off, by its return address (mm3_gen_frames.py). */
typedef struct { uint32_t at; int pops; } Site;
extern const Site sites[];
extern const unsigned site_count;
static int site_pops(uint32_t va)
{
    unsigned lo = 0, hi = site_count;
    while (lo < hi) { unsigned m = (lo + hi) / 2; if (sites[m].at < va) lo = m + 1; else hi = m; }
    return lo < site_count && sites[lo].at == va ? sites[lo].pops : 0;
}
typedef struct { uint32_t which; int args, net, pops; uint8_t reads, writes, wanted, lost; } Stub;
/* What a callee does; the same for both versions. */
void stub_effect(const Stub *s)
{
    const uint32_t which = s->which;
    const int args = s->args;
    int i, net = s->net, pops = s->pops;
#define SEEN(bit, r) (s->reads & (bit) ? (r) : 0)
    if (net == BY_SITE) net = site_result(MEM32(g_esp));
    if (pops < 0) pops = 4 + site_pops(MEM32(g_esp));
    if (s_trace) printf("  call %08X from %08X: %08X %08X %08X %08X esp %08X ebp %08X esi %08X edi %08X (reads %02X writes %02X wanted %02X)\n", which, MEM32(g_esp),
                        g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi, s->reads, s->writes, s->wanted);
    if (!s->pops) { s_stop = 1002; siglongjmp(s_out, 1); }          /* throws */
    ++s_calls;
    if (s_calls > 20000) { s_stop = 1001; siglongjmp(s_out, 1); }
    s_call_hash = (s_call_hash ^ which) * 1099511628211ull;
    s_call_hash = (s_call_hash ^ SEEN(1, g_eax) ^ (uint64_t)SEEN(2, g_ecx) << 13 ^ (uint64_t)SEEN(4, g_edx) << 25 ^ (uint64_t)g_esp << 7) * 1099511628211ull;
    s_call_hash = (s_call_hash ^ SEEN(8, g_ebx) ^ (uint64_t)SEEN(16, g_esi) << 13 ^ (uint64_t)SEEN(32, g_edi) << 25 ^ (uint64_t)SEEN(64, g_ebp) << 7) * 1099511628211ull;
    s_call_hash = (s_call_hash ^ SEEN(128, g_seh_ebp)) * 1099511628211ull;
    for (i = 0; i < args; i++) {
        uint64_t v; double d = g_fp_stack[(g_fp_top + i) & 7];
        if (d != d) d = 0.5;
        memcpy(&v, &d, 8);
        s_call_hash = (s_call_hash ^ v) * 1099511628211ull;
    }
    g_esp += pops;
    if (s->writes & 1) {
        uint32_t v = mix(SEEN(1, g_eax) ^ which ^ (uint32_t)s_calls);
        g_eax = s->wanted & 1 ? which & 8 ? v & 7 : v : LOST;
    }
    if (s->writes & 128) g_seh_ebp = 0x00200800u + (which & 0xF0);
    if (s->writes & 2) g_ecx = s->wanted & 2 ? 0x00100000u + (mix(which ^ (uint32_t)s_calls) & 0xFFFC) : LOST;
    if (s->writes & 4) g_edx = s->wanted & 4 ? mix(which + (uint32_t)s_calls) >> 20 : LOST;
    if (s->lost & 8) g_ebx = 0x00100000u + (mix(which) & 0xFFFC);
    if (s->lost & 16) g_esi = 0x00100000u + (mix(which + 1) & 0xFFFC);
    if (s->lost & 32) g_edi = 0x00100000u + (mix(which + 2) & 0xFFFC);
    if (s->lost & 64) g_ebp = 0x00200700u;
    g_fp_top = (g_fp_top + args) & 7;
    for (i = 0; i < args + net; i++) {
        g_fp_top = (g_fp_top + 7) & 7;
        g_fp_stack[g_fp_top] = (double)((which >> i & 0xFFF) + 1) / 3.0;
    }
    if ((which & 0x82) == 0x82) g_fp_control_word ^= 0x0C00;
}
/* Called in host registers: what it was not told of holds the marker, and so does what it does not give. */
static inline __attribute__((always_inline)) RecompRegs stub_fast(const Stub *s, uint32_t gr_eax, uint32_t gr_ecx, uint32_t gr_edx,
    uint32_t gr_ebx, uint32_t gr_esp, uint32_t gr_ebp, uint32_t gr_esi, uint32_t gr_edi, void *gr_base)
{
    RecompGuestFile *f = recomp_guest_file();
    const uint32_t ka = f->r_eax, kc = f->r_ecx, kx = f->r_edx, kb = f->r_ebx, ks = f->r_esi, kd = f->r_edi, kf = f->r_ebp;
    RecompRegs r;
    f->r_eax = gr_eax; f->r_ecx = gr_ecx; f->r_edx = gr_edx; f->r_ebx = gr_ebx;
    f->r_esp = gr_esp; f->r_ebp = gr_ebp; f->r_esi = gr_esi; f->r_edi = gr_edi;
    if (gr_base != (void *)g_xbox_mem_offset) abort();
    { const int top = recomp_x87_give(s->args); stub_effect(s); recomp_x87_take(top); }
    r = (RecompRegs){ s->writes & s->wanted & 1 ? f->r_eax : LOST, s->writes & s->wanted & 2 ? f->r_ecx : LOST,
                      s->writes & s->wanted & 4 ? f->r_edx : LOST, f->r_esp };
    if (!(s->writes & 1)) f->r_eax = ka;
    if (!(s->writes & 2)) f->r_ecx = kc;
    if (!(s->writes & 4)) f->r_edx = kx;
    if (!(s->lost & 8)) f->r_ebx = kb;
    if (!(s->lost & 16)) f->r_esi = ks;
    if (!(s->lost & 32)) f->r_edi = kd;
    if (!(s->lost & 64)) f->r_ebp = kf;
    return r;
}
#define FAST_STUB(name, s) RECOMP_FAST_ABI RecompRegs name(RECOMP_FAST_PARAMS) \
    { return stub_fast(&s, gr_eax, gr_ecx, gr_edx, gr_ebx, gr_esp_in, gr_ebp, gr_esi, gr_edi, gr_base); }
/* The exception frame helpers build the frames the proofs count on, so they run as they are. */
#define REAL_STUB(name, entry) RECOMP_FAST_ABI RecompRegs name(RECOMP_FAST_PARAMS) \
    { RecompGuestFile *f = recomp_guest_file(); \
      f->r_eax = gr_eax; f->r_ecx = gr_ecx; f->r_edx = gr_edx; f->r_ebx = gr_ebx; f->r_esp = gr_esp_in; f->r_ebp = gr_ebp; \
      f->r_esi = gr_esi; f->r_edi = gr_edi; entry(); return (RecompRegs){ f->r_eax, f->r_ecx, f->r_edx, f->r_esp }; }
static int s_unproven;
void recomp_fast_check_failed(unsigned entry, unsigned found)
{
    if (s_trace) printf("  popped %08X, was %08X at entry\n", found, entry);
    s_unproven++;
}
/* Targets of indirect calls: none, an entry only, or an entry with a register-passing body. */
#define TARGET(n) static const Stub t_##n = { 0x51A7u * (n + 3), 0, BY_SITE, -1, 2, 0x87, 1, 0 }; \
    void target_##n(void) { stub_effect(&t_##n); } FAST_STUB(target_fast_##n, t_##n)
TARGET(0) TARGET(1) TARGET(2) TARGET(3) TARGET(4) TARGET(5)
recomp_func_t recomp_lookup_manual(uint32_t va)
{
    static const recomp_func_t t[] = { target_0, target_1, target_2, target_3, target_4, target_5 };
    uint32_t k = mix(va) & 7;
    return t[k % 6];            /* one there is not, the game never calls */
}
recomp_func_t recomp_lookup(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_kernel(uint32_t va) { (void)va; return NULL; }
RecompFastFn recomp_fast_of(recomp_func_t entry)
{
    return entry == target_0 ? target_fast_0 : entry == target_1 ? target_fast_1 : entry == target_2 ? target_fast_2
         : entry == target_3 ? target_fast_3 : NULL;
}

static void setup(uint32_t seed)
{
    uint32_t r = mix(seed), i;
    memset(&s_file, 0, sizeof s_file);
    g_eax = 0x00100000u + (mix(r + 1) & 0xFFFC); g_ecx = 0x00100000u + (mix(r + 2) & 0xFFFC);
    g_edx = 0x00100000u + (mix(r + 3) & 0xFFFC); g_ebx = 0x00100000u + (mix(r + 4) & 0xFFFC);
    g_esi = 0x00100000u + (mix(r + 5) & 0xFFFC); g_edi = 0x00100000u + (mix(r + 6) & 0xFFFC);
    if (s_profile >= 1) { g_eax = mix(r + 1) & 7; g_edx = mix(r + 3) & 7; g_edi = mix(r + 6) & 7; }
    if (s_profile >= 2) { g_ecx = mix(r + 2) & 7; g_ebx = mix(r + 4) & 7; g_esi = mix(r + 5) & 7; }
    g_ebp = 0x00200800u; g_seh_ebp = g_ebp; g_esp = 0x00200000u; g_mxcsr = 0x1F80;
    for (i = 0; i < 8; ++i) g_fp_stack[i] = (double)(float)((int)(mix(r + 10 + i) % 20001 - 10000) / 64.0);
    for (i = 0; i < 32; ++i) { float f = (float)((int)(mix(r + 40 + i) % 20001) - 10000) / 64.0f; memcpy(s_file.r_xmm[i / 4] + i % 4 * 4, &f, 4); }
    g_fp_top = (int)(mix(r + 20) & 7); g_fp_cmp = (int)(mix(r + 21) % 3) - 1; g_fp_cc = (uint16_t)(mix(r + 22) & 0x4500);
    g_fp_control_word = (mix(r + 23) & 3) == 1 ? 0x027F : 0x037F;
    MEM32(g_esp) = 0xDEAD0000u;
    s_unproven = 0; s_outside = 0; s_above = 0; s_calls = 0; s_call_hash = 0; s_fail_logs = 0; s_stop = 0;
}
static void reset_memory(void)
{
    int i;
    for (i = 0; i < touched_count; ++i) mprotect(base + (size_t)touched[i] * 4096, 4096, PROT_NONE);
    touched_count = 0;
}
static void limit(int ms)
{
    struct itimerval t = { { 0, 0 }, { ms / 1000, ms % 1000 * 1000 } };
    setitimer(ITIMER_REAL, &t, NULL);
}
static int s_limit_ms = 250;
/* Keeps what a caller can still use: the results, and its own entries the function did not reach. */
static void settle(RecompGuestFile *f, int top, int args, int left, int deepest)
{
    double kept[8] = { 0 };
    int j;
    for (j = 0; j < left; ++j) kept[(top + args - left + j) & 7] = f->r_fp_stack[(top + args - left + j) & 7];
    for (j = args; j < 7 - deepest; ++j) kept[(top + j) & 7] = f->r_fp_stack[(top + j) & 7];
    memcpy(f->r_fp_stack, kept, sizeof kept);
    memset(f->r_x87, 0, sizeof f->r_x87);
    /* Ends in a call through a pointer that may leave a value: its entry always hands one on. */
    if (s_handed) { f->r_fp_top = 0; memset(f->r_fp_stack, 0, sizeof f->r_fp_stack); }
    f->r_fp_cmp = 0; f->r_fp_cc = 0;
}
static int s_shape[3], s_gives[3];
static void run_one(fn_t fn, uint32_t seed, Result *out, int ms)
{
    int top;
    reset_memory();
    s_seed = seed;
    setup(seed);
    top = g_fp_top;
    if (!sigsetjmp(s_out, 1)) { limit(ms); fn(); }
    limit(0);
    out->f = s_file; settle(&out->f, top, s_shape[0], s_shape[1], s_shape[2]);
    /* Registers it changes and no caller uses; and the frame, which it need not leave where its last call had it. */
    if (s_gives[0] & ~s_gives[1] & 1) out->f.r_eax = 0;
    if (s_gives[0] & ~s_gives[1] & 2) out->f.r_ecx = 0;
    if (s_gives[0] & ~s_gives[1] & 4) out->f.r_edx = 0;
    if (!(s_gives[1] & 128)) out->f.r_seh_ebp = 0;
    out->f.r_ebp = 0;
    out->unproven = s_unproven; out->stop = s_stop; out->calls = s_calls; out->touched = touched_count;
    out->call_hash = s_call_hash; out->logs = s_fail_logs;
    out->memory = memory_hash(0); out->canonical = memory_hash(1);
}
static int has_nan(const Result *r)
{
    int i, j;
    float x[32];
    for (j = 0; j < 8; ++j) if (r->f.r_fp_stack[j] != r->f.r_fp_stack[j]) return 1;
    memcpy(x, r->f.r_xmm, sizeof x);
    for (j = 0; j < 32; ++j) if (x[j] != x[j]) return 1;
    return r->memory != r->canonical;
    (void)i;
}
static unsigned char *saved; static uint32_t saved_pages[TOUCHED]; static int saved_count;
static void save_pages(void)
{
    int i;
    if (!saved) saved = malloc((size_t)TOUCHED * 4096);
    for (saved_count = touched_count, i = 0; i < saved_count; ++i) {
        saved_pages[i] = touched[i];
        memcpy(saved + (size_t)i * 4096, base + (size_t)touched[i] * 4096, 4096);
    }
}
extern const struct Pair { const char *name; fn_t original, fast; int args, left, deepest, takes, writes, wanted; } pairs[];
extern const unsigned pair_count;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
static double bench(fn_t fn, uint32_t seed)
{
    double best = 1e18;
    int k;
    for (k = 0; k < 15; k++) {
        int i, n = 0;
        double t0, t;
        s_seed = seed;
        for (i = 0; i < touched_count; ++i) fill(touched[i]);
        setup(seed);
        if (sigsetjmp(s_out, 1)) return 0;
        t0 = now();
        fn();
        t = now() - t0;
        if (t < best) best = t;
        (void)n;
    }
    return best;
}
int main(int argc, char **argv)
{
    unsigned from = argc > 1 ? atoi(argv[1]) : 0, step = argc > 2 ? atoi(argv[2]) : 1, cases = argc > 3 ? atoi(argv[3]) : 8;
    const char *only = argc > 4 && strncmp(argv[4], "sub_", 4) == 0 ? argv[4] : NULL;
    int timing = argc > 5 && atoi(argv[5]);
    unsigned f, c, same = 0, stopped = 0, nans = 0, failed = 0, never = 0, wrapped = 0;
    double ta = 0, tb = 0, logs = 0; unsigned timed = 0, shown_functions = 0;
    const char *said = "";
    static char altstack[1 << 16];
    stack_t ss = { .ss_sp = altstack, .ss_size = sizeof altstack };
    struct sigaction sa;
#ifdef __aarch64__
    ((void **)__builtin_thread_pointer())[2] = &s_file;
#endif
    s_trace = getenv("TRACE") != NULL; s_dump = getenv("DUMP") != NULL;
    if (getenv("LIMIT_MS")) s_limit_ms = atoi(getenv("LIMIT_MS"));
    base = mmap(NULL, 0x100010000ull, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (base == MAP_FAILED) { puts("FAIL no 4 GiB reservation"); return 2; }
    g_xbox_mem_offset = (ptrdiff_t)base;
    sigaltstack(&ss, NULL);
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault; sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGFPE, &sa, NULL);
    sigaction(SIGILL, &sa, NULL); sigaction(SIGTRAP, &sa, NULL); sigaction(SIGALRM, &sa, NULL);
    for (f = from; f < pair_count; f += step) {
        unsigned compared = 0;
        if (only && strcmp(only, pairs[f].name)) continue;
        s_shape[0] = pairs[f].args; s_shape[1] = pairs[f].left; s_shape[2] = pairs[f].deepest; s_tail = pairs[f].takes >> 1 & 1; s_handed = pairs[f].takes >> 2; s_gives[0] = pairs[f].writes; s_gives[1] = pairs[f].wanted;
        for (c = 0; c < cases * 3 && !(c >= cases && compared); c++) {
            Result a, b;
            uint32_t seed;
            int nan, bad;
            s_profile = c < cases ? 0 : c < cases * 2 ? 1 : 2;
            seed = mix(f * 7919u + c + 1 + s_profile * 0x10001u);
            run_one(pairs[f].original, seed, &a, s_limit_ms);
            /* No target for a call that leaves a value: the emulated stack is one short from there on. */
            if (a.stop || (pairs[f].takes && a.logs)) { stopped++; continue; }
            nan = has_nan(&a);
            if (only) save_pages();
            run_one(pairs[f].fast, seed, &b, s_limit_ms * 20);
            if (s_dump) {
                /* For another processor's run to be compared with (--dump). */
                const uint32_t *w = (const uint32_t *)&b.f; uint64_t h = 1469598103934665603ull; unsigned i;
                for (i = 0; i < sizeof b.f / 4; i++) h = (h ^ w[i]) * 1099511628211ull;
                printf("H %s %u %d %d %d %016llx %016llx %016llx\n", pairs[f].name, c, nan || has_nan(&b), b.stop, b.calls, (unsigned long long)b.call_hash,
                       (unsigned long long)b.memory, (unsigned long long)h);
            }
            /* A random stack pointer or address near 0 or 4 GB: the original's addresses wrap round, the
             * converted function's do not. No such address is valid in the game. */
            if (s_above || (b.stop && s_outside)) { wrapped++; continue; }
            /* So does a fill or copy of random length that runs over the stack and the registers saved there. */
            if (b.unproven && a.touched > 100) { wrapped++; continue; }
            bad = b.stop != a.stop || a.calls != b.calls || a.logs != b.logs || b.unproven;
            if (nan) {
                /* Which NaN an operation keeps is the compiler's choice, and values worked out from one follow. */
                nans++;
                compared += !bad;
                continue;
            }
            /* recomp_resume is scratch; everything else must agree. */
            bad |= memcmp(&a.f, &b.f, sizeof a.f) || a.memory != b.memory || a.call_hash != b.call_hash;
            if (bad) {
                failed++;
                if (shown_functions < 40 && (only || strcmp(said, pairs[f].name))) {
                    said = pairs[f].name; shown_functions++;
                    const uint32_t *x = (const uint32_t *)&a.f, *y = (const uint32_t *)&b.f;
                    unsigned i, shown = 0;
                    printf("DIFF %s case %u stop %d/%d calls %d/%d%s%s%s touched %d/%d", pairs[f].name, c, a.stop, b.stop, a.calls,
                           b.calls, a.call_hash != b.call_hash ? " args" : "", a.memory != b.memory ? " memory" : "",
                           b.unproven ? " unproven" : a.logs != b.logs ? " logs" : "", a.touched, b.touched);
                    for (i = 0; i < sizeof a.f / 4 && shown < 6; i++)
                        if (x[i] != y[i]) { printf(" [%u] %08X/%08X", i, x[i], y[i]); shown++; }
                    puts("");
                    if (only) {
                        int k, j, n = 0;
                        for (k = 0; k < saved_count && n < 12; k++)
                            for (j = 0; j < 4096 && n < 12; j += 4)
                                if (memcmp(saved + k * 4096ll + j, base + saved_pages[k] * 4096ll + j, 4)) {
                                    printf("  %08X: %08X/%08X\n", saved_pages[k] * 4096 + j, *(uint32_t *)(saved + k * 4096ll + j),
                                           *(uint32_t *)(base + saved_pages[k] * 4096ll + j));
                                    n++;
                                }
                    }
                }
            } else { same++; compared++; }
            if (timing && !bad && c < 2) {
                double p = bench(pairs[f].original, seed), q = bench(pairs[f].fast, seed);
                if (p > 200 && q > 0) {
                    ta += p; tb += q; timed++; logs += __builtin_log(q / p);
                    if (only || getenv("TIMES")) printf("TIME %s %.0f %.0f\n", pairs[f].name, p, q);
                }
            }
        }
        never += !compared;
    }
    printf("RESULT same %u nan %u stopped %u never %u failed %u wrapped %u time %.0f %.0f %u %f\n", same, nans, stopped, never, failed, wrapped, ta, tb, timed, logs);
    return failed != 0;
}
"""


CASES = re.compile(r"((?:[ \t]*if \(_jt == 0x[0-9A-F]{8}u\) goto loc_[0-9A-F]{8};[^\n]*\n)+)")


def in_range(text):
    """An index no switch of the game has: one of its cases, the same in both versions."""
    def more(m):
        labels = re.findall(r"goto (loc_[0-9A-F]{8});", m.group(1))
        return (m.group(1) + f"    switch ((_jt ^ _jt >> 9) % {len(labels)}u) {{ " +
                " ".join(f"case {i}: goto {x};" for i, x in enumerate(labels)) + " }\n")
    return CASES.sub(more, text)


def takes(info):
    """1: some call through a pointer leaves a value; 2: a jump through one does."""
    tail = any(one and "RECOMP_ITAIL" == info.lines[n][1][k][2] for (n, k), one in info.guesses.items())
    return int(any(info.guesses.values())) + 2 * int(tail) + 4 * int(info.maybe and bool(info.resolved))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--every", type=int, default=1, help="take one function in N")
    parser.add_argument("--cases", type=int, default=6)
    parser.add_argument("--jobs", type=int, default=10)
    parser.add_argument("--keep")
    parser.add_argument("--reuse", action="store_true", help="run the programs already built in --keep")
    parser.add_argument("--arch", default="x86_64", choices=("x86_64", "aarch64"))
    parser.add_argument("--only")
    parser.add_argument("--dump", help="write every result here; compare the files of two processors")
    parser.add_argument("--bench", action="store_true")
    parser.add_argument("--profile", help="play counts (android/play-counts.json.gz): compile the converted form with them, as the app does")
    args = parser.parse_args()
    folder = Path(args.keep or tempfile.mkdtemp(prefix="mm3-fast-"))
    folder.mkdir(parents=True, exist_ok=True)
    x87.configure_fast()
    chunk_functions = []
    voids = set()
    names = re.compile(r"recomp_0\d+\.c|recomp_dispatch\.c")
    hand = [fast.load(p) for p in [*(ROOT / "src").glob("*.c"), *(ROOT / "src/mods").glob("*.c"), *(ROOT / "src/recomp/gen").glob("*.c")]
            if not (p.parent.name == "gen" and names.fullmatch(p.name))]
    for path in sorted((ROOT / "src/recomp/gen").glob("recomp_0*.c")):
        text = fast.load(path)
        plain, passed = cache.transform(text), cache.transform(text, x87_locals=True)
        originals = {m.group(1): m.group(0) for m in fast.FUNCTION.finditer(plain[0])}
        chunk_functions.append((path.stem, originals, passed[0]))
    plan = fast.analyse([passed for _, _, passed in chunk_functions], (), hand, cache=folder.parent / "mm3-plan-test.pickle")
    every, infos = plan.fast, plan.x87
    print(f"{len(every)} of {len(infos)} functions convert", flush=True)
    x87.PURE = x87.FAST_PURE
    seen = set()
    chosen_all, unsure = [], 0
    objects = []
    if args.arch == "aarch64":
        target = ["--target=aarch64-none-linux-android30", "-march=armv8.2-a+dotprod+rcpc", "-DRECOMP_SSE2NEON=1", "-DSSE2NEON_PRECISE_MINMAX=1"]
        link = ["-static"]
    else:
        target, link = ["--target=x86_64-linux-gnu", "--sysroot=/", "-msse4.2", "-mfma", "-mpopcnt",
                        # This pass of the x86 backend turns the byte load of `eax = (eax & ~0xFF) | byte` into one
                        # that clears the upper bits (clang 18 and 21); arm64 code is right.
                        "-mllvm", "-fixup-byte-word-insts=0"], ["--ld-path=/usr/bin/ld", "-no-pie"]
        # The NDK's clang without the host's runtime library: gcc's does.
        link += ["--rtlib=libgcc", "--unwindlib=libgcc"]
    flags = target + ["-O2", "-w", "-std=gnu11", "-fwrapv", "-fno-strict-aliasing", "-ffp-contract=off", "-fsigned-char", "-fno-stack-protector",
                      "-fno-pic", "-DRECOMP_GUEST_SLOT=1", "-DRECOMP_GUEST_SLOT_POINTER=1", "-DMM3_GEN_REGISTER_CACHE=1", "-DRECOMP_GENERATED_CODE", "-DMM3_GEN_FAST=1",
                      "-DRECOMP_FAST_CHECK=1", "-Xclang", "-no-enable-noundef-analysis",
                      f"-I{folder}", f"-I{ROOT}/src", f"-I{ROOT}/src/recomp/gen", *([f"-I{ROOT}/src/compat/arm64"] if args.arch == "aarch64" else []), f"-I{ROOT}/src/compat/posix",
                      f"-I{ROOT}/tools/xboxrecomp/src/kernel"]
    program = folder / f"harness-{args.arch}"
    if not args.reuse:
        shutil.copyfile(ROOT / "src/mm3_recomp_types.h", folder / "recomp_types.h")
        callees = set()
        work = []
        for stem, originals, passed in chunk_functions:
            out_a, out_b, names = [], [], []
            for index, m in enumerate(fast.FUNCTION.finditer(passed)):
                name = m.group(1)
                if name in seen or name not in every or (args.only and name != args.only):
                    continue
                if not args.only and index % args.every:
                    continue
                seen.add(name)
                if not args.only and (plan.frames[name].odd or plan.frames[name].tried and plan.frames[name].lost):
                    # What its calls through pointers take off the stack is not known: nothing to stand in for them.
                    unsure += 1
                    continue
                names.append(name)
                original = fast.shortcuts(name, fast.constant_calls(originals[name], plan.manual, infos), infos)
                # Host calls and functions defined by hand are not part of the test.
                if [c for c in set(fast.CALL.findall(original)) if c.startswith(("mm3_", "xbox_", "recomp_debug", "RECOMP_UNIMPL"))]:
                    names.pop()
                    continue
                callees.update(CALLEE.findall(original[original.index("{"):]))
                out_a.append(in_range(original).replace(f"void {name}(void)", f"void orig_{name}(void)", 1).replace(x87.STATUS_TOP, "0u"))
                body = passed[m.start():m.end()]
                before = passed.rfind("\n}\n", 0, m.start())
                local = "RECOMP_X87_ENTER" in body
                text = (x87.REDEFINE if local else "") + body + (x87.RESTORE if local else "")
                new, _ = fast.transform(text, plan, voids)
                f = fast.fast_name(name)
                new = new.replace(f"RecompRegs {f}(RECOMP_FAST_PARAMS)", f"RecompRegs t{f}(RECOMP_FAST_PARAMS)", 1)
                new = re.sub(rf"RECOMP_FAST_WRAPPER(\w*)\({name}, {f}\b", rf"RECOMP_FAST_WRAPPER\1(t{name}, t{f}", new, count=1)
                out_b.append(in_range(new))
            chosen_all += names
            if names:
                head = '#include "recomp_types.h"\n#include "callees.h"\n'
                for kind, parts in (("a", out_a), ("b", out_b)):
                    # Halves and quarters, so the machine's cores share the long chunks.
                    size = max(1, len(parts) // 6 + 1)
                    for k in range(0, len(parts), size):
                        source = folder / f"{kind}_{stem}_{k // size}.c"
                        source.write_text(head + "".join(parts[k:k + size]), encoding="utf-8", errors="surrogateescape")
                        work.append(source)
        order = sorted(callees)
        (folder / "recomp_fast_funcs.h").write_text("")
        (folder / "callees.h").write_text("".join(
            f"void {n}(void); RECOMP_FAST_ABI RecompRegs {fast.fast_name(n)}(RECOMP_FAST_PARAMS);\n" for n in order))
        real = {}
        for _, originals, _ in chunk_functions:
            for n in ("sub_000957D0", "sub_00097AA4"):
                if n in originals:
                    real[n] = originals[n]
        for t in hand:
            for m in re.finditer(r"(?ms)^void (sub_00094FC0|sub_00094FFB)\(void\)\n?[^\n;]*\{.*?^\}", t):
                real.setdefault(m.group(1), m.group(0))

        def stub(i, n):
            f = fast.fast_name(n)
            if n in real:
                return f"void {n}(void);\nREAL_STUB({f}, {n})\n"
            known, frame, live = depth.effect(infos, n), plan.frames.get(n) or plan.frames.get(n + "_original"), plan.live.get(n)
            shape = f"0x{i * 2654435761 & 0xFFFFFFFF:08X}u, " + (f"{known[1]}, {known[0]}" if known else "0, BY_SITE")
            pops = frame.pops if frame and frame.pops is not None else -1
            if frame and frame.never or n == "sub_00097AC3":
                pops = 0
            if n in plan.hand:
                pops = plan.hand[n] if plan.hand[n] is not None else -1
            shape += f", {pops}, " + (f"{live.needs}, {live.writes}, {live.wanted}, {sum(fast.BITS[r] for r in frame.lost)}" if n in every else "255, 7, 7, 0")
            return f"static const Stub s_{i} = {{ {shape} }}; void {n}(void) {{ stub_effect(&s_{i}); }}\nFAST_STUB({f}, s_{i})\n"
        stubs = "".join(stub(i, n) for i, n in enumerate(order, 1))
        leaves = set()
        for name in chosen_all:
            for (n, k), one in infos[name].guesses.items():
                pushed = re.findall(r"(?:PUSH32|RECOMP_DROP_RET)\((?:g_)?esp, 0x([0-9A-F]{8})u\)", plan.bodies[name].split("\n")[n])
                if one and pushed:
                    leaves.add(int(pushed[-1], 16))
        stubs += (f"const uint32_t one_result[] = {{ {', '.join(f'0x{v:08X}u' for v in sorted(leaves)) or '0'} }};\n"
                  f"const unsigned one_result_count = {len(leaves)};\n")
        where = {at: pops - (0 if pops >= 0 else pops) for name in chosen_all for at, pops in plan.frames[name].sites.items() if at}
        stubs += (f"const Site sites[] = {{ {', '.join(f'{{0x{v:08X}u, {where[v]}}}' for v in sorted(where)) or '{0, 0}'} }};\n"
                  f"const unsigned site_count = {len(where)};\n")
        pairs = "".join(f"void orig_{n}(void); void t{n}(void);\n" for n in chosen_all)
        pairs += "const struct Pair pairs[] = {\n" + "".join(f'    {{"{n}", orig_{n}, t{n}, {infos[n].args}, {infos[n].args + infos[n].net}, {infos[n].deepest}, {takes(infos[n])}, {plan.live[n].writes}, {plan.live[n].wanted}}},\n' for n in chosen_all) + "};\n"
        pairs += f"const unsigned pair_count = {len(chosen_all)};\n"
        (folder / "harness.c").write_text(HARNESS + stubs + pairs)
        work.append(folder / "harness.c")
        generated = "".join(t + "\n" for t in real.values() if "RECOMP_GEN_PROLOGUE" in t)
        written = "".join(t + "\n" for t in real.values() if "RECOMP_GEN_PROLOGUE" not in t)
        (folder / "real_a.c").write_text('#include "recomp_types.h"\n' + generated)
        (folder / "real_b.c").write_text("#undef RECOMP_GENERATED_CODE\n#undef MM3_GEN_REGISTER_CACHE\n"
                                         '#include "recomp_types.h"\nvoid sub_00097AA4(void);\n' + written)
        work += [folder / "real_a.c", folder / "real_b.c"]

        counts = []
        if args.profile:
            copies = folder / "profiled"          # the converted functions carry a t before their names here
            shutil.rmtree(copies, ignore_errors=True)
            copies.mkdir()
            for source in work:
                if source.name.startswith("b_"):
                    (copies / source.name).write_text(source.read_text(errors="surrogateescape").replace(" tfs_", " fs_"), errors="surrogateescape")
            subprocess.run([sys.executable, str(ROOT / "scripts/mm3_play_profile.py"), "apply", args.profile, str(folder / "play.prof"),
                            "--gen", str(copies)], check=True)
            play = (folder / "play.prof").read_text()
            (folder / "play.prof").write_text(re.sub(r"(?m)^fs_", "tfs_", play))
            counts = [f"-fprofile-sample-use={folder}/play.prof", "-mllvm", "-sample-profile-use-profi", "-mllvm", "-enable-split-machine-functions"]

        def build(source):
            target_file = source.with_suffix(f".{args.arch}.o")
            done = subprocess.run([CLANG, *flags, *(counts if source.name.startswith("b_") else []), "-c", str(source), "-o", str(target_file)], capture_output=True, text=True)
            return target_file, done
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            for target_file, done in pool.map(build, work):
                if done.returncode:
                    print("\n".join([line for line in done.stderr.splitlines() if "error" in line][:12]))
                    raise SystemExit(f"{target_file.name} did not compile")
                objects.append(str(target_file))
        done = subprocess.run([CLANG, *target, *link, *objects, "-lm", "-o", str(program)], capture_output=True, text=True)
        if done.returncode:
            print(done.stderr[-2500:])
            raise SystemExit("did not link")
        print(f"{len(chosen_all)} functions compiled in both forms ({args.arch}), {unsure} left out", flush=True)
    run = [QEMU, "-cpu", "cortex-a76", str(program)] if args.arch == "aarch64" else [str(program)]
    if args.arch == "aarch64":
        os.environ.setdefault("LIMIT_MS", "1500")
    if args.dump:
        os.environ["DUMP"] = "1"
    shares = 1 if args.only or args.bench else args.jobs

    def part(k):
        return subprocess.run([*run, str(k), str(shares), str(args.cases), args.only or "-", "1" if args.bench else "0"],
                              capture_output=True, text=True)
    total, ok = {}, True
    dump = open(args.dump, "w") if args.dump else None
    with ThreadPoolExecutor(max_workers=shares) as pool:
        for done in pool.map(part, range(shares)):
            lines = done.stdout.splitlines()
            for line in lines:
                if dump and line.startswith("H "):
                    dump.write(line + "\n")
                if line.startswith(("DIFF", "TIME", "  ")):
                    print(line)
            last = lines[-1].split() if lines and lines[-1].startswith("RESULT") else None
            if not last:
                print(f"a part ended early (exit {done.returncode}): {done.stderr[-300:]}")
                ok = False
                continue
            for key, value in zip(last[1:13:2], last[2:13:2]):
                total[key] = total.get(key, 0) + int(value)
            if args.bench and int(last[16]):
                import math
                print(f"time: total {float(last[15]) / float(last[14]):.3f}, geometric mean {math.exp(float(last[17]) / int(last[16])):.3f} "
                      f"of the original over {last[16]} cases")
    ok = ok and not total.get("failed")
    print("PASS" if ok else "FAIL", total)
    if not args.keep:
        shutil.rmtree(folder, ignore_errors=True)
    raise SystemExit(0 if ok else 1)


if __name__ == "__main__":
    main()
