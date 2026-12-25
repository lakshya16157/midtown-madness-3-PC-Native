#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <xmmintrin.h>
#include <emmintrin.h>
#include <string.h>
#include "platform/xbox_winnt.h"

#include "recomp_types.h"
#include "mm3_producer_diagnostics.h"
#include "guest_state.h"
#include "mods/mods.h"
#include "icall_diagnostics.h"

typedef void (*recomp_func_t)(void);

static int g_mm3_unimpl_trap;
static int g_mm3_frontend_icall_trace;
static int g_mm3_stream_trace;
static void mm3_icall_report(const XboxIcallReport *report);

/* Configure before guest workers start. cli/sti occur in tight polling loops;
 * querying the CRT environment on each no-op serializes those workers. */
/* Producer run-ahead bound used by sub_00344AB0 (MM3_PRODUCER_LAG_KB,
 * 0..65536, default 256; 0 waits at every kick). With renderer profiling on,
 * kick waits are counted and reported once a second. MM3_PRODUCER_WRAP_SYNC=1
 * restores the full synchronization at every ring wrap. The bound is measured
 * from the executor's ring position (MM3_PRODUCER_CURSOR=0: from DMA_GET). */
static uint32_t s_kick_lag = 0x40000u;
static int s_kick_stats, s_kick_wrap_sync, s_kick_cursor = 1;
static LARGE_INTEGER s_kick_frequency;
static int64_t s_kick_window, s_kick_wait_ticks, s_kick_wait_max;
static unsigned s_kick_count, s_kick_waits, s_kick_wraps;

static void mm3_configure_kick_bound(void)
{
    const char *setting = getenv("MM3_PRODUCER_LAG_KB");
    const char *profile = getenv("RECOMP_D3D_PROFILE");
    const char *wrap = getenv("MM3_PRODUCER_WRAP_SYNC");
    const char *cursor = getenv("MM3_PRODUCER_CURSOR");
    s_kick_wrap_sync = wrap && !strcmp(wrap, "1");
    s_kick_cursor = !(cursor && !strcmp(cursor, "0"));
    if (setting && *setting) {
        char *end;
        unsigned long kb = strtoul(setting, &end, 10);
        if (!*end && kb <= 65536u) s_kick_lag = (uint32_t)kb * 1024u;
        else fprintf(stderr, "[MM3_PRODUCER] invalid MM3_PRODUCER_LAG_KB; expected 0..65536, using 256\n");
    }
    s_kick_stats = profile && *profile && *profile != '0' &&
                   QueryPerformanceFrequency(&s_kick_frequency) && s_kick_frequency.QuadPart > 0;
    if (s_kick_lag != 0x40000u || s_kick_stats || s_kick_wrap_sync)
        fprintf(stderr, "[MM3_PRODUCER] run-ahead bound %u KiB%s%s\n", s_kick_lag / 1024u,
                s_kick_wrap_sync ? "; full sync at every ring wrap" :
                s_kick_cursor ? "; wrapped-ring distance from the executor" : "; wrapped-ring distance from GET",
                s_kick_stats ? "; kick waits reported once a second" : "");
}

static void mm3_kick_report(int64_t now)
{
    double ms = 1000.0 / (double)s_kick_frequency.QuadPart;
    DWORD saved_error;
    int saved_errno;
    if (!s_kick_window) { s_kick_window = now; return; }
    if (now - s_kick_window < s_kick_frequency.QuadPart) return;
    saved_error = GetLastError();
    saved_errno = errno;
    fprintf(stderr, "[MM3_PRODUCER] kicks=%u waits=%u wrapped=%u wait_ms=%.2f max_wait_ms=%.2f per %.2f s (bound %u KiB)\n",
            s_kick_count, s_kick_waits, s_kick_wraps, s_kick_wait_ticks * ms, s_kick_wait_max * ms,
            (now - s_kick_window) * ms / 1000.0, s_kick_lag / 1024u);
    {
        extern void xbox_Nv2aWaitStats(int64_t ticks[4], unsigned count[4]);
        int64_t ticks[4];
        unsigned count[4];
        xbox_Nv2aWaitStats(ticks, count);
        fprintf(stderr, "[MM3_GPU_WAITS] notify %u/%.1f ms fence %u/%.1f ms dma %u/%.1f ms kick %u/%.1f ms\n",
                count[0], ticks[0] * ms, count[1], ticks[1] * ms, count[2], ticks[2] * ms,
                count[3], ticks[3] * ms);
    }
    errno = saved_errno;
    SetLastError(saved_error);
    s_kick_window = now;
    s_kick_count = s_kick_waits = s_kick_wraps = 0;
    s_kick_wait_ticks = s_kick_wait_max = 0;
}

void mm3_configure_diagnostics(void)
{
    mm3_configure_kick_bound();
    /* mm3_producer_diagnostics_init runs at the first kick (the launcher's settings are applied after this). */
    const char *trap = getenv("RECOMP_UNIMPL_TRAP");
    g_mm3_unimpl_trap = trap && *trap && *trap != '0';
    g_mm3_frontend_icall_trace = getenv("MM3_FRONTEND_ICALL_TRACE") != NULL;
    g_mm3_stream_trace = getenv("MM3_STREAM_TRACE") != NULL;
    xbox_icall_set_trace_all(g_mm3_frontend_icall_trace);
    xbox_icall_set_report_hook(mm3_icall_report);
    /* The building trace includes the runtime's async-wait trace unless that
     * is set itself. */
    {
        const char *building = getenv("MM3_BUILDING_TRACE");
        if (building && *building && *building != '0' && !getenv("RECOMP_ASYNC_WAIT_TRACE"))
            _putenv_s("RECOMP_ASYNC_WAIT_TRACE", "1");
    }
}

static void recomp_unimpl_known(volatile LONG *noted, const char *text, uint32_t va,
                                const char *why)
{
    if (InterlockedCompareExchange(noted, 1, 0) == 0)
        fprintf(stderr, "[UNIMPL] known no-op `%s` at 0x%08X: %s\n", text, va, why);
}

