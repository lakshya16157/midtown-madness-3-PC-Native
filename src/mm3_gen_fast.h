/* Guest registers passed in host registers (scripts/mm3_gen_fast.py). */
#ifndef MM3_GEN_FAST_H
#define MM3_GEN_FAST_H
#include <stdint.h>

/* swiftcall: up to four 64-bit results come back in registers, and the context
 * argument has a register of its own (x20, r13) that calls keep. */
#define RECOMP_FAST_ABI __attribute__((swiftcall))
typedef struct RecompRegs { uint64_t a, b, c, d; } RecompRegs;     /* eax, ecx, edx, esp */
/* ARM64 has room for all eight, x86-64 for six on Linux and for four on Windows, the rest go over the stack. The
 * four that come first there are the ones the title's functions need most (of the calls in the play profile
 * esp all, ecx 54 %, ebp 43 %, eax 35 %, then edx 18 %, ebx 14 %, esi and edi 12 %). */
#define RECOMP_FAST_CONTEXT __attribute__((swift_context)) void *gr_base
#ifdef _WIN32
#define RECOMP_FAST_PARAMS uint32_t gr_esp_in, uint32_t gr_ecx, uint32_t gr_ebp, uint32_t gr_eax, \
    uint32_t gr_edx, uint32_t gr_ebx, uint32_t gr_esi, uint32_t gr_edi, RECOMP_FAST_CONTEXT
#define RECOMP_FAST_ORDER(eax, ecx, edx, ebx, esp, ebp, esi, edi, base) esp, ecx, ebp, eax, edx, ebx, esi, edi, base
#else
#define RECOMP_FAST_PARAMS uint32_t gr_eax, uint32_t gr_ecx, uint32_t gr_edx, uint32_t gr_ebx, \
    uint32_t gr_esp_in, uint32_t gr_ebp, uint32_t gr_esi, uint32_t gr_edi, RECOMP_FAST_CONTEXT
#define RECOMP_FAST_ORDER(eax, ecx, edx, ebx, esp, ebp, esi, edi, base) eax, ecx, edx, ebx, esp, ebp, esi, edi, base
#endif
/* Every call: eax, ecx, edx, ebx, esp, ebp, esi, edi, base. */
#define RECOMP_FAST_CALL(body, ...) body(RECOMP_FAST_ORDER(__VA_ARGS__))
typedef RECOMP_FAST_ABI RecompRegs (*RecompFastFn)(RECOMP_FAST_PARAMS);

typedef struct { void (*entry)(void); RecompFastFn fast; } RecompFastEntry;
extern const RecompFastEntry recomp_fast_table[];
extern const unsigned recomp_fast_table_count;
/* The body behind an entry the dispatch table gave, or NULL. */
RecompFastFn recomp_fast_of(void (*entry)(void));

/* What nobody uses: a register the callee does not read or no caller wants (scripts/mm3_gen_live.py),
 * and one a call has destroyed. RECOMP_FAST_CHECK (the regression test) gives such values away, and does
 * every push and load the proofs of scripts/mm3_gen_frames.py leave out. */
#ifdef RECOMP_FAST_CHECK
#define RECOMP_NONE(value) 0xDEADC0DEu
#define RECOMP_LOST(value) ((value) = 0xDEADC0DEu)
void recomp_fast_check_failed(unsigned entry, unsigned found);
#define RECOMP_DROP(sp, val) PUSH32(sp, val)
#define RECOMP_DROP_RET(sp, val) PUSH32(sp, val)
#define RECOMP_GIVEN(sp, dst) do { const uint32_t _given = MEM32(sp); (sp) += 4; \
    if (_given != RECOMP_ENTRY_##dst) recomp_fast_check_failed(RECOMP_ENTRY_##dst, _given); (dst) = _given; } while (0)
#else
#define RECOMP_NONE(value) ({ uint32_t _none; _none; })     /* built with -no-enable-noundef-analysis */
#define RECOMP_LOST(value) ((void)0)
#define RECOMP_DROP(sp, val) ((sp) -= 4)
#define RECOMP_DROP_RET(sp, val) ((sp) -= 4)
#define RECOMP_GIVEN(sp, dst) ((sp) += 4, (dst) = RECOMP_ENTRY_##dst)
#endif
#define RECOMP_ENTRY_ebx gr_ebx_in
#define RECOMP_ENTRY_esi gr_esi_in
#define RECOMP_ENTRY_edi gr_edi_in
#define RECOMP_ENTRY_ebp gr_ebp_in
#define RECOMP_ENTRY_g_ebx gr_ebx_in
#define RECOMP_ENTRY_g_esi gr_esi_in
#define RECOMP_ENTRY_g_edi gr_edi_in
#define RECOMP_ENTRY_g_ebp gr_ebp_in

/* The status word's condition codes after comparing a with b, without a branch. */
#define RECOMP_X87_CC(a, b) ((uint16_t)((unsigned)!((a) >= (b)) << 8 | (unsigned)__builtin_isunordered((a), (b)) << 10 | \
                                        (unsigned)!__builtin_islessgreater((a), (b)) << 14))
