/* How fast this build runs the game's own code, without the game: no window, no sound, no save.
 *
 * Linked with the objects of a finished build in place of main.c (compare.py). The recompiled functions run with their
 * real callees on made-up memory: the program's own data where the console had it, and beyond it objects full of small
 * numbers, floats and pointers to each other, each beginning with the address of one of the program's tables of
 * functions. Many functions end at once or fault on that; the rest do ordinary work, the same in every build.
 *
 *   speed find  XBE CASES > found      CASES: lines "address calls"; tries each function from a few starting points and
 *                                      writes those that return, with a sum of all memory they wrote
 *                                      find-direct: objects without tables, so only the program's own direct calls run
 *   speed show  XBE address start    what one of those calls leaves, word by word
 *   speed time  XBE CASES CALLS        CASES: lines "address start calls"; makes CALLS calls in a fixed random order,
 *                                      drawn by the number of calls, and prints the time spent inside them
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#else
#define _GNU_SOURCE
#include <signal.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <time.h>
#include <x86intrin.h>
#endif
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"

extern recomp_func_t recomp_lookup(uint32_t va);
extern recomp_func_t recomp_lookup_manual(uint32_t va);
extern ptrdiff_t g_xbox_mem_offset;

#define SPACE 0x100010000ull
#define PAGE 4096u
#define PAGES_MOST 96
#define OBJECTS 0x01000000u             /* 16 MB of objects, 64 bytes apart */
#define OBJECT_MASK 0x00FFFFC0u
#define STACK_TOP 0x02F80000u
#define STACK_LOW 0x02F00000u

/* Defined in main.c, which this program replaces. */
void mm3_quit_game(void) { abort(); }
void sub_00083A6C(void) { g_eax = 0; g_esp += 4; }

static unsigned char *base, *image;
static uint32_t image_end = 0;
static uint32_t *tables; static unsigned table_count;
static uint32_t touched[PAGES_MOST]; static int touched_count;
static unsigned char (*saved)[PAGE];
static int s_stop;
#ifdef _WIN32
static jmp_buf s_out;
#define ESCAPE() longjmp(s_out, 1)
/* Without a frame longjmp restores the registers and unwinds nothing: the stack it leaves is not one to walk. */
#define TRY() (setjmp(s_out) || (((_JUMP_BUFFER *)s_out)->Frame = 0, 0))
#else
static sigjmp_buf s_out;
#define ESCAPE() siglongjmp(s_out, 1)
#define TRY() sigsetjmp(s_out, 1)
#endif

/* kernel/icall_diagnostics.c, replaced as a whole: a call that leads nowhere (the console's system functions are not
 * here, and made-up objects hold nonsense) moves the stack pointer in ways that say nothing, so it ends the case. */
static int s_running;
static void nowhere(void) { if (s_running) { s_stop = 3; ESCAPE(); } }
void recomp_icall_fail_log(uint32_t va) { (void)va; nowhere(); }
void recomp_icall_not_code_log(uint32_t va) { (void)va; nowhere(); }
void xbox_icall_set_trace_all(int enabled) { (void)enabled; }
void xbox_icall_set_report_hook(void (*hook)(const void *)) { (void)hook; }
int xbox_icall_read(uint32_t va, void *out, size_t size) { (void)va; (void)out; (void)size; return 0; }

static uint32_t mix(uint32_t v) { v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; v ^= v >> 16; return v; }

static void open_page(uint32_t page)
{
#ifdef _WIN32
    VirtualAlloc(base + (size_t)page * PAGE, PAGE, MEM_COMMIT, PAGE_READWRITE);
#else
    mprotect(base + (size_t)page * PAGE, PAGE, PROT_READ | PROT_WRITE);
#endif
}