void recomp_unimpl(const char *text, uint32_t va)
{
    static volatile LONG noted[4];
    int stop = g_mm3_unimpl_trap;

    if (!stop) {
        /* These exact sites operate Xbox hardware which the native backends
         * already replace. Interrupt masking around the APU clock sample
         * cannot mask Windows interrupts; host port 0x80C0 is not Xbox PCI.
         * Keep unknown instructions visible and retain the diagnostic trap.
         * Each known site is logged once at its first hit, then stays a no-op. */
        if (va == 0x0035F882u && strcmp(text, "cli") == 0) {
            recomp_unimpl_known(&noted[0], text, va,
                                "APU clock sample interrupt masking, no-op on the host");
            return;
        }
        if (va == 0x0035F893u && strcmp(text, "sti") == 0) {
            recomp_unimpl_known(&noted[1], text, va,
                                "APU clock sample interrupt masking, no-op on the host");
            return;
        }
        if (va == 0x003475DCu && strcmp(text, "out dx, al") == 0 &&
            (g_edx & 0xFFFFu) == 0x80C0u) {
            recomp_unimpl_known(&noted[2], text, va,
                                "host port 0x80C0 is not Xbox PCI, no-op");
            return;
        }
        if (va == 0x00345E9Du && strcmp(text, "wbinvd") == 0) {
            /* Guest memory is coherent host RAM. Publish earlier writes to
             * the native GPU consumer without flushing host CPU caches. */
            _mm_mfence();
            recomp_unimpl_known(&noted[3], text, va,
                                "guest memory is coherent host RAM, mfence in place");
            return;
        }
    }
    fprintf(stderr,
            "[UNIMPL] untranslated instruction REACHED: `%s` at 0x%08X; stopping%s\n",
            text, va, stop ? " (RECOMP_UNIMPL_TRAP=1)" : "");
    fflush(stderr);
    abort();
}

extern void sub_000838C3(void);
extern void sub_00097AA4(void);
extern void sub_0009492B(void);
extern void sub_00170EEE(void);
extern void sub_00012000(void);
extern void sub_00012731(void);
extern void sub_000127A9(void);
extern void sub_00078D64(void);
void sub_00021103(void);
void sub_0007169D(void);
void sub_00012850(void);
void sub_00043E62(void);
void sub_00079CB2(void);
void sub_00052A60(void);
void sub_0007A4BD(void);
void sub_00094FC0(void);
void sub_00094FFB(void);
void sub_00094AD9(void);
void sub_00095D30(void);
void sub_00094977(void);
void sub_00094B10(void);
void sub_0009D34E(void);
void sub_00083A6C(void);
extern void sub_00083FBB_gen(void) /* alternate-SEH generated overlay */;
extern void sub_00097E46(void);
extern void sub_00097C9F(void);
extern void sub_00084020_gen(void) /* alternate-SEH generated overlay */;
extern void sub_0008427E_gen(void) /* alternate-SEH generated overlay */;
extern void sub_000842EA_gen(void) /* alternate-SEH generated overlay */;
extern void sub_000854CF_gen(void) /* alternate-SEH generated overlay */;
extern void sub_000858F3_gen(void) /* alternate-SEH generated overlay */;
extern void sub_000860AA_gen(void) /* alternate-SEH generated overlay */;
extern void sub_0008629E_gen(void) /* alternate-SEH generated overlay */;
extern void sub_00096738_gen(void) /* alternate-SEH generated overlay */;
extern void sub_00097AFC_gen(void) /* alternate-SEH generated overlay */;
extern void sub_0009E85A_gen(void) /* alternate-SEH generated overlay */;
extern void sub_00093C45_gen(void) /* generated body with ABI wrapper */;
extern void sub_0009418C_gen(void) /* generated body with ABI wrapper */;
extern void sub_000943ED_gen(void) /* generated body with ABI wrapper */;
extern void sub_0002539A_gen(void) /* generated body with ABI wrapper */;
extern void sub_001E7B8F_gen(void) /* generated body with worker-context overlay */;
extern void sub_00093B04_gen(void) /* recovered memmove tail body */;
extern void sub_00093AFC(void);
extern void sub_00093B58_gen(void);
extern void sub_00093B60_gen(void);
extern void sub_00093B70_gen(void);
extern void sub_00093B84_gen(void);

/* 0x252AF is a real helper that the generator reports as an unresolved
 * target because it begins inside the surrounding function cluster. */
void sub_000252AF(void)
{
    uint32_t caller_ebp = g_ebp;
    uint32_t caller_seh_ebp = g_seh_ebp;
    uint32_t caller_ebx = g_ebx;
    uint32_t caller_esi = g_esi;
    uint32_t caller_edi = g_edi;
    /* Native 0x252AF is PUSH [EAX]: the stream's FILE pointer, not the
     * containing polymorphic stream object. Passing EAX-4 makes fread
     * interpret a vtable and path fields as CRT buffering state. */
    PUSH32(g_esp, MEM32(g_eax));
    PUSH32(g_esp, 1);
    PUSH32(g_esp, MEM32(g_esp + 0x10));
    PUSH32(g_esp, MEM32(g_esp + 0x10));
    uint32_t args_esp = g_esp;
    PUSH32(g_esp, 0x000252C0u);
    RECOMP_ABI_CALL(0x0009492Bu, sub_0009492B);
    g_esp = args_esp;
    g_ebp = caller_ebp;
    g_seh_ebp = caller_seh_ebp;
    g_ebx = caller_ebx;
    g_esi = caller_esi;
    g_edi = caller_edi;
    g_esp += 0x10;
    /* ICALL leaves the guest return sentinel for the callee's ret 8. */
    g_esp += 12;
}

/* 0x252DF is the one-byte RET tail at the end of the stream constructor.
 * The title also calls that tail through a vtable entry. */
void sub_000252DF(void)
{
    g_esp += 4u;
}

/* 0x2539A is an FPO helper whose nested calls may overwrite the emulated
 * callee-saved register set. Keep the generated body and repair the ABI at
 * this narrow boundary. */
void sub_0002539A(void)
{
    uint32_t esp = g_esp;
    xbox_callee_saved saved;

    xbox_callee_saved_save(&saved);
    sub_0002539A_gen();
    xbox_callee_saved_restore(&saved);
    g_esp = esp + 4;
}

/* The generator's normal title-wide SEH helper is 0x97AA4.  This one CRT
 * allocator call site uses the equivalent helper at 0x94FC0; keep the body
 * generated, but compile that one function with the correct helper selected. */
static void call_alternate_seh_preserving(recomp_func_t body)
{
    xbox_callee_saved saved;

    if (!mm3_mod_on(MM3_MOD_TRANSLATION)) {     /* the generated body as it is */
        body();
        return;
    }
    xbox_callee_saved_save(&saved);
    body();
    xbox_callee_saved_restore(&saved);
}