/* recomp_cvt_si32 when the instruction truncates; the general one asks for the rounding mode. */
static inline int32_t recomp_fast_truncate(double value)
{
    return value > -2147483649.0 && value < 2147483648.0 ? (int32_t)value : (int32_t)0x80000000u;
}
#define RECOMP_FAST_CVT(value, mxcsr, truncate) \
    (__builtin_constant_p(truncate) && (truncate) ? recomp_fast_truncate(value) : recomp_cvt_si32((value), (mxcsr), (truncate)))

/* 1F0399: what is on top of the x87 stack, stored as a float and truncated. */
static inline int32_t recomp_fast_ftol(float value)
{
    return value >= -2147483648.0f && value < 2147483648.0f ? (int32_t)value : (int32_t)0x80000000u;
}
#define RECOMP_FTOL(value) recomp_fast_ftol((float)(value))

/* 259982: *out = *left * *right, rows of four floats. In doubles, in the order the title adds: (2 + 0) + (1 + 3).
 * A product of two floats is exact in a double, so a fused step rounds as the two apart do. All is read before
 * anything is written, which is what the title's copies for an `out` that is one of the others are for. */
typedef double recomp_f64x4 __attribute__((vector_size(32)));
typedef float recomp_f32x4 __attribute__((vector_size(16)));
typedef float recomp_f32x4u __attribute__((vector_size(16), aligned(4)));
#ifdef __aarch64__
#define RECOMP_MADD(a, b, c) __builtin_elementwise_fma(a, b, c)
#else
#define RECOMP_MADD(a, b, c) ((a) * (b) + (c))
#endif
static __attribute__((noinline, unused)) uint32_t recomp_fast_matrix(char *base, uint32_t out, uint32_t left, uint32_t right)
{
    const recomp_f32x4u *l = (const recomp_f32x4u *)(base + left), *r = (const recomp_f32x4u *)(base + right);
    const recomp_f64x4 r0 = __builtin_convertvector((recomp_f32x4)r[0], recomp_f64x4), r1 = __builtin_convertvector((recomp_f32x4)r[1], recomp_f64x4),
                       r2 = __builtin_convertvector((recomp_f32x4)r[2], recomp_f64x4), r3 = __builtin_convertvector((recomp_f32x4)r[3], recomp_f64x4);
    recomp_f32x4 row[4];
    int i;
    for (i = 0; i < 4; ++i) {
        const recomp_f64x4 a = __builtin_convertvector((recomp_f32x4)l[i], recomp_f64x4);
        const recomp_f64x4 a0 = __builtin_shufflevector(a, a, 0, 0, 0, 0), a1 = __builtin_shufflevector(a, a, 1, 1, 1, 1),
                           a2 = __builtin_shufflevector(a, a, 2, 2, 2, 2), a3 = __builtin_shufflevector(a, a, 3, 3, 3, 3);
        row[i] = __builtin_convertvector(RECOMP_MADD(a0, r0, a2 * r2) + RECOMP_MADD(a3, r3, a1 * r1), recomp_f32x4);
    }
    for (i = 0; i < 4; ++i) ((recomp_f32x4u *)(base + out))[i] = row[i];
    return out == right && out != left ? left : left + 64;      /* where it leaves ecx */
}
#define RECOMP_MATRIX(out, left, right) recomp_fast_matrix((char *)(RECOMP_BASE), out, left, right)
#define RECOMP_BASE g_xbox_mem_offset

