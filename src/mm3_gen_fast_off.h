/* Undoes mm3_gen_fast_on.h. No include guard. */
#pragma pop_macro("MEM8")
#pragma pop_macro("MEM16")
#pragma pop_macro("MEM32")
#pragma pop_macro("SMEM8")
#pragma pop_macro("SMEM16")
#pragma pop_macro("SMEM32")
#pragma pop_macro("SMEM64")
#pragma pop_macro("MEMF")
#pragma pop_macro("MEMD")
#pragma pop_macro("PUSH32")
#pragma pop_macro("POP32")
#pragma pop_macro("RECOMP_ICALL_RESOLVE")
#pragma pop_macro("RECOMP_ICALL_INVOKE")
#pragma pop_macro("RECOMP_ITAIL")
#pragma pop_macro("RECOMP_ABI_CALL")
#pragma pop_macro("RECOMP_FP_PC")
#undef RECOMP_BASE
#define RECOMP_BASE g_xbox_mem_offset
#undef MEM8_AT
#undef MEM16_AT
#undef MEM32_AT
#undef SMEM8_AT
#undef SMEM16_AT
#undef SMEM32_AT
#undef SMEM64_AT
#undef MEMF_AT
#undef MEMD_AT
#undef g_eax
#undef g_ecx
#undef g_edx
#undef g_esp
#undef g_ebx
#undef g_esi
#undef g_edi
#undef g_ebp
#define g_eax (*recomp_p_g_eax)
#define g_ecx (*recomp_p_g_ecx)
#define g_edx (*recomp_p_g_edx)
#define g_esp (*recomp_p_g_esp)
#define g_ebx (*recomp_p_g_ebx)
#define g_esi (*recomp_p_g_esi)
#define g_edi (*recomp_p_g_edi)
#define g_ebp (*recomp_p_g_ebp)
#undef recomp_cvt_si32