void sub_00083FBB(void)
{
    uint32_t esp = g_esp;
    uint32_t dest = MEM32(esp + 4);
    uint32_t src = MEM32(esp + 8);
    uint32_t count = MEM32(esp + 12);
    uint32_t i;

    /* The generated FPO body reads args via inherited EBP after its SEH prolog. */
    for (i = 0; i < count; ++i) {
        uint8_t ch = MEM8(src + i);
        if (!ch) {
            MEM8(dest + i) = 0;
            break;
        }
        MEM8(dest + i) = ch;
    }
    if (count && i == count)
        MEM8(dest + count - 1) = 0;
    g_eax = dest;
    g_esp = esp + 16;
}
void sub_00093DD3(void)
{
    static const char hex[] = "0123456789abcdef";
    uint32_t esp = g_esp;
    uint32_t frame, destination = MEM32(esp + 4u);
    uint32_t format = MEM32(esp + 8u);
    uint32_t i;

    if (MEM8(format) == '%' && MEM8(format + 1u) == '0' &&
        MEM8(format + 2u) == '8' && MEM8(format + 3u) == 'l' &&
        MEM8(format + 4u) == 'x' && MEM8(format + 5u) == 0) {
        uint32_t value = MEM32(esp + 12u);
        for (i = 0; i < 8u; ++i)
            MEM8(destination + i) = (uint8_t)hex[(value >> (28u - i * 4u)) & 0xFu];
        MEM8(destination + 8u) = 0;
        g_eax = 8u;
        g_esp = esp + 4u;
        return;
    }

    PUSH32(g_esp, g_ebp);
    frame = g_esp;
    g_ebp = frame;
    g_seh_ebp = frame;
    g_esp -= 0x20u;
    PUSH32(g_esp, g_esi);
    g_esi = MEM32(frame + 8u);
    PUSH32(g_esp, g_edi);
    PUSH32(g_esp, frame + 0x10u);
    PUSH32(g_esp, MEM32(frame + 0xCu));
    PUSH32(g_esp, frame - 0x20u);
    MEM32(frame - 0x1Cu) = 0x7FFFFFFFu;
    MEM32(frame - 0x14u) = 0x42u;
    MEM32(frame - 0x18u) = g_esi;
    MEM32(frame - 0x20u) = g_esi;
    g_ebp = frame;
    g_seh_ebp = frame;
    PUSH32(g_esp, 0x00093E02u);
    RECOMP_ABI_CALL(0x00097E46u, sub_00097E46);
    g_esp += 0xCu;
    g_edi = g_eax;
    if (g_esi) {
        MEM32(frame - 0x1Cu) -= 1u;
        if ((int32_t)MEM32(frame - 0x1Cu) >= 0)
            MEM8(MEM32(frame - 0x20u)) = 0;
        else {
            PUSH32(g_esp, frame - 0x20u);
            PUSH32(g_esp, 0);
            g_ebp = frame;
            g_seh_ebp = frame;
            PUSH32(g_esp, 0x00093E23u);
            RECOMP_ABI_CALL(0x00097C9Fu, sub_00097C9F);
            g_esp += 8u;
        }
    }
    g_eax = g_edi;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    g_esp = frame;
    POP32(g_esp, g_ebp);
    g_esp += 4u;
}
int mm3_heap_trace_on(void);                                        /* mm3_heap_trace.c */
void mm3_heap_trace_alloc(uint32_t pointer, uint32_t size, uint32_t esp);
void mm3_heap_trace_free(uint32_t pointer, uint32_t esp);
void sub_00084020(void) { call_alternate_seh_preserving(sub_00084020_gen); }
void sub_0008427E(void) { call_alternate_seh_preserving(sub_0008427E_gen); }
void sub_000842EA(void) { call_alternate_seh_preserving(sub_000842EA_gen); }
void sub_000854CF(void) { call_alternate_seh_preserving(sub_000854CF_gen); }
#ifdef MM3_HEAP_WATCH_WRAPPER
void sub_000858F3_original(void)
#else
void sub_000858F3(void)
#endif
{
    uint32_t esp = g_esp, size = MEM32(esp + 12u);
    call_alternate_seh_preserving(sub_000858F3_gen);
    if (mm3_heap_trace_on()) mm3_heap_trace_alloc(g_eax, size, esp);
}
#ifdef MM3_HEAP_WATCH_WRAPPER
void sub_000860AA_original(void) { call_alternate_seh_preserving(sub_000860AA_gen); }
#else
int mm3_heap_double_free(uint32_t heap, uint32_t caller, uint32_t pointer);   /* mm3_heap_guard.c */
int mm3_heap_damaged_neighbour(uint32_t pointer);
void mm3_sound_list_freed(uint32_t block);                                    /* mm3_sound_list.c */
void sub_000860AA(void)
{
    uint32_t pointer = MEM32(g_esp + 12);
    /* RtlFreeHeap: a second free of a block is skipped (and logged); so is a free next to a chunk that only
     * looks free (its header was overwritten): the merge would write through its garbage links (the crash
     * in sub_00084709 +0xa12 of both 2026-11-02 stress sessions). Either way one block is not freed. */
    if (mm3_heap_double_free(MEM32(g_esp + 4), MEM32(g_esp), pointer) || mm3_heap_damaged_neighbour(pointer)) {
        g_eax = (g_eax & ~0xFFu) | 1u;   /* TRUE, as if freed */
        g_esp += 16;                      /* ret 12 */
        return;
    }
    mm3_sound_list_freed(pointer);
    if (mm3_heap_trace_on()) mm3_heap_trace_free(pointer, g_esp);
    call_alternate_seh_preserving(sub_000860AA_gen);
}
#endif
void sub_0008629E(void) { call_alternate_seh_preserving(sub_0008629E_gen); }
void sub_00096738(void) { sub_00096738_gen(); }
/* The generated alternate-SEH overlay already owns both frame transitions.
 * Preserve its register results; the caller observes EBX after this helper. */
void sub_00097AFC(void) { sub_00097AFC_gen(); }
void sub_0009E85A(void) { sub_0009E85A_gen(); }

/* The ABI overlay already contains the complete alternate-SEH epilogue. */
void sub_00093C45(void) { sub_00093C45_gen(); }

/* 0x9418C is an FPO cdecl helper; its generated SEH path overruns the frame. */
void sub_0009418C(void)
{
    uint32_t esp = g_esp;
    uint32_t ebp = g_ebp;
    uint32_t seh_ebp = g_seh_ebp;
    uint32_t ebx = g_ebx;
    uint32_t esi = g_esi;
    uint32_t edi = g_edi;
 uint32_t path = MEM32(g_esp + 4u);
 sub_0009418C_gen();
 if (g_mm3_stream_trace) {
  static unsigned samples;
  if (samples++ < 32) {
   fprintf(stderr, "[CRT_OPEN] path=%08X FILE=%08X", path, g_eax);
   if (path >= 0x10000u && path < 0x04000000u - 128u) {
    fprintf(stderr, " name=");
    for (unsigned i = 0; i < 128 && MEM8(path+i); ++i)
     fputc(MEM8(path+i), stderr);
   }
   fprintf(stderr, "\n");
  }
 }
    g_ebp = ebp;
    g_seh_ebp = seh_ebp;
    g_ebx = ebx;
    g_esi = esi;
    g_edi = edi;
    g_esp = esp + 4;
}