/* mm3_name_markers.c: which vertices of the interface belong to a name over a car. */
extern int mm3_name_marker_on, mm3_name_marker_pending;
void mm3_name_marker_site(uint32_t site, uint32_t material);
void mm3_name_marker_vertex(uint32_t vertex);
#define RECOMP_NAME_SITE(site, material) do { if (__builtin_expect(mm3_name_marker_on, 0)) mm3_name_marker_site(site, material); } while (0)
#define RECOMP_NAME_VERTEX(vertex) do { if (__builtin_expect(mm3_name_marker_pending, 0)) mm3_name_marker_vertex(vertex); } while (0)

/* The entry with the ordinary signature. args, left: x87 values taken from and left on the emulated stack;
 * the rest stores what the body gives back, and the saved registers it keeps. */
#define RECOMP_FAST_WRAPPER(name, body, args, left, ...) \
void name(void) \
{ \
    RecompGuestFile *const f = recomp_guest_file(); \
    const uint32_t _ebx = f->r_ebx, _esi = f->r_esi, _edi = f->r_edi, _ebp = f->r_ebp; \
    int i; \
    for (i = 0; i < (args); ++i) f->r_x87[i] = f->r_fp_stack[(f->r_fp_top + i) & 7]; \
    if (args) f->r_fp_top = (f->r_fp_top + (args)) & 7; \
    { const RecompRegs r = RECOMP_FAST_CALL(body, f->r_eax, f->r_ecx, f->r_edx, _ebx, f->r_esp, _ebp, _esi, _edi, \
                                             (void *)g_xbox_mem_offset); \
      (void)_ebx; (void)_esi; (void)_edi; (void)_ebp; \
      f->r_esp = (uint32_t)r.d; __VA_ARGS__ } \
    if (left) recomp_x87_give(left); \
}

/* Accesses at any alignment, as on the console; RECOMP_MEM_Q is volatile in the libraries that
 * drive the hardware. */
typedef uint16_t __attribute__((aligned(1))) recomp_u16;
typedef uint32_t __attribute__((aligned(1))) recomp_u32;
typedef uint64_t __attribute__((aligned(1))) recomp_u64;
typedef int16_t __attribute__((aligned(1))) recomp_s16;
typedef int32_t __attribute__((aligned(1))) recomp_s32;
typedef int64_t __attribute__((aligned(1))) recomp_s64;
typedef float __attribute__((aligned(1))) recomp_f32;
typedef double __attribute__((aligned(1))) recomp_f64;
#define RECOMP_NEAR(type, reg, off) (*(RECOMP_MEM_Q type *)((char *)gr_base + (uint64_t)(reg) + (off)))
#define RECOMP_FAR(type, addr) (*(RECOMP_MEM_Q type *)((char *)gr_base + (uint64_t)(uint32_t)(addr)))