static void contents(uint32_t page, uint32_t *p)
{
    uint32_t at = page * PAGE, i;
    if (at < image_end) { memcpy(p, image + at, PAGE); return; }
    for (i = 0; i < PAGE / 4; ++i) {
        uint32_t r = mix(page * 1024 + i);
        float f;
        if (!(i & 15) && table_count) { p[i] = tables[r % table_count]; continue; }
        switch (r & 7) {
        case 0: case 1: f = (float)((int)(r >> 8 & 0xFFFF) - 32768) / 256.0f; memcpy(&p[i], &f, 4); break;
        case 2: f = (float)(r >> 8 & 0xFFF) / 4096.0f; memcpy(&p[i], &f, 4); break;
        case 3: p[i] = r >> 29; break;
        case 4: p[i] = r >> 26; break;
        case 5: p[i] = 0; break;
        default: p[i] = OBJECTS + (r >> 4 & OBJECT_MASK); break;
        }
    }
}

static void fill(uint32_t page) { contents(page, (uint32_t *)(base + (size_t)page * PAGE)); }

/* 1: the page is there now. */
static int fault(uintptr_t a)
{
    uint32_t page;
    if (a < (uintptr_t)base || a - (uintptr_t)base >= SPACE - 0x10000u || touched_count >= PAGES_MOST) return 0;
    page = (uint32_t)((a - (uintptr_t)base) / PAGE);
    if (page * (uint64_t)PAGE >= image_end && (page < OBJECTS / PAGE || page >= STACK_TOP / PAGE + 1)) return 0;     /* nothing there */
    open_page(page);
    fill(page);
    touched[touched_count++] = page;
    return 1;
}

#ifdef _WIN32
static volatile LONG s_guard;
static LONG CALLBACK on_exception(EXCEPTION_POINTERS *ep)
{
    if (!s_guard) return EXCEPTION_CONTINUE_SEARCH;
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && fault((uintptr_t)ep->ExceptionRecord->ExceptionInformation[1]))
        return EXCEPTION_CONTINUE_EXECUTION;
    if (ep->ExceptionRecord->ExceptionCode < 0x80000000u) return EXCEPTION_CONTINUE_SEARCH;
    s_stop = 1;
    /* Go on in the escape routine, on this stack. */
    ep->ContextRecord->Rsp = (ep->ContextRecord->Rsp - 256) & ~15ull;
    ep->ContextRecord->Rsp -= 8;
    { static void escape(void); ep->ContextRecord->Rip = (DWORD64)(uintptr_t)&escape; }
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void escape(void) { ESCAPE(); }
#else
static void on_signal(int sig, siginfo_t *si, void *context)
{
    (void)context;
    if (sig == SIGSEGV && fault((uintptr_t)si->si_addr)) return;
    s_stop = sig;
    ESCAPE();
}
#endif

/* Functions that never return: a clock ends them. */
#ifdef _WIN32
static HANDLE s_worker;
static volatile LONG s_deadline_run, s_deadline_seen;
static DWORD WINAPI clock_thread(void *unused)
{
    LONG last = 0; int same = 0;
    (void)unused;
    for (;;) {
        LONG now;
        Sleep(5);
        now = s_deadline_run;
        same = now && now == last ? same + 1 : 0;
        last = now;
        if (same >= 4) {
            CONTEXT c;
            SuspendThread(s_worker);
            if (s_deadline_run == now) {
                c.ContextFlags = CONTEXT_FULL;
                if (GetThreadContext(s_worker, &c) && c.Rip) {
                    s_stop = 2;
                    c.Rsp = ((c.Rsp - 256) & ~15ull) - 8;
                    c.Rip = (DWORD64)(uintptr_t)&escape;
                    SetThreadContext(s_worker, &c);
                }
            }
            ResumeThread(s_worker);
            same = 0;
        }
    }
}
static LONG s_runs;
static void limit(int ms) { (void)ms; s_deadline_run = ms ? ++s_runs : 0; }
#else
static void limit(int ms)
{
    struct itimerval t = { { 0, 0 }, { ms / 1000, ms % 1000 * 1000 } };
    setitimer(ITIMER_REAL, &t, NULL);
}
#endif

static double now_ns(void)
{
#ifdef _WIN32
    LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return (double)c.QuadPart * 1e9 / (double)f.QuadPart;
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec;
#endif
}
static inline uint64_t ticks(void) { unsigned a; uint64_t t = __rdtscp(&a); _mm_lfence(); return t; }