/* 0x943ED is the same FPO/SEH cdecl family as 0x9418C. */
void sub_000943ED(void)
{
    uint32_t esp = g_esp;
    uint32_t ebp = g_ebp;
    uint32_t seh_ebp = g_seh_ebp;
    uint32_t ebx = g_ebx;
    uint32_t esi = g_esi;
    uint32_t edi = g_edi;
    sub_000943ED_gen();
    g_ebp = ebp;
    g_seh_ebp = seh_ebp;
    g_ebx = ebx;
    g_esi = esi;
    g_edi = edi;
    g_esp = esp + 4;
}

void sub_00093B04(void)
{
    sub_00093B04_gen();
}

recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    if (xbox_va == 0x00093AFCu)
        return sub_00093AFC;
    if (xbox_va == 0x000252AFu)
        return sub_000252AF;
    if (xbox_va == 0x000252DFu)
        return sub_000252DF;
    if (xbox_va == 0x00021103u)
        return sub_00021103;
    if (xbox_va == 0x0007169Du)
        return sub_0007169D;
    if (xbox_va == 0x00012850u)
        return sub_00012850;
    if (xbox_va == 0x00043E62u)
        return sub_00043E62;
    if (xbox_va == 0x00079CB2u)
        return sub_00079CB2;
    if (xbox_va == 0x00052A60u)
        return sub_00052A60;
    if (xbox_va == 0x0007A4BDu)
        return sub_0007A4BD;
    if (xbox_va == 0x00094FC0u)
        return sub_00094FC0;
    if (xbox_va == 0x00094FFBu)
        return sub_00094FFB;
    if (xbox_va == 0x0009E85Au)
        return sub_0009E85A;
    if (xbox_va == 0x00094AD9u)
        return sub_00094AD9;
    if (xbox_va == 0x0009D34Eu)
        return sub_0009D34E;
    if (xbox_va == 0x00083A6Cu)
        return sub_00083A6C;
    if (xbox_va == 0x00093C45u)
        return sub_00093C45;
    if (xbox_va == 0x0009418Cu)
        return sub_0009418C;
    if (xbox_va == 0x000943EDu)
        return sub_000943ED;
    if (xbox_va == 0x00093B04u)
        return sub_00093B04;
    /* Reverse memmove remainder entries reuse the caller's saved frame. */
    if (xbox_va == 0x00093B58u)
        return sub_00093B58_gen;
    if (xbox_va == 0x00093B60u)
        return sub_00093B60_gen;
    if (xbox_va == 0x00093B70u)
        return sub_00093B70_gen;
    if (xbox_va == 0x00093B84u)
        return sub_00093B84_gen;
    return (recomp_func_t)0;
}

/* FPO/SEH frame transition: reload the frame established by __SEH_prolog
 * before restoring the saved registers.  The generated leaf body retains the
 * caller's pre-prolog EBP and otherwise returns with ESP 0x34 bytes early. */
void sub_00043E62(void)
{
    uint32_t ebp = g_ebp;

    g_eax = 0x253A20u;
    PUSH32(g_esp, 0x00043E6Cu);
    RECOMP_ABI_CALL(0x00097AA4u, sub_00097AA4);
    ebp = g_esp + 0x0Cu;

    g_esp -= 0x24;
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);
    MEM32(ebp - 16) = g_esp;
    PUSH32(g_esp, 0x18u);
    PUSH32(g_esp, 0x00043E7Cu);
    RECOMP_ABI_CALL(0x00170EEEu, sub_00170EEE);
    POP32(g_esp, g_ecx);

    MEM32(ebp - 20) = g_eax;
    g_edx = 0;
    MEM32(ebp - 4) = g_edx;
    MEM32(ebp - 24) = g_edx;
    MEM32(ebp - 28) = g_eax;
    if (g_eax != g_edx)
        MEM32(g_eax) = g_edx;
    MEM32(ebp - 32) = 1;
    MEM32(ebp - 36) = g_edx;
    g_ecx = g_eax + 4;
    MEM32(ebp - 40) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 32) = 2;
    MEM32(ebp - 44) = g_edx;
    g_ecx = g_eax + 8;
    MEM32(ebp - 48) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 4) |= 0xFFFFFFFFu;
    MEM8(g_eax + 0x14) = 1;
    MEM8(g_eax + 0x15) = LO8(g_edx);
    g_ecx = MEM32(ebp - 12);
    MEM32(XBOX_FS_BASE) = g_ecx;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    g_esp += 8;
}

/* Same FPO/SEH frame transition as sub_00043E62, for the adjacent list
 * allocator path.  Reloading the post-prolog frame keeps its saved registers
 * and caller stack balanced. */
void sub_00079CB2(void)
{
    uint32_t ebp = g_seh_ebp;

    g_eax = 0x253C0Du;
    PUSH32(g_esp, 0x00079CBCu);
    RECOMP_ABI_CALL(0x00097AA4u, sub_00097AA4);
    ebp = g_esp + 0x0Cu;

    g_esp -= 0x24;
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);
    MEM32(ebp - 16) = g_esp;
    PUSH32(g_esp, 0x38u);
    PUSH32(g_esp, 0x00079CCCu);
    RECOMP_ABI_CALL(0x00170EEEu, sub_00170EEE);
    POP32(g_esp, g_ecx);

    MEM32(ebp - 20) = g_eax;
    g_edx = 0;
    MEM32(ebp - 4) = g_edx;
    MEM32(ebp - 24) = g_edx;
    MEM32(ebp - 28) = g_eax;
    if (g_eax != g_edx)
        MEM32(g_eax) = g_edx;
    MEM32(ebp - 32) = 1;
    MEM32(ebp - 36) = g_edx;
    g_ecx = g_eax + 4;
    MEM32(ebp - 40) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 32) = 2;
    MEM32(ebp - 44) = g_edx;
    g_ecx = g_eax + 8;
    MEM32(ebp - 48) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 4) |= 0xFFFFFFFFu;
    MEM8(g_eax + 0x34) = 1;
    MEM8(g_eax + 0x35) = LO8(g_edx);
    g_ecx = MEM32(ebp - 12);
    MEM32(XBOX_FS_BASE) = g_ecx;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    g_esp += 8;
}