#define RECOMP_FAST_PROLOGUE \
    uint64_t gr_esp = gr_esp_in; \
    const uint32_t gr_ebx_in = gr_ebx, gr_esi_in = gr_esi, gr_edi_in = gr_edi, gr_ebp_in = gr_ebp; \
    (void)gr_ebx_in; (void)gr_esi_in; (void)gr_edi_in; (void)gr_ebp_in; \
    RECOMP_GEN_PTR(uint32_t, g_eax) RECOMP_GEN_PTR(uint32_t, g_ecx) RECOMP_GEN_PTR(uint32_t, g_edx) \
    RECOMP_GEN_PTR(uint32_t, g_esp) RECOMP_GEN_PTR(uint32_t, g_ebx) RECOMP_GEN_PTR(uint32_t, g_esi) \
    RECOMP_GEN_PTR(uint32_t, g_edi) RECOMP_GEN_PTR(uint32_t, g_ebp) RECOMP_GEN_PTR(uint32_t, g_eflags) \
    RECOMP_GEN_PTR(uint32_t, g_seh_ebp) RECOMP_GEN_PTR(uint32_t, g_fs_base) RECOMP_GEN_PTR(int, g_df) \
    RECOMP_GEN_PTR(int, g_fp_top) RECOMP_GEN_PTR(uint16_t, g_fp_control_word) \
    RECOMP_GEN_PTR(int, g_fp_cmp) RECOMP_GEN_PTR(uint16_t, g_fp_cc) \
    RECOMP_GEN_PTR(RecompXmm, g_xmm0) RECOMP_GEN_PTR(RecompXmm, g_xmm1) RECOMP_GEN_PTR(RecompXmm, g_xmm2) \
    RECOMP_GEN_PTR(RecompXmm, g_xmm3) RECOMP_GEN_PTR(RecompXmm, g_xmm4) RECOMP_GEN_PTR(RecompXmm, g_xmm5) \
    RECOMP_GEN_PTR(RecompXmm, g_xmm6) RECOMP_GEN_PTR(RecompXmm, g_xmm7) \
    RECOMP_GEN_PTR(RecompMmx, g_mm0) RECOMP_GEN_PTR(RecompMmx, g_mm1) RECOMP_GEN_PTR(RecompMmx, g_mm2) \
    RECOMP_GEN_PTR(RecompMmx, g_mm3) RECOMP_GEN_PTR(RecompMmx, g_mm4) RECOMP_GEN_PTR(RecompMmx, g_mm5) \
    RECOMP_GEN_PTR(RecompMmx, g_mm6) RECOMP_GEN_PTR(RecompMmx, g_mm7) \
    RECOMP_GEN_PTR(double, g_fp_stack) \
    const uintptr_t recomp_mem_base = (uintptr_t)gr_base; \
    (void)recomp_mem_base; RECOMP_GEN_UNUSED

#define RECOMP_FAST_FLUSH() do { \
    *recomp_p_g_eax = gr_eax; *recomp_p_g_ecx = gr_ecx; *recomp_p_g_edx = gr_edx; *recomp_p_g_esp = (uint32_t)gr_esp; \
    *recomp_p_g_ebx = gr_ebx; *recomp_p_g_esi = gr_esi; *recomp_p_g_edi = gr_edi; *recomp_p_g_ebp = gr_ebp; } while (0)
#define RECOMP_FAST_RELOAD() do { \
    gr_eax = *recomp_p_g_eax; gr_ecx = *recomp_p_g_ecx; gr_edx = *recomp_p_g_edx; gr_esp = *recomp_p_g_esp; \
    gr_ebx = *recomp_p_g_ebx; gr_esi = *recomp_p_g_esi; gr_edi = *recomp_p_g_edi; gr_ebp = *recomp_p_g_ebp; } while (0)

/* x87 values. A register-passing function has the stack in local variables, their places worked out
 * beforehand (scripts/mm3_gen_x87_static.py), and hands arguments and results over in r_x87. The rest
 * of the program uses the emulated stack: these move the values between the two. */
#define RECOMP_X87_PASS (recomp_guest_file()->r_x87)
#ifndef RECOMP_X87_STATUS_TOP
#define RECOMP_X87_STATUS_TOP 0u    /* fnstsw's stack top field; nothing in the title looks at it */
#endif
static inline int recomp_x87_give(int count)
{
    RecompGuestFile *const f = recomp_guest_file();
    const int top = f->r_fp_top;
    while (count > 0) {
        f->r_fp_top = (f->r_fp_top + 7) & 7;
        f->r_fp_stack[f->r_fp_top] = f->r_x87[--count];
    }
    return top;
}
void recomp_x87_taken(int top);
static inline void recomp_x87_take(int top)
{
    if (__builtin_expect(recomp_guest_file()->r_fp_top != top, 0)) recomp_x87_taken(top);
}
/* For a function on the emulated stack with values there across a call (settle() in the x87 script). */
#define RECOMP_X87_BEFORE const int _x87_before = x87_base + x87_rel
#define RECOMP_X87_SETTLE(net) do { \
    if (__builtin_expect(*recomp_p_g_fp_top != ((_x87_before - (net)) & 7), 0)) { \
        recomp_x87_settle(_x87_before - (net), net); RECOMP_X87_RELOAD(); } } while (0)
void recomp_x87_settle(int top, int net);
/* The title computes in 53 bits or more from start to end, so every step rounds to double and
 * nothing checks (RECOMP_FP_PC in recomp_types.h). This says so in the log if that ever changes. */