static void setup(uint32_t va, uint32_t start)
{
    uint32_t r = mix(va * 31u + start * 0x9E3779B9u), i;
#define OBJECT(k) (OBJECTS + (mix(r + (k)) & OBJECT_MASK))
    g_ecx = OBJECT(1); g_esi = OBJECT(2); g_edi = OBJECT(3); g_ebx = OBJECT(4);
    g_eax = start & 1 ? OBJECT(5) : mix(r + 5) & 7; g_edx = start & 2 ? OBJECT(6) : mix(r + 6) & 7;
    g_ebp = STACK_TOP - 0x200; g_esp = STACK_TOP - 0x400;
    g_seh_ebp = g_ebp; g_fs_base = OBJECTS + 0x40; g_df = 0; g_eflags = 0x202; g_mxcsr = 0x1F80;
    g_fp_top = 0; g_fp_control_word = 0x027F; g_fp_cc = 0x4000; g_fp_cmp = 0;
    for (i = 0; i < 8; ++i) g_fp_stack[i] = (double)(int)(mix(r + 20 + i) % 2001) / 8.0;
    /* The return address and the arguments: objects, small numbers and floats. */
    for (i = 0; i < 24; ++i) {
        uint32_t v = mix(r + 40 + i), word;
        float f = (float)(v >> 8 & 0xFFFF) / 1024.0f;
        if (i == 0) word = 0xDEAD0000u;
        else if ((v & 3) < 2) word = OBJECTS + (v >> 4 & OBJECT_MASK);
        else if ((v & 3) == 2) word = v >> 29;
        else memcpy(&word, &f, 4);
        MEM32(g_esp + i * 4) = word;
    }
}

static int run(recomp_func_t fn, uint32_t va, uint32_t start, int ms)
{
    s_stop = 0;
    if (!TRY()) {
        setup(va, start);
        limit(ms);
        s_running = 1;
        fn();
        s_running = 0;
        limit(0);
    }
    s_running = 0;
    limit(0);
    return s_stop;
}

static uint64_t memory_sum(void)
{
    uint64_t sum = 0;
    static uint32_t fresh[PAGE / 4];
    int i; unsigned j;
    for (i = 0; i < touched_count; ++i) {
        const uint32_t at = touched[i] * PAGE, *w = (const uint32_t *)(base + (size_t)at);
        uint64_t h = 1469598103934665603ull ^ touched[i];
        if (at >= STACK_LOW && at <= STACK_TOP) continue;           /* what is left below the stack pointer nobody reads */
        contents(touched[i], fresh);
        if (!memcmp(fresh, w, PAGE)) continue;                      /* only read, and a read nobody needs may be left out */
        for (j = 0; j < PAGE / 4; ++j) {
            uint32_t v = w[j];
            if ((v & 0x7F800000u) == 0x7F800000u && (v & 0x007FFFFFu)) v = 0x7FC00000u;     /* which NaN is the compiler's choice */
            h = (h ^ v) * 1099511628211ull;
        }
        sum += h * 0x9E3779B97F4A7C15ull;
    }
    return sum;
}

static void close_pages(void)
{
    int i;
    for (i = 0; i < touched_count; ++i) {
#ifdef _WIN32
        VirtualFree(base + (size_t)touched[i] * PAGE, PAGE, MEM_DECOMMIT);
#else
        mprotect(base + (size_t)touched[i] * PAGE, PAGE, PROT_NONE);
#endif
    }
    touched_count = 0;
}