/* Same generated FPO/SEH defect in the third allocator instance. */
void sub_00052A60(void)
{
    uint32_t ebp = g_seh_ebp;

    g_eax = 0x253CADu;
    PUSH32(g_esp, 0x00052A6Au);
    RECOMP_ABI_CALL(0x00097AA4u, sub_00097AA4);
    ebp = g_esp + 0x0Cu;

    g_esp -= 0x24;
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);
    MEM32(ebp - 16) = g_esp;
    PUSH32(g_esp, 0x48u);
    PUSH32(g_esp, 0x00052A7Au);
    RECOMP_ABI_CALL(0x00170EEEu, sub_00170EEE);
    POP32(g_esp, g_ecx);

    MEM32(ebp - 20) = g_eax;
    g_edx = 0;
    MEM32(ebp - 4) = g_edx;
    MEM32(ebp - 24) = g_edx;
    MEM32(ebp - 28) = g_eax;
    if (g_eax != g_edx)
        MEM32(g_eax) = g_edx;
    MEM32(ebp - 32) = 1;
    MEM32(ebp - 36) = g_edx;
    g_ecx = g_eax + 4;
    MEM32(ebp - 40) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 32) = 2;
    MEM32(ebp - 44) = g_edx;
    g_ecx = g_eax + 8;
    MEM32(ebp - 48) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 4) |= 0xFFFFFFFFu;
    MEM8(g_eax + 0x44) = 1;
    MEM8(g_eax + 0x45) = LO8(g_edx);
    g_ecx = MEM32(ebp - 12);
    MEM32(XBOX_FS_BASE) = g_ecx;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    g_esp += 8;
}

/* FPO/SEH correction for the five-argument table fill used by the startup
 * allocator.  Reload the post-prolog frame before register restoration. */
void sub_0007A4BD(void)
{
    uint32_t ebp = g_seh_ebp;

    g_eax = MEM32(ebp + 8);
    PUSH32(g_esp, 0x253772u);
    RECOMP_ABI_CALL(0x00097AA4u, sub_00097AA4);
    ebp = g_esp + 0x0Cu;

    PUSH32(g_esp, g_ecx);
    PUSH32(g_esp, g_ecx);
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);
    MEM32(ebp - 16) = g_esp;
    g_eax = MEM32(ebp + 8);
    MEM32(ebp - 4) = 0;

    while (MEM32(ebp + 0x0Cu) > 0) {
        MEM32(ebp - 20) = g_eax;
        if (g_eax != 0) {
            g_ecx = MEM32(ebp + 0x10u);
            g_ecx = MEM32(g_ecx);
            MEM32(g_eax) = g_ecx;
        }
        MEM32(ebp + 0x0Cu) -= 1;
        g_eax += 4;
        MEM32(ebp + 8) = g_eax;
    }

    MEM32(ebp - 4) |= 0xFFFFFFFFu;
    g_ecx = MEM32(ebp - 12);
    MEM32(XBOX_FS_BASE) = g_ecx;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    g_esp += 24;
}

/* The XBE has a second SEH-prolog body at 0x00094FC0.  The generator's
 * per-title helper override handles 0x00097AA4; keep this direct bootstrap
 * helper's frame visible to its one manually owned caller as well. */
void sub_00094FC0(void)
{
    uint32_t ebp = g_ebp;

    PUSH32(g_esp, 0x00096A70u);
    g_eax = MEM32(XBOX_FS_BASE);
    PUSH32(g_esp, g_eax);
    g_eax = MEM32(g_esp + 0x10u);
    MEM32(g_esp + 0x10u) = ebp;
    ebp = g_esp + 0x10u;
    g_esp -= g_eax;
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);
    g_eax = MEM32(ebp - 8);
    MEM32(ebp - 24) = g_esp;
    PUSH32(g_esp, g_eax);
    g_eax = MEM32(ebp - 4);
    MEM32(ebp - 4) = 0xFFFFFFFFu;
    MEM32(ebp - 8) = g_eax;
    g_eax = ebp - 16;
    MEM32(XBOX_FS_BASE) = g_eax;
    g_seh_ebp = ebp;
    g_esp += 4;
}

/* Matching epilog for the project-owned 0x00094FC0 prolog. */
void sub_00094FFB(void)
{
    uint32_t ebp = g_seh_ebp;
    uint32_t ecx = MEM32(ebp - 16);

    MEM32(XBOX_FS_BASE) = ecx;
    POP32(g_esp, ecx);
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    PUSH32(g_esp, ecx);
    g_seh_ebp = ebp;
    g_esp += 4;
}

/* 0x94AD9 establishes a local SEH frame before calling the generated helper.
 * Keep this short bridge project-owned so the post-prolog frame is explicit. */
void sub_00094AD9(void)
{
    uint32_t ebp;

    PUSH32(g_esp, 0x0Cu);
    PUSH32(g_esp, 0x00368458u);
    PUSH32(g_esp, 0x00094AE5u);
    RECOMP_ABI_CALL(0x00094FC0u, sub_00094FC0);
    ebp = g_seh_ebp;

    PUSH32(g_esp, MEM32(ebp + 8u));
    PUSH32(g_esp, 0x00094AEDu);
    g_ebp = ebp;
    g_seh_ebp = ebp;
    RECOMP_ABI_CALL(0x00095D30u, sub_00095D30);
    POP32(g_esp, g_ecx);

    MEM32(ebp - 4u) = 0;
    PUSH32(g_esp, MEM32(ebp + 8u));
    PUSH32(g_esp, 0x00094AFAu);
    g_ebp = ebp;
    g_seh_ebp = ebp;
    RECOMP_ABI_CALL(0x00094977u, sub_00094977);
    POP32(g_esp, g_ecx);

    MEM32(ebp - 0x1Cu) = g_eax;
    MEM32(ebp - 4u) = 0xFFFFFFFFu;
    PUSH32(g_esp, 0x00094B07u);
    g_ebp = ebp;
    g_seh_ebp = ebp;
    RECOMP_ABI_CALL(0x00094B10u, sub_00094B10);

    g_eax = MEM32(ebp - 0x1Cu);
    PUSH32(g_esp, 0x00094B0Fu);
    g_ebp = ebp;
    g_seh_ebp = ebp;
    RECOMP_ABI_CALL(0x00094FFBu, sub_00094FFB);
    g_esp += 4;
}

/* 0x9D34E calls the alternate SEH prolog.  Reload its post-prolog frame
 * before touching locals; the generated FPO body retains the stale caller
 * EBP across that helper call. */
void sub_0009D34E(void)
{
    uint32_t ebp;
    uint32_t saved_esp;
    uint32_t target_va;
    recomp_func_t target;

    saved_esp = g_esp;
    PUSH32(g_esp, 0x10u);
    PUSH32(g_esp, 0x368EC8u);
    PUSH32(g_esp, 0x0009D35Au);
    RECOMP_ABI_CALL(0x00094FC0u, sub_00094FC0);
    ebp = g_seh_ebp;

    if (MEM32(0x3C01D8u) == 0)
        MEM32(0x3C01D8u) = 0x0009D33Eu;

    MEM32(ebp - 4u) = 0;
    PUSH32(g_esp, MEM32(ebp + 0x0Cu));
    PUSH32(g_esp, MEM32(ebp + 8u));
    PUSH32(g_esp, 0x0009D37Du);
    target_va = MEM32(0x3C01D8u);
    target = recomp_lookup_manual(target_va);
    if (!target)
        target = recomp_lookup(target_va);
    if (target)
        RECOMP_ABI_CALL(target_va, target);
    else {
        recomp_icall_fail_log(target_va);
        g_esp = saved_esp;
        g_eax = 0;
    }

    MEM32(ebp - 28u) = g_eax;
    MEM32(ebp - 4u) = 0xFFFFFFFFu;
    g_seh_ebp = ebp;
    PUSH32(g_esp, 0x0009D3AEu);
    RECOMP_ABI_CALL(0x00094FFBu, sub_00094FFB);
    g_esp += 4;
}