void recomp_x87_control_log(unsigned value);
static inline uint16_t recomp_x87_control(unsigned value)
{
    if (__builtin_expect(!(value & 0x300u), 0)) recomp_x87_control_log(value);
    return (uint16_t)value;
}
#define RECOMP_LOOP_BARRIER __asm__ __volatile__("" ::: "memory")

/* Through a pointer (by_pointer() in the script): ecx and the frame in, eax and the stack pointer back. */
#define RECOMP_FAST_POINTER_CALL(body) do { \
    const RecompRegs _r = RECOMP_FAST_CALL(body, RECOMP_NONE(gr_eax), gr_ecx, RECOMP_NONE(gr_edx), RECOMP_NONE(gr_ebx), \
                                           (uint32_t)gr_esp, gr_ebp, RECOMP_NONE(gr_esi), RECOMP_NONE(gr_edi), gr_base); \
    gr_eax = (uint32_t)_r.a; RECOMP_LOST(gr_ecx); RECOMP_LOST(gr_edx); gr_esp = (uint32_t)_r.d; } while (0)
#define RECOMP_SLOW_CALL_X87(entry, args) do { const int _x87_top = recomp_x87_give(args); RECOMP_FAST_FLUSH(); entry(); \
    RECOMP_FAST_RELOAD(); recomp_x87_take(_x87_top); } while (0)
#define RECOMP_SLOW_CALL(entry) RECOMP_SLOW_CALL_X87(entry, 0)
#define RECOMP_HOST_VOID(...) ({ RECOMP_FAST_FLUSH(); __VA_ARGS__; RECOMP_FAST_RELOAD(); })
#define RECOMP_HOST_VALUE(...) ({ RECOMP_FAST_FLUSH(); __auto_type _host = __VA_ARGS__; RECOMP_FAST_RELOAD(); _host; })

/* Indirect calls: the address last called from here and its body, in one word (see
 * RECOMP_ICALL_RESOLVE in recomp_types.h). Bit 32 says the body passes registers. */
#define RECOMP_FAST_RESOLVE(bad) \
    static uint64_t _icall_pair; \
    const uint64_t _icall_now = __atomic_load_n(&_icall_pair, __ATOMIC_RELAXED); \
    recomp_func_t _fn; \
    RecompFastFn _fast; \
    if (__builtin_expect((uint32_t)_icall_now == _va && _icall_now != 0, 1)) { \
        const uintptr_t _at = (uintptr_t)RECOMP_IMAGE_BASE + ((uintptr_t)(_icall_now >> 32) & ~(uintptr_t)1); \
        _fn = (recomp_func_t)_at; \
        _fast = _icall_now >> 32 & 1 ? (RecompFastFn)_at : (RecompFastFn)0; \
    } else { \
        if (!RECOMP_ICALL_IS_CODE(_va)) { recomp_icall_not_code_log(_va); bad; } \
        _fn = recomp_lookup_manual(_va); \
        if (!_fn) _fn = recomp_lookup(_va); \
        if (!_fn) _fn = recomp_lookup_kernel(_va); \
        _fast = _fn && _va < 0xFE000000u ? recomp_fast_of(_fn) : (RecompFastFn)0; \
        if (_fn && _va < 0xFE000000u) { \
            const uint64_t _off = (uint64_t)((_fast ? (uintptr_t)_fast : (uintptr_t)_fn) - (uintptr_t)RECOMP_IMAGE_BASE); \
            if (_off <= 0xFFFFFFFFu && !(_off & 1)) \
                __atomic_store_n(&_icall_pair, (_off | (_fast ? 1u : 0u)) << 32 | _va, __ATOMIC_RELAXED); \
        } \
    }
#define RECOMP_FAST_INVOKE(va, fn) do { \
    if (_fast) RECOMP_FAST_POINTER_CALL(_fast); \
    else { uint32_t _kebx = gr_ebx, _kesi = gr_esi, _kedi = gr_edi; RECOMP_SLOW_CALL((fn)); \
        if ((va) >= 0xFE000000u) { gr_ebx = _kebx; gr_esi = _kesi; gr_edi = _kedi; } } } while (0)

#ifndef RECOMP_IMAGE_BASE
extern const char __ehdr_start[] __attribute__((visibility("hidden")));
#define RECOMP_IMAGE_BASE __ehdr_start
#endif

#include "recomp_fast_funcs.h"
#endif
