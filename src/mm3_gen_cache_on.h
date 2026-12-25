/* Generated-code register cache on: register names and the guest base go
 * through the locals RECOMP_GEN_PROLOGUE declares (src/mm3_recomp_types.h).
 * The build includes mm3_gen_cache_off.h before a function it leaves without
 * the prologue and this file again after it. */
#ifdef RECOMP_GUEST_SLOT
#include "recomp_guest_unname.h"
#endif
#define g_eax (*recomp_p_g_eax)
#define g_ecx (*recomp_p_g_ecx)
#define g_edx (*recomp_p_g_edx)
#define g_esp (*recomp_p_g_esp)
#define g_ebx (*recomp_p_g_ebx)
#define g_esi (*recomp_p_g_esi)
#define g_edi (*recomp_p_g_edi)
#define g_ebp (*recomp_p_g_ebp)
#define g_eflags (*recomp_p_g_eflags)
#define g_seh_ebp (*recomp_p_g_seh_ebp)
#define g_fs_base (*recomp_p_g_fs_base)
#define g_df (*recomp_p_g_df)
#define g_fp_top (*recomp_p_g_fp_top)
#define g_fp_control_word (*recomp_p_g_fp_control_word)
#define g_fp_cmp (*recomp_p_g_fp_cmp)
#define g_fp_cc (*recomp_p_g_fp_cc)
#define g_xmm0 (*recomp_p_g_xmm0)
#define g_xmm1 (*recomp_p_g_xmm1)
#define g_xmm2 (*recomp_p_g_xmm2)
#define g_xmm3 (*recomp_p_g_xmm3)
#define g_xmm4 (*recomp_p_g_xmm4)
#define g_xmm5 (*recomp_p_g_xmm5)
#define g_xmm6 (*recomp_p_g_xmm6)
#define g_xmm7 (*recomp_p_g_xmm7)
#define g_mm0 (*recomp_p_g_mm0)
#define g_mm1 (*recomp_p_g_mm1)
#define g_mm2 (*recomp_p_g_mm2)
#define g_mm3 (*recomp_p_g_mm3)
#define g_mm4 (*recomp_p_g_mm4)
#define g_mm5 (*recomp_p_g_mm5)
#define g_mm6 (*recomp_p_g_mm6)
#define g_mm7 (*recomp_p_g_mm7)
#define g_fp_stack (recomp_p_g_fp_stack)
#undef RECOMP_MEM_BASE
#define RECOMP_MEM_BASE recomp_mem_base