/* Bootstrap thread routine: retain generated semantics while explicitly
 * reading back the alternate 0x00094FC0 frame. */
void sub_00083A6C(void)
{
    uint32_t ebp = g_seh_ebp;
    uint32_t eax;
    uint32_t edx;
    uint32_t ecx;
    uint32_t edi;
    uint32_t esi;
    uint32_t ebx;

    PUSH32(g_esp, 0x18u);
    PUSH32(g_esp, 0x362660u);
    PUSH32(g_esp, 0x00083A78u);
    RECOMP_ABI_CALL(0x00094FC0u, sub_00094FC0);
    ebp = g_seh_ebp;

    /* The kernel owns this worker's TLS block through fs:[0x28]+0x28.
     * Keep it there: redirecting the context into EBP+0x10 shares mutable
     * startup state and overwrites caller frames when workers overlap. */

    MEM32(ebp - 4) = MEM32(ebp - 4) & 0;
    eax = MEM32(XBOX_FS_BASE + 0x28u);
    MEM32(ebp - 28) = eax;
    edx = MEM32(eax + 0x28u) + 4;
    MEM32(ebp - 32) = edx;
    MEM32(edx - 4) = edx;
    ebx = MEM32(0x362690u);
    esi = MEM32(0x36268Cu);
    ebx -= esi;
    MEM32(ebp - 36) = ebx;
    ecx = ebx;
    edi = edx;
    eax = ecx;
    ecx >>= 2;
    if (!g_df) {
        uint32_t i;
        for (i = 0; i < ecx; ++i)
            MEM32(edi + i * 4) = MEM32(esi + i * 4);
        esi += ecx * 4;
        edi += ecx * 4;
    } else {
        uint32_t i;
        for (i = 0; i < ecx; ++i)
            MEM32(edi - i * 4) = MEM32(esi - i * 4);
        esi -= ecx * 4;
        edi -= ecx * 4;
    }
    ecx = 0;
    ecx = eax & 3u;
    if (!g_df) {
        uint32_t i;
        for (i = 0; i < ecx; ++i)
            MEM8(edi + i) = MEM8(esi + i);
        esi += ecx;
        edi += ecx;
    } else {
        uint32_t i;
        for (i = 0; i < ecx; ++i)
            MEM8(edi - i) = MEM8(esi - i);
        esi -= ecx;
        edi -= ecx;
    }
    ecx = MEM32(0x36269Cu);
    if (ecx != 0) {
        edi = ebx + edx;
        edx = ecx;
        ecx >>= 2;
        for (uint32_t i = 0; i < ecx; ++i)
            MEM32(edi + i * 4) = 0;
        edi += ecx * 4;
        ecx = edx & 3u;
        for (uint32_t i = 0; i < ecx; ++i)
            MEM8(edi + i) = 0;
    }

    /* The guest keeps EDI live across the startup callback. */
    g_edi = edi;

    PUSH32(g_esp, 1u);
    PUSH32(g_esp, 0x00083AD8u);
    RECOMP_ABI_CALL(0x000838C3u, sub_000838C3);

    {
        uint32_t saved_esp = g_esp;
        PUSH32(g_esp, MEM32(ebp + 0x0Cu));
        PUSH32(g_esp, 0x00083ADEu);
        RECOMP_ICALL_SAFE(MEM32(ebp + 8), saved_esp);
    }

    MEM32(ebp - 40) = g_eax;
    PUSH32(g_esp, 0);
    PUSH32(g_esp, 0x00083AE8u);
    RECOMP_ABI_CALL(0x000838C3u, sub_000838C3);
    /* Original normal tail at 0x83AF6 terminates this system thread. */
    MEM32(ebp - 4) = 0xFFFFFFFFu;
    {
        uint32_t saved_esp = g_esp;
        PUSH32(g_esp, MEM32(ebp - 40));
        PUSH32(g_esp, 0x00083B03u);
        RECOMP_ICALL_SAFE(MEM32(0x362030u), saved_esp);
    }
    /* The original executes INT3 if PsTerminateSystemThread returns. */
    fprintf(stderr, "[CRASH] thread termination returned at 0x00083B03\n");
    abort();
}

/* The bootstrap supplies the original return-address/argument layout. */
void sub_001E7B8F(void)
{
    sub_001E7B8F_gen();
}

/* FPO/SEH frame transition: __SEH_prolog changes the guest frame to
 * g_esp + 0x0C, but the generated body keeps the pre-prolog EBP.  Keep the
 * normal string-reallocation path here and publish the corrected frame before
 * cleanup so ESI/EDI restore from this function's own saved slots. */
void sub_00012850(void)
{
    uint32_t ebp = g_seh_ebp;
    uint32_t esi;
    uint32_t edi;
    uint32_t buffer;

    g_eax = 0x253D2Fu;
    PUSH32(g_esp, 0x0001285Au);
    RECOMP_ABI_CALL(0x00097AA4u, sub_00097AA4);
    ebp = g_esp + 0x0Cu;

    g_esp -= 0x10;
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);

    esi = g_ecx;
    edi = MEM32(ebp + 8) | 0xFu;
    if (edi > 0xFFFFFFFEu)
        edi = MEM32(ebp + 8);

    g_eax = edi + 1;
    PUSH32(g_esp, g_eax);
    PUSH32(g_esp, 0x00012883u);
    RECOMP_ABI_CALL(0x00170EEEu, sub_00170EEE);
    POP32(g_esp, g_ecx);
    buffer = g_eax;

    if (MEM32(ebp + 0x0C) != 0) {
        uint32_t source = (MEM32(esi + 0x18) >= 0x10u)
            ? MEM32(esi + 4)
            : esi + 4;

        PUSH32(g_esp, MEM32(ebp + 0x0C));
        PUSH32(g_esp, source);
        PUSH32(g_esp, buffer);
        PUSH32(g_esp, 0x000128D8u);
        RECOMP_ABI_CALL(0x00012000u, sub_00012000);
        g_esp += 0x0C;
    }

    PUSH32(g_esp, 1);
    g_ecx = esi;
    PUSH32(g_esp, 0x000128E4u);
    RECOMP_ABI_CALL(0x000127A9u, sub_000127A9);

    MEM32(esi + 4) = buffer;
    MEM32(esi + 0x18) = edi;
    PUSH32(g_esp, MEM32(ebp + 0x0C));
    g_ecx = esi;
    PUSH32(g_esp, 0x000128F7u);
    RECOMP_ABI_CALL(0x00012731u, sub_00012731);

    g_ecx = MEM32(ebp - 0x0C);
    MEM32(XBOX_FS_BASE) = g_ecx;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    g_esp += 0x0C;
}

