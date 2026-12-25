/* The names a register-passing function uses (scripts/mm3_gen_fast.py). No include guard:
 * mm3_gen_fast_off.h gives them back after each function. */
#undef g_eax
#undef g_ecx
#undef g_edx
#undef g_esp
#undef g_ebx
#undef g_esi
#undef g_edi
#undef g_ebp
#define g_eax gr_eax
#define g_ecx gr_ecx
#define g_edx gr_edx
#define g_esp gr_esp
#define g_ebx gr_ebx
#define g_esi gr_esi
#define g_edi gr_edi
#define g_ebp gr_ebp

#pragma push_macro("MEM8")
#pragma push_macro("MEM16")
#pragma push_macro("MEM32")
#pragma push_macro("SMEM8")
#pragma push_macro("SMEM16")
#pragma push_macro("SMEM32")
#pragma push_macro("SMEM64")
#pragma push_macro("MEMF")
#pragma push_macro("MEMD")
#pragma push_macro("PUSH32")
#pragma push_macro("POP32")
#pragma push_macro("RECOMP_ICALL_RESOLVE")
#pragma push_macro("RECOMP_ICALL_INVOKE")
#pragma push_macro("RECOMP_ITAIL")
#pragma push_macro("RECOMP_ABI_CALL")
#pragma push_macro("RECOMP_FP_PC")
#undef RECOMP_MEM_Q
#define RECOMP_MEM_Q
#undef MEM8
#undef MEM16
#undef MEM32
#undef SMEM8
#undef SMEM16
#undef SMEM32
#undef SMEM64
#undef MEMF
#undef MEMD
#define MEM8(a) RECOMP_FAR(uint8_t, a)
#define MEM16(a) RECOMP_FAR(recomp_u16, a)
#define MEM32(a) RECOMP_FAR(recomp_u32, a)
#define SMEM8(a) RECOMP_FAR(int8_t, a)
#define SMEM16(a) RECOMP_FAR(recomp_s16, a)
#define SMEM32(a) RECOMP_FAR(recomp_s32, a)
#define SMEM64(a) RECOMP_FAR(recomp_s64, a)
#define MEMF(a) RECOMP_FAR(recomp_f32, a)
#define MEMD(a) RECOMP_FAR(recomp_f64, a)
#define MEM8_AT(r, o) RECOMP_NEAR(uint8_t, r, o)
#define MEM16_AT(r, o) RECOMP_NEAR(recomp_u16, r, o)
#define MEM32_AT(r, o) RECOMP_NEAR(recomp_u32, r, o)
#define SMEM8_AT(r, o) RECOMP_NEAR(int8_t, r, o)
#define SMEM16_AT(r, o) RECOMP_NEAR(recomp_s16, r, o)
#define SMEM32_AT(r, o) RECOMP_NEAR(recomp_s32, r, o)
#define SMEM64_AT(r, o) RECOMP_NEAR(recomp_s64, r, o)
#define MEMF_AT(r, o) RECOMP_NEAR(recomp_f32, r, o)
#define MEMD_AT(r, o) RECOMP_NEAR(recomp_f64, r, o)
/* The stack pointer is held in 64 bits, so a run of pushes and pops is one base and offsets. */
#undef PUSH32
#define PUSH32(sp, val) do { uint32_t _pv = (uint32_t)(val); \
    *(RECOMP_MEM_Q recomp_u32 *)((char *)gr_base + (sp) - 4) = _pv; (sp) -= 4; } while (0)
#undef POP32
#define POP32(sp, dst) do { uint32_t _pv = *(RECOMP_MEM_Q recomp_u32 *)((char *)gr_base + (sp)); \
    (sp) += 4; (dst) = _pv; } while (0)

#undef RECOMP_BASE
#define RECOMP_BASE gr_base
#undef RECOMP_FP_PC
#define RECOMP_FP_PC(x) ((double)(x))
#undef RECOMP_ICALL_RESOLVE
#define RECOMP_ICALL_RESOLVE(bad) RECOMP_FAST_RESOLVE(bad)
#undef RECOMP_ICALL_INVOKE
#define RECOMP_ICALL_INVOKE(va, fn) RECOMP_FAST_INVOKE(va, fn)
#undef RECOMP_ITAIL
#define RECOMP_ITAIL(xbox_va) do { \
    uint32_t _va = (uint32_t)(xbox_va); \
    recomp_func_t _fn = recomp_lookup_manual(_va); \
    if (!_fn) _fn = recomp_lookup(_va); \
    if (!_fn) _fn = recomp_lookup_kernel(_va); \
    if (_fn) { RecompFastFn _fast = _va < 0xFE000000u ? recomp_fast_of(_fn) : (RecompFastFn)0; \
               RECOMP_FAST_INVOKE(_va, _fn); } \
    else { recomp_icall_fail_log(_va); g_esp += 4; g_eax = 0; } \
} while (0)
#undef RECOMP_ABI_CALL
#define RECOMP_ABI_CALL(va, fn) RECOMP_SLOW_CALL(fn)
#define recomp_cvt_si32(value, mxcsr, truncate) RECOMP_FAST_CVT(value, mxcsr, truncate)