static int load(const char *path)
{
    FILE *f = fopen(path, "rb");
    static unsigned char head[0x1000];
    uint32_t size, sections, at, i, header;
    if (!f || fread(head, 1, sizeof head, f) != sizeof head || memcmp(head, "XBEH", 4)) return 0;
#define U32(o) (*(uint32_t *)(head + (o)))
    header = U32(0x104);
    size = U32(0x10C); sections = U32(0x11C); at = U32(0x120) - header;
    image_end = (header + size + PAGE - 1) & ~(PAGE - 1);
    image = (unsigned char *)calloc(1, image_end);
    memcpy(image + header, head, sizeof head);
    for (i = 0; i < sections; ++i, at += 56) {
        const uint32_t va = U32(at + 4), raw = U32(at + 12), bytes = U32(at + 16);
        if (va + bytes > image_end || fseek(f, (long)raw, SEEK_SET) || fread(image + va, 1, bytes, f) != bytes) { fclose(f); return 0; }
    }
    fclose(f);
    /* Tables of functions: four words in a row that are addresses of recompiled functions. */
    tables = (uint32_t *)malloc(sizeof *tables * 65536);
    for (i = 0x360000; i + 16 <= image_end && table_count < 65536; i += 4) {
        const uint32_t *w = (const uint32_t *)(image + i);
        if (w[0] >= 0x11000 && w[0] < 0x360000 && w[1] >= 0x11000 && w[1] < 0x360000 && w[2] >= 0x11000 && w[2] < 0x360000 &&
            w[3] >= 0x11000 && w[3] < 0x360000 && recomp_lookup(w[0]) && recomp_lookup(w[1]) && recomp_lookup(w[2]) && recomp_lookup(w[3])) {
            tables[table_count++] = i;
            i += 12;
        }
    }
    return 1;
}

typedef struct { recomp_func_t fn; uint32_t va, start; double calls; int pages; uint32_t page[PAGES_MOST]; unsigned char *kept; } Case;