/* The runtime owns the bounded indirect-call loggers (src/kernel/icall_diagnostics.c).
 * This title adds two caller-specific dumps through the report hook: the XPP USB
 * request behind caller 0x35D048, and the frontend call sites when
 * MM3_FRONTEND_ICALL_TRACE is set. */
static void mm3_icall_report(const XboxIcallReport *report)
{
    if (report->caller == 0x0035D048u) {
        uint32_t request = report->stack_read ? report->stack_words[1] : g_eax;
        uint32_t words[16] = {0};
        unsigned readable = xbox_icall_read(request, words, sizeof words);
        /* This XPP call uses ECX as a callback, not a this pointer. Capture
         * the actual USB request passed as argument one, separately from
         * the callback target's bytes, to diagnose late or reused requests. */
        fprintf(stderr, "[ICALL_REQUEST] sample=%u tick_ms=%llu request=%08X source=%s"
                " request_read=%u size=%u kind=%u status=%08X callback=%08X context=%08X"
                " request_words=", report->sample, (unsigned long long)GetTickCount64(),
                request, report->stack_read ? "stack_arg" : "eax",
                readable, words[0] & 0xFFu, (words[0] >> 8) & 0xFFu,
                words[1], words[2], words[3]);
        for (unsigned i = 0; i < 16; ++i)
            fprintf(stderr, "%s%08X", i ? "," : "", words[i]);
        fprintf(stderr, "\n");
    }
    if (g_mm3_frontend_icall_trace &&
        (report->caller == 0x0011FB9Cu || report->caller == 0x000FB05Eu)) {
        static unsigned samples;
        if (samples++ < 8) {
            fprintf(stderr, "[FRONTEND_ICALL] eax=%08X ecx=%08X edx=%08X esi=%08X edi=%08X\n",
                    g_eax, g_ecx, g_edx, g_esi, g_edi);
            uint32_t pointers[] = {g_eax, g_ecx, g_esi, g_edi};
            for (unsigned i = 0; i < 4; ++i) {
                uint32_t p = pointers[i];
                uint32_t words[32];
                if (xbox_icall_read(p, words, sizeof words)) {
                    fprintf(stderr, "[FRONTEND_ICALL] object %08X:", p);
                    for (unsigned j = 0; j < 32; ++j)
                        fprintf(stderr, " %08X", words[j]);
                    fprintf(stderr, "\n");
                }
            }
        }
    }
}

/* Project override for the one startup allocator entry whose generated FPO
 * translation crosses __SEH_prolog.  The prolog changes the guest frame to
 * g_esp + 0x0C, but the generated caller keeps its stale local EBP.  That
 * writes the allocator result into the caller's frame and leaves ESI wrong.
 * Keep this override small and local; generated sources remain untouched. */
void sub_00021103(void)
{
    uint32_t ebp = g_seh_ebp;

    g_eax = 0x253A02u;
    PUSH32(g_esp, 0x0002110Du);
    RECOMP_ABI_CALL(0x00097AA4u, sub_00097AA4);
    ebp = g_esp + 0x0Cu;

    g_esp -= 0x24;
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);
    MEM32(ebp - 16) = g_esp;
    PUSH32(g_esp, 0x30u);
    PUSH32(g_esp, 0x0002111Du);
    RECOMP_ABI_CALL(0x00170EEEu, sub_00170EEE);
    POP32(g_esp, g_ecx);

    MEM32(ebp - 20) = g_eax;
    g_edx = 0;
    MEM32(ebp - 4) = g_edx;
    MEM32(ebp - 24) = g_edx;
    MEM32(ebp - 28) = g_eax;
    if (g_eax != g_edx)
        MEM32(g_eax) = g_edx;
    MEM32(ebp - 32) = 1;
    MEM32(ebp - 36) = g_edx;
    g_ecx = g_eax + 4;
    MEM32(ebp - 40) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 32) = 2;
    MEM32(ebp - 44) = g_edx;
    g_ecx = g_eax + 8;
    MEM32(ebp - 48) = g_ecx;
    if (g_ecx != g_edx)
        MEM32(g_ecx) = g_edx;
    MEM32(ebp - 4) |= 0xFFFFFFFFu;
    MEM8(g_eax + 0x2C) = 1;
    MEM8(g_eax + 0x2D) = LO8(g_edx);
    g_ecx = MEM32(ebp - 12);
    MEM32(XBOX_FS_BASE) = g_ecx;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    g_esp += 8;
}

/* Same FPO/SEH frame transition as sub_00021103, reached by the queue-node
 * producer.  Without the read-back, its cleanup restores the wrong guest
 * frame and corrupts the node link registers used by sub_0005A1FB. */
void sub_0007169D(void)
{
    uint32_t ebp = g_seh_ebp;

    g_eax = 0x25406Bu;
    PUSH32(g_esp, 0x000716A7u);
    RECOMP_ABI_CALL(0x00097AA4u, sub_00097AA4);
    ebp = g_esp + 0x0Cu;

    g_esp -= 0x0Cu;
    PUSH32(g_esp, g_ebx);
    PUSH32(g_esp, g_esi);
    PUSH32(g_esp, g_edi);
    MEM32(ebp - 16) = g_esp;
    PUSH32(g_esp, 0x30u);
    PUSH32(g_esp, 0x000716B7u);
    RECOMP_ABI_CALL(0x00170EEEu, sub_00170EEE);
    POP32(g_esp, g_ecx);

    g_esi = g_eax;
    MEM32(ebp - 20) = g_esi;
    MEM32(ebp - 4) = 0;
    MEM32(ebp - 24) = g_esi;
    if (g_esi != 0) {
        PUSH32(g_esp, MEM32(ebp + 0x1C));
        PUSH32(g_esp, MEM32(ebp + 0x14));
        PUSH32(g_esp, MEM32(ebp + 0x10));
        g_ebx = MEM32(ebp + 0x18);
        g_eax = MEM32(ebp + 0x0C);
        PUSH32(g_esp, 0x000716DCu);
        RECOMP_ABI_CALL(0x00078D64u, sub_00078D64);
    }

    MEM32(ebp - 4) |= 0xFFFFFFFFu;
    g_eax = g_esi;
    g_ecx = MEM32(ebp - 12);
    MEM32(XBOX_FS_BASE) = g_ecx;
    POP32(g_esp, g_edi);
    POP32(g_esp, g_esi);
    POP32(g_esp, g_ebx);
    g_esp = ebp;
    POP32(g_esp, ebp);
    g_esp += 28;
}

/* The WMVDEC section contains an unreachable cc_boundary false positive:
 * sub_002E0685 is leave; iretd followed by embedded data, with no callers.
 * Keep it out of generated code; it is not a game entry point. */
void sub_002E0685(void)
{
}

/* Same WMVDEC data-region false positive: this zero-caller range contains
 * embedded bytes decoded as iret instructions, not callable game code. */
void sub_002E2E2E(void)
{
}

/* Zero-caller library data false positives containing byte patterns decoded
 * as iret/iretd. They are excluded through --exclude-manual, not generated
 * or executed as game code. */
void sub_00284041(void) {}
void sub_0031569D(void) {}
void sub_00316465(void) {}
void sub_00317F5B(void) {}
void sub_00319630(void) {}
void sub_00358FAC(void) {}

extern void xbox_Nv2aWbcWait(uint32_t register_va);

/* Most kicks only publish CPU stores. Bound the producer's distance from GET
 * to 256 KiB by default, because later lighting decisions can otherwise race
 * the executor's readbacks. WBC is acknowledged between executor passes;
 * waiting at every kick would serialize the frame. Keep the guest EAX/ECX
 * results and return-stack adjustment.
 *
 * After the producer wraps (native 344770 writes a jump at the old PUT and
 * restarts at the ring start, device+0x24..+0x28), GET still walks to the end
 * before following that jump: the distance is (end - GET) + (PUT - start).
 * Waiting at every wrap regardless of that distance drained the executor
 * about once a frame. Layouts outside the ring keep the full synchronization.
 * MM3_PRODUCER_LAG_KB=0 waits at every kick, as the fork's xbox_Nv2aWbcFlush
 * does; the bound is this port's measured default. */
extern uint32_t nv2a_pb_exec_cursor(void);

/* Bytes from `consumed` to PUT along the ring; all ones when `consumed` is
 * not a position behind PUT in this ring (then the caller waits). */
static uint32_t kick_ring_lag(uint32_t device, uint32_t current, uint32_t consumed)
{
    uint32_t start, limit;
    if (current >= consumed) return current - consumed;
    start = MEM32(device + 0x24u) & 0x0FFFFFFFu;
    limit = MEM32(device + 0x28u) & 0x0FFFFFFFu;
    return !s_kick_wrap_sync && start < limit && current >= start && consumed < limit ?
           (limit - consumed) + (current - start) : 0xFFFFFFFFu;
}

#ifndef _WIN32
#include <time.h>
/* What the title's drawing thread did when it sent nothing for longer than a frame may take: worked, read
 * files, or waited (for the GPU, another thread, or its turn on a processor). */
static int64_t s_gap_wall, s_gap_cpu, s_gap_read;
static int64_t gap_clock(clockid_t id)
{
    struct timespec ts;
    clock_gettime(id, &ts);
    return ts.tv_sec * 1000000000ll + ts.tv_nsec;
}
static void mm3_gap_begin(void)
{
    extern int64_t xbox_FileReadNs(void);
    static unsigned told;
    static int64_t minute;
    int64_t now = gap_clock(CLOCK_MONOTONIC), wall = now - s_gap_wall, cpu, reading;
    if (!s_gap_wall || wall < 28000000 || wall > 1000000000) return;
    if (now - minute > 60000000000ll) { minute = now; told = 0; }      /* menus at 30 fps had used up all lines before a race */
    if (told >= (wall > 40000000 ? 200u : 60u)) return;
    told++;
    cpu = gap_clock(CLOCK_THREAD_CPUTIME_ID) - s_gap_cpu;
    reading = xbox_FileReadNs() - s_gap_read;
    fprintf(stderr, "[MM3_GAP] the game sent nothing for %.1f ms: %.1f working, %.1f reading files, %.1f waiting\n",
            wall / 1e6, cpu / 1e6, reading / 1e6, wall - cpu - reading > 0 ? (wall - cpu - reading) / 1e6 : 0.0);
}
static void mm3_gap_end(void)
{
    extern int64_t xbox_FileReadNs(void);
    s_gap_wall = gap_clock(CLOCK_MONOTONIC);
    s_gap_cpu = gap_clock(CLOCK_THREAD_CPUTIME_ID);
    s_gap_read = xbox_FileReadNs();
}
#else
static void mm3_gap_begin(void) {}
static void mm3_gap_end(void) {}
#endif

void sub_00344AB0(void)
{
    if (s_kick_stats) mm3_gap_begin();
    {   /* D3D's kick runs on the game's render thread: the one spike
         * reports sample (RECOMP_SPIKE_CAPTURE). */
        extern void recomp_sampler_watch_current_thread(void);
        extern void xbox_PlaceThread(int role);   /* XBOX_PLACE_GAME = 0 */
        static int watched;
        if (!watched) { watched = 1; recomp_sampler_watch_current_thread(); xbox_PlaceThread(0); }
    }
    mm3_producer_diagnostics_kick();
    uint32_t device = MEM32(0x351F48u);
    g_eax = MEM32(device + 0x17C8u);
    g_ecx = MEM32(g_eax + 0x100410u) | 0x10000u;
    _mm_sfence();
    uint32_t current = MEM32(device) & 0x0FFFFFFFu;
    uint32_t consumed = MEM32(MEM32(device + 0x17C0u) + 0x44u);
    uint32_t lag = kick_ring_lag(device, current, consumed);
    if (s_kick_cursor) {
        /* GET moves once a whole executor pass has run, so bounding by it
         * alone stalled the game while each pass ran and left the executor
         * idle afterwards (330 ms/s of waits in dense streets). The executor's
         * own ring position gives the same bound on unexecuted commands. */
        uint32_t executed = kick_ring_lag(device, current, nv2a_pb_exec_cursor() & 0x0FFFFFFFu);
        if (executed < lag) lag = executed;
    }
    LARGE_INTEGER begin = {0}, end;
    if (s_kick_stats) {
        ++s_kick_count;
        if (current < consumed) ++s_kick_wraps;
        QueryPerformanceCounter(&begin);
    }
    if (lag > s_kick_lag) {
        MEM32(g_eax + 0x100410u) = g_ecx;
        xbox_Nv2aWbcWait(g_eax + 0x100410u);
        if (s_kick_stats) {
            QueryPerformanceCounter(&end);
            ++s_kick_waits;
            s_kick_wait_ticks += end.QuadPart - begin.QuadPart;
            if (end.QuadPart - begin.QuadPart > s_kick_wait_max) s_kick_wait_max = end.QuadPart - begin.QuadPart;
            begin = end;
        }
    }
    if (s_kick_stats) { mm3_kick_report(begin.QuadPart); mm3_gap_end(); }
    g_esp += 4;
}