int main(int argc, char **argv)
{
    FILE *f;
    char line[256];
    int find;
    if (argc < 4) return 2;
    find = !strncmp(argv[1], "find", 4);
#ifdef _WIN32
    base = (unsigned char *)VirtualAlloc(NULL, SPACE, MEM_RESERVE, PAGE_NOACCESS);
    AddVectoredExceptionHandler(1, on_exception);
    s_guard = 1;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_worker, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(NULL, 0, clock_thread, NULL, 0, NULL);
#else
    {
        static char altstack[1 << 16];
        stack_t ss = { .ss_sp = altstack, .ss_size = sizeof altstack };
        struct sigaction sa;
        int signals[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGABRT, SIGALRM }, i;
        base = (unsigned char *)mmap(NULL, SPACE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        sigaltstack(&ss, NULL);
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_signal; sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        for (i = 0; i < (int)(sizeof signals / sizeof *signals); ++i) sigaction(signals[i], &sa, NULL);
    }
#endif
    g_xbox_mem_offset = (ptrdiff_t)base;
    if (!load(argv[2])) { fprintf(stdout, "cannot read %s\n", argv[2]); return 2; }
    if (strstr(argv[1], "direct")) table_count = 0;
    if (!strncmp(argv[1], "show", 4)) {
        /* speed show XBE address start: what the call leaves, word by word */
        const uint32_t va = (uint32_t)strtoul(argv[3], NULL, 16), start = argc > 4 ? (uint32_t)atoi(argv[4]) : 0;
        static uint32_t before[PAGE / 4];
        recomp_func_t fn = recomp_lookup_manual(va);
        int i; unsigned j;
        if (!fn) fn = recomp_lookup(va);
        if (!fn) return 2;
        i = run(fn, va, start, 200);
        printf("stop %d esp %+d eax %08X ecx %08X edx %08X ebx %08X ebp %08X esi %08X edi %08X\n", i, (int)(g_esp - (STACK_TOP - 0x400)),
               g_eax, g_ecx, g_edx, g_ebx, g_ebp, g_esi, g_edi);
        for (i = 0; i < touched_count; ++i) {
            const uint32_t at = touched[i] * PAGE, *w = (const uint32_t *)(base + (size_t)at);
            if (at >= STACK_LOW && at <= STACK_TOP) continue;
            contents(touched[i], before);
            printf("page %08X\n", at);
            for (j = 0; j < PAGE / 4; ++j) if (w[j] != before[j]) printf("%08X %08X -> %08X\n", at + j * 4, before[j], w[j]);
        }
        return 0;
    }
    f = fopen(argv[3], "r");
    if (!f) return 2;
    if (find) {
        unsigned from = argc > 4 ? (unsigned)atoi(argv[4]) : 0, shares = argc > 5 ? (unsigned)atoi(argv[5]) : 1, n = 0;
        while (fgets(line, sizeof line, f)) {
            unsigned va; double calls; uint32_t start;
            recomp_func_t fn;
            if (sscanf(line, "%x %lf", &va, &calls) != 2 || n++ % shares != from) continue;
            fn = recomp_lookup_manual(va);
            if (!fn) fn = recomp_lookup(va);
            if (!fn) continue;
            for (start = 0; start < 6; ++start) {
                uint64_t sum;
                double t0;
                close_pages();
                t0 = now_ns();
                if (run(fn, va, start, 20) || g_esp < STACK_TOP - 0x400 + 4 || g_esp > STACK_TOP - 0x400 + 0x80) continue;
                if (now_ns() - t0 > 4e6) continue;
                sum = memory_sum();
                printf("%08X %u %.0f %016llx %d %08X\n", va, start, calls, (unsigned long long)sum, touched_count, (unsigned)g_esp);
                fflush(stdout);
            }
        }
        return 0;
    }
    {
        static Case *cases; int count = 0, most = 0, i, passes;
        const int calls = argc > 4 ? atoi(argv[4]) : 100000;
        double total = 0, *upto; uint32_t *order; uint64_t none = ~0ull;
        while (fgets(line, sizeof line, f)) {
            unsigned va, start; double n; Case *c; int k;
            if (sscanf(line, "%x %u %lf", &va, &start, &n) != 3) continue;
            if (count == most) cases = (Case *)realloc(cases, sizeof *cases * (size_t)(most = most ? most * 2 : 1024));
            c = &cases[count];
            c->fn = recomp_lookup_manual(va);
            if (!c->fn) c->fn = recomp_lookup(va);
            c->va = va; c->start = start; c->calls = n;
            close_pages();
            if (run(c->fn, va, start, 200)) continue;
            c->pages = touched_count;
            c->kept = (unsigned char *)malloc((size_t)PAGE * (size_t)(touched_count + 1));
            for (k = 0; k < touched_count; ++k) {
                c->page[k] = touched[k];
                fill(touched[k]);
                memcpy(c->kept + (size_t)k * PAGE, base + (size_t)touched[k] * PAGE, PAGE);
            }
            count++;
        }
        /* All pages of all cases stay open from here on. */
        for (i = 0; i < count; ++i) { int k; for (k = 0; k < cases[i].pages; ++k) open_page(cases[i].page[k]); }
        upto = (double *)malloc(sizeof *upto * (size_t)count);
        for (i = 0; i < count; ++i) upto[i] = total += cases[i].calls;
        order = (uint32_t *)malloc(sizeof *order * (size_t)calls);
        for (i = 0; i < calls; ++i) {
            const double at = total * ((double)mix((uint32_t)i * 2654435761u + 7u) / 4294967296.0);
            int lo = 0, hi = count - 1;
            while (lo < hi) { const int m = (lo + hi) / 2; if (upto[m] <= at) lo = m + 1; else hi = m; }
            order[i] = (uint32_t)lo;
        }
        for (i = 0; i < 1000; ++i) { uint64_t t = ticks(); t = ticks() - t; if (t < none) none = t; }
        for (passes = 0; passes < 5; ++passes) {
            uint64_t inside = 0, t0 = ticks();
            const double began = now_ns();
            double hz;
            int ended = 0;
            touched_count = PAGES_MOST;             /* any page not seen before ends the call */
            for (i = 0; i < calls; ++i) {
                Case *c = &cases[order[i]];
                int k;
                for (k = 0; k < c->pages; ++k) memcpy(base + (size_t)c->page[k] * PAGE, c->kept + (size_t)k * PAGE, PAGE);
                s_stop = 0;
                if (!TRY()) {
                    uint64_t t;
                    setup(c->va, c->start);
                    s_running = 1;
                    t = ticks();
                    c->fn();
                    inside += ticks() - t - none;
                } else ended++;
                s_running = 0;
            }
            hz = (double)(ticks() - t0) / (now_ns() - began);
            printf("PASS %d calls %d cases %d ended %d %.2f ns a call\n", passes, calls, count, ended, (double)inside / hz / calls);
            fflush(stdout);
        }
    }
    return 0;
}
