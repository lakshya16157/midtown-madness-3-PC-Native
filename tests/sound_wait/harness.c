/* The game's own sound library (recompiled) on the sound chip's model, without the game: how long does the game's
 * thread stand still in it? Threads placed as on a phone with one fast core for the title: the title and the sound's
 * effects on it, the voices on another. Built and run by run.sh; settings from the environment:
 *
 *   H_CPU        first of the 8 cores to use          H_FX_US, H_VP_US   load of a frame of the effects and voices, us
 *   H_FX_NICE    priority of the effects' thread      H_N, H_BED, H_FADE sounds started and freed, playing on, faded
 *   H_STRESS=1   H_THREADS game threads for H_SECONDS making random calls; no voice may be lost
 *   H_REVERB=1   the hand-over of changed reverb settings
 *   MM3_SOUND_WAIT=0   the library's own waiting loops */
#define main mm3_original_main
static void harness_entry(void);
#define xbe_entry_point harness_entry
static int harness_no_graphics(void);
#define xbox_HostGraphicsInitPushbuffer harness_no_graphics
#include "../../src/main.c"
#undef main
static int harness_no_graphics(void) { return 1; }
#include <sched.h>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#include <time.h>
#include "apu_state.h"
extern void (*recomp_lookup(uint32_t))(void);
static int env(const char *n, int d) { const char *e = getenv(n); return e && *e ? atoi(e) : d; }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double cpu_ms(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void burn(int us) { double end = cpu_ms() + us / 1e3; while (cpu_ms() < end) {} }
static void place(int cpu, int n, int nice_level)
{
    cpu_set_t s; CPU_ZERO(&s);
    for (int i = 0; i < n; i++) CPU_SET(cpu + i, &s);
    sched_setaffinity(0, sizeof s, &s);
    if (setpriority(PRIO_PROCESS, (id_t)gettid(), nice_level)) perror("nice");
}
static volatile int s_frames, s_jobs;
void __real_mcpx_apu_dsp_frame(MCPXAPUState *d, float m[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME], int div);
void __wrap_mcpx_apu_dsp_frame(MCPXAPUState *d, float m[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME], int div)
{
    static int placed, load;
    if (!placed) { placed = 1; load = env("H_FX_US", 380); place(env("H_CPU", 2), 1, env("H_FX_NICE", -6)); }
    __real_mcpx_apu_dsp_frame(d, m, div);
    burn(load); s_jobs++;
}
void __real_mcpx_apu_vp_frame(MCPXAPUState *d, float m[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME]);
void __wrap_mcpx_apu_vp_frame(MCPXAPUState *d, float m[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME])
{
    static int placed, load;
    if (!placed) { placed = 1; load = env("H_VP_US", 280); place(env("H_CPU", 2) + 2, 4, -19); }
    __real_mcpx_apu_vp_frame(d, m);
    burn(load); s_frames++;
}
static uint32_t gcall(uint32_t va, int n, ...)
{
    uint32_t a[8], esp0 = g_esp; va_list l; va_start(l, n);
    for (int i = 0; i < n; i++) a[i] = va_arg(l, uint32_t);
    va_end(l);
    for (int i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = a[i]; }
    g_esp -= 4; MEM32(g_esp) = 0xDEAD0000u;
    recomp_lookup(va)();
    if (g_esp != esp0) { fprintf(stderr, "stack off by %d after %08X\n", (int)(g_esp - esp0), va); g_esp = esp0; }
    return g_eax;
}
static uint32_t s_ds, s_box, s_data; enum { BYTES = 96000 };
static uint32_t make(int loop)
{
    uint32_t desc = s_box, fmt = s_box + 0x40, out = s_box + 0x80;
    memset((void *)XBOX_PTR(s_box), 0, 0x100);
    MEM16(fmt) = 1; MEM16(fmt + 2) = 1; MEM32(fmt + 4) = 48000; MEM32(fmt + 8) = 96000; MEM16(fmt + 12) = 2; MEM16(fmt + 14) = 16;
    MEM32(desc) = 0x18; MEM32(desc + 12) = fmt;
    uint32_t hr = gcall(0x0027973F, 4, s_ds, desc, out, 0u), buf = MEM32(out);
    if (hr || !buf) { fprintf(stderr, "create failed %08X\n", hr); return 0; }
    hr = gcall(0x00277C28, 3, buf, s_data, (uint32_t)BYTES);
    if (hr) fprintf(stderr, "data %08X\n", hr);
    gcall(0x00277A90, 2, buf, (uint32_t)-1500);
    hr = gcall(0x00277B70, 4, buf, 0u, 0u, (uint32_t)loop);
    if (hr) fprintf(stderr, "play %08X\n", hr);
    return buf;
}
static int cmp(const void *a, const void *b) { double x = *(double *)a, y = *(double *)b; return (x > y) - (x < y); }
static void show(const char *what, double *v, int n)
{
    double sum = 0; int over5 = 0, over20 = 0, over50 = 0;
    for (int i = 0; i < n; i++) { sum += v[i]; over5 += v[i] > 5; over20 += v[i] > 20; over50 += v[i] > 50; }
    qsort(v, n, sizeof *v, cmp);
    printf("%-26s n=%d  half under %.2f ms, 90%% under %.2f, longest %.2f, sum %.0f ms | over 5 ms: %d, over 20: %d, over 50: %d\n",
           what, n, v[n / 2], v[n * 9 / 10], v[n - 1], sum, over5, over20, over50);
}

/* ---- stress: several game threads at once --------------------------------------------------------------------- */
#include "xbox_memory_layout.h"
extern void xbox_DpcMarkGuestThread(void);
enum { OP_LOOP, OP_SHOT, OP_STOP, OP_FADE, OP_AGAIN, OP_SEEK, OP_PITCH, OP_FREE, OP_WORK, OP_STATUS, OP_OPEN, OP_FEED, OP_FLUSH, OP_LEAVE, OP_CLOSE, OPS };
static const char *const op_name[OPS] = { "start a loop", "start a short sound", "stop", "fade out", "play again", "set position",
                                          "volume, pitch", "free", "DoWork", "status",
                                          "open a stream", "feed it", "flush it", "fade it out", "close it" };
typedef struct { double longest[OPS], sum[OPS]; int n[OPS], over2[OPS], over5[OPS]; unsigned seed; uint32_t box; int failed, seconds, hanging; long packets; } Stress;
static uint32_t make2(uint32_t box, int loop, uint32_t bytes)
{
    uint32_t desc = box, fmt = box + 0x40, out = box + 0x80;
    memset((void *)XBOX_PTR(box), 0, 0x100);
    MEM16(fmt) = 1; MEM16(fmt + 2) = 1; MEM32(fmt + 4) = 48000; MEM32(fmt + 8) = 96000; MEM16(fmt + 12) = 2; MEM16(fmt + 14) = 16;
    MEM32(desc) = 0x18; MEM32(desc + 12) = fmt;
    if (gcall(0x0027973F, 4, s_ds, desc, out, 0u) || !MEM32(out)) return 0;
    uint32_t buf = MEM32(out);
    gcall(0x00277C28, 3, buf, s_data, bytes);
    gcall(0x00277A90, 2, buf, (uint32_t)-2500);
    gcall(0x00277B70, 4, buf, 0u, 0u, (uint32_t)loop);
    return buf;
}
/* Streams, as the music plays: six packets each, their states in guest memory (0x8000000A: pending). */
enum { PACKETS = 6, PENDING = 0x8000000A };
typedef struct { uint32_t stream, box; } Stream;
static uint32_t stream_call(uint32_t stream, uint32_t method, uint32_t a, uint32_t b) { return gcall(MEM32(MEM32(stream) + method), method == 0x10 ? 3 : 1, stream, a, b); }
static int stream_pending(Stream *m) { int n = 0; for (int i = 0; i < PACKETS; i++) n += MEM32(m->box + 0x200 + 4 * i) == PENDING; return n; }
static int stream_open(Stream *m)
{
    uint32_t desc = m->box, fmt = m->box + 0x40, out = m->box + 0x80;
    memset((void *)XBOX_PTR(m->box), 0, 0x400);
    MEM16(fmt) = 1; MEM16(fmt + 2) = 1; MEM32(fmt + 4) = 44100; MEM32(fmt + 8) = 88200; MEM16(fmt + 12) = 2; MEM16(fmt + 14) = 16;
    MEM32(desc + 4) = PACKETS; MEM32(desc + 8) = fmt;
    if (gcall(0x00279664, 4, s_ds, desc, out, 0u) || !MEM32(out)) return 0;
    m->stream = MEM32(out); return 1;
}
static int stream_feed(Stream *m, unsigned *seed)
{
    int fed = 0;
    for (int i = 0; i < PACKETS; i++) {
        uint32_t pkt = m->box + 0x100 + 24 * i, status = m->box + 0x200 + 4 * i;
        if (MEM32(status) == PENDING) continue;
        MEM32(pkt) = s_data; MEM32(pkt + 4) = 256u + (rand_r(seed) % 15) * 256u; MEM32(pkt + 8) = 0; MEM32(pkt + 12) = status; MEM32(pkt + 16) = 0;
        if (!stream_call(m->stream, 0x10, pkt, 0)) fed++;
    }
    return fed;
}
static void stress(Stress *t)
{
    Stream music[3] = { { 0 } }; for (int i = 0; i < 3; i++) music[i].box = t->box + 0x400 + 0x400 * i;
    uint32_t held[12] = { 0 }; double end = now_ms() + t->seconds * 1e3, busy = now_ms();
    while (now_ms() < end) {
        int k = rand_r(&t->seed) % 12, op = rand_r(&t->seed) % OPS; uint32_t b = held[k];
        Stream *m = &music[k % 3];
        if (op >= OP_OPEN) op = !m->stream ? OP_OPEN : op == OP_OPEN ? OP_FEED : op;
        else if (!b) op = op % 3 == 0 ? OP_LOOP : op % 3 == 1 ? OP_SHOT : OP_WORK;
        else if (op <= OP_SHOT) op = OP_FREE;
        double a = now_ms();
        switch (op) {
        case OP_LOOP: held[k] = make2(t->box, 1, BYTES); t->failed += !held[k]; break;
        case OP_SHOT: held[k] = make2(t->box, 0, 512 + (rand_r(&t->seed) % 40) * 128); t->failed += !held[k]; break;
        case OP_STOP: gcall(0x00277B94, 1, b); break;
        case OP_FADE: gcall(0x00277BAC, 4, b, 0u, 0u, 1u); break;
        case OP_AGAIN: gcall(0x00277B70, 4, b, 0u, 0u, (uint32_t)(rand_r(&t->seed) & 1)); break;
        case OP_SEEK: gcall(0x00277C48, 2, b, (uint32_t)(rand_r(&t->seed) % 4) * 64u); break;
        case OP_PITCH: gcall(0x00277A90, 2, b, (uint32_t)-(rand_r(&t->seed) % 5000)); gcall(0x002788B2, 2, b, 8000u + rand_r(&t->seed) % 60000); break;
        case OP_FREE: gcall(0x0027666D, 1, b); held[k] = 0; break;
        case OP_WORK: gcall(0x00277CFA, 0); break;
        case OP_STATUS: gcall(0x00277C0C, 2, b, t->box + 0xC0); break;
        case OP_OPEN: t->failed += !stream_open(m); break;
        case OP_FEED: t->packets += stream_feed(m, &t->seed); break;
        case OP_FLUSH: stream_call(m->stream, 0x18, 0, 0); t->hanging += stream_pending(m); break;
        case OP_LEAVE: gcall(0x00277CDD, 4, m->stream, 0u, 0u, 3u); break;      /* on its own, with its release envelope */
        case OP_CLOSE: stream_call(m->stream, 4, 0, 0); m->stream = 0; t->hanging += stream_pending(m); break;
        }
        double took = now_ms() - a;
        t->n[op]++; t->sum[op] += took; t->over2[op] += took > 2; t->over5[op] += took > 5; if (took > t->longest[op]) t->longest[op] = took;
        if (now_ms() - busy > 6) { struct timespec p = { 0, 1000000 + rand_r(&t->seed) % 8000000 }; nanosleep(&p, NULL); busy = now_ms(); }
        else burn(rand_r(&t->seed) % 120);
    }
    for (int k = 0; k < 12; k++) if (held[k]) gcall(0x0027666D, 1, held[k]);
    for (int i = 0; i < 3; i++) if (music[i].stream) { stream_call(music[i].stream, 4, 0, 0); t->hanging += stream_pending(&music[i]); }
}
static void *stress_thread(void *arg)
{
    int slot = xbox_worker_stack_alloc();
    g_esp = XBOX_WORKER_STACK_TOP(slot); g_fs_base = xbox_AllocThreadTib(); xbox_DpcMarkGuestThread();
    place(env("H_CPU", 2) + (env("H_APART", 0) ? 6 : 0), 1, -10);
    stress(arg);
    xbox_worker_stack_free(slot); return NULL;
}
static int linked(int list)                                   /* voices in one of the chip's lists, -1: it goes round */
{
    static const uint32_t top[3] = { NV_PAPU_TVL2D, NV_PAPU_TVL3D, NV_PAPU_TVLMP };
    extern MCPXAPUState *g_apu_state; extern uint8_t *g_apu_ram_ptr;
    uint32_t v = g_apu_state->regs[top[list]] & 0xFFFF; int n = 0;
    while (v != 0xFFFF && n < 300) { v = *(uint32_t *)(g_apu_ram_ptr + (g_apu_state->regs[NV_PAPU_VPVADDR] & 0x7FFFFFFu) + v * 0x80 + NV_PAVS_VOICE_TAR_PITCH_LINK) & 0xFFFF; n++; }
    return n >= 300 ? -1 : n;
}
static int room(void)                                         /* how many sounds can play at once */
{
    static uint32_t b[400]; int n = 0;
    while (n < 400 && (b[n] = make2(s_box, 1, BYTES))) n++;
    for (int i = 0; i < n; i++) gcall(0x0027666D, 1, b[i]);
    return n;
}
static void stress_all(void)
{
    enum { MAXT = 4 }; static Stress t[MAXT]; pthread_t id[MAXT]; int threads = env("H_THREADS", 2), all = 0;
    struct timespec settle = { 0, 300000000 };
    int before = room(), l0 = linked(0), l1 = linked(1), l2 = linked(2); nanosleep(&settle, NULL);
    int frames0 = s_frames; double t0 = now_ms();
    for (int i = 0; i < threads; i++) { t[i].seed = 77 + i; t[i].box = xbox_HeapAlloc(0x1000, 4096); t[i].seconds = env("H_SECONDS", 25); }
    for (int i = 1; i < threads; i++) pthread_create(&id[i], NULL, stress_thread, &t[i]);
    stress(&t[0]);
    for (int i = 1; i < threads; i++) pthread_join(id[i], NULL);
    double s = (now_ms() - t0) / 1e3; int frames = s_frames - frames0;
    printf("%d threads, %.0f s, sound produced: %.0f frames a second of 1500\n", threads, s, frames / s);
    for (int o = 0; o < OPS; o++) {
        int n = 0, o2 = 0, o5 = 0; double sum = 0, most = 0;
        for (int i = 0; i < threads; i++) { n += t[i].n[o]; o2 += t[i].over2[o]; o5 += t[i].over5[o]; sum += t[i].sum[o]; if (t[i].longest[o] > most) most = t[i].longest[o]; }
        printf("  %-20s %6d times, %8.1f ms in all, longest %7.2f ms, over 2 ms: %d, over 5 ms: %d\n", op_name[o], n, sum, most, o2, o5); all += n;
    }
    nanosleep(&settle, NULL); gcall(0x00277CFA, 0);
    int e0 = linked(0), e1 = linked(1), e2 = linked(2), after = room(), failed = 0, hanging = 0; long packets = 0;
    for (int i = 0; i < threads; i++) { failed += t[i].failed; hanging += t[i].hanging; packets += t[i].packets; }
    printf("%ld stream packets, %d left pending after a flush or close\n", packets, hanging);
    printf("%d calls, sounds not created %d; room for %d sounds before, %d after; voices in the chip's lists before %d %d %d, after %d %d %d: %s\n",
           all, failed, before, after, l0, l1, l2, e0, e1, e2, before == after && e0 == l0 && e1 == l1 && e2 == l2 && !hanging ? "all accounted for" : "MISMATCH");
    fflush(stdout); fflush(stderr); _exit(0);
}
/* The hand-over of changed reverb settings: made-up objects, the game's own code. */
static void *late_reader(void *box) { struct timespec t = { 0, 40000000 }; nanosleep(&t, NULL); MEM32((uint32_t)(uintptr_t)box + 0x810) = 0; return NULL; }
static void reverb_test(void)
{
    extern volatile LONG mcpx_apu_reverb_put_off; int ok = 1; pthread_t id;
    uint32_t m = xbox_HeapAlloc(0x4000, 4096), fx = m, p1 = m + 0x100, p2 = m + 0x200, li = m + 0x300, se = m + 0x500, base = m + 0x1000, box = base + 0x800;
    memset((void *)XBOX_PTR(m), 0, 0x4000);
    MEM32(fx + 8) = p1; MEM32(p1 + 0x10) = p2; MEM32(p2) = base; MEM32(li + 0xC) = se; MEM32(se + 0xC) = 0xFFFFFFFFu; MEM32(li + 0x14) = fx; MEM32(box + 4) = 0x10;
#define SAY(c) do { int r = (c); ok &= r; printf("  %-4s %s\n", r ? "ok" : "NO", #c); } while (0)
#define RANGE(a, n) (MEM32(fx + 0x18) = (a), MEM32(fx + 0x1C) = (n))
    RANGE(0x1000, 0x40); g_ecx = fx; gcall(0x0027ABEF, 2, 0u, 0u);                    /* free: handed over at once */
    SAY(MEM32(box + 0x10) == 2 && MEM32(box + 8) == 0x1000 && MEM32(box + 0xC) == 0x10 && MEM32(box) == 0x400 - 0x10 - 0x206);
    SAY(MEM32(fx + 0x18) == 0x8000 && MEM32(fx + 0x1C) == 0);
    RANGE(0x1100, 0x80); double t = now_ms(); g_ecx = fx; gcall(0x0027ABEF, 2, 0u, 0u); t = now_ms() - t;   /* still full */
    SAY(t < 1 && mcpx_apu_reverb_put_off == 1 && MEM32(box + 8) == 0x1000 && MEM32(fx + 0x18) == 0x1100 && MEM32(fx + 0x1C) == 0x80);
    g_ecx = li; gcall(0x0027B258, 0); SAY(MEM32(box + 8) == 0x1000 && MEM32(fx + 0x18) == 0x1100);          /* next frame, still full */
    MEM32(box + 0x10) = 0; g_ecx = li; gcall(0x0027B258, 0);                                               /* next frame, taken */
    SAY(MEM32(box + 0x10) == 2 && MEM32(box + 8) == 0x1100 && MEM32(box + 0xC) == 0x20 && MEM32(fx + 0x18) == 0x8000);
    MEM32(box + 0x10) = 0; g_ecx = li; gcall(0x0027B258, 0); SAY(MEM32(box + 0x10) == 0);                   /* nothing left to send */
    setenv("MM3_SOUND_WAIT", "0", 1); printf("  the original loop, with somebody who empties the mailbox after 40 ms:\n");
    MEM32(box + 0x10) = 2; RANGE(0x1200, 0x40); pthread_create(&id, NULL, late_reader, (void *)(uintptr_t)base); t = now_ms(); g_ecx = fx; recomp_func_t f = recomp_lookup(0x0027ABEF);
    extern void sub_0027ABEF_original(void); (void)f; g_esp -= 4; MEM32(g_esp) = 0; g_esp -= 4; MEM32(g_esp) = 0; g_esp -= 4; MEM32(g_esp) = 0; sub_0027ABEF_original();
    printf("  waited %.1f ms\n", now_ms() - t); pthread_join(id, NULL);
    printf("reverb hand-over: %s\n", ok ? "all as it should be" : "FAILED"); fflush(stdout); _exit(!ok);
}
static void harness_entry(void)
{
    int n = env("H_N", 150), bed = env("H_BED", 24), fade = env("H_FADE", 1);
    static double stop[4096], rel[4096], relcpu[4096], play[4096];
    if (n > 4096) n = 4096;
    place(env("H_CPU", 2), 1, -10);
    s_box = xbox_HeapAlloc(0x1000, 4096); s_data = xbox_HeapAlloc(BYTES, 4096);
    for (int i = 0; i < BYTES / 2; i++) ((int16_t *)XBOX_PTR(s_data))[i] = (int16_t)(3000 * sin(i * 0.05));
    uint32_t hr = gcall(0x00279909, 3, 0u, s_box + 0x90, 0u); s_ds = MEM32(s_box + 0x90);
    printf("DirectSoundCreate %08X, object %08X\n", hr, s_ds);
    if (hr || !s_ds) { fflush(stdout); _exit(2); }
    for (int i = 0; i < bed; i++) make(1);
    { struct timespec t = { 0, 300000000 }; nanosleep(&t, NULL); }
    if (env("H_REVERB", 0)) reverb_test();
    if (env("H_STRESS", 0)) stress_all();
    int frames0 = s_frames; double t0 = now_ms(); srand(1);
    for (int i = 0; i < n; i++) {
        double a = now_ms(); uint32_t b = make(1); play[i] = now_ms() - a;
        struct timespec t = { 0, (long)(4 + rand() % 9) * 1000000 + rand() % 1000000 }; nanosleep(&t, NULL);
        burn(env("H_WORK_US", 6000));                      /* the game's own work of a frame */
        a = now_ms(); if (fade && i % 2) gcall(0x00277BAC, 4, b, 0u, 0u, 1u); stop[i] = now_ms() - a;      /* fade out ... */
        a = now_ms(); double c = cpu_ms(); gcall(0x0027666D, 1, b); rel[i] = now_ms() - a; relcpu[i] = cpu_ms() - c;  /* ... and free it */
        if (i % 4 == 0) gcall(0x00277CFA, 0);              /* DirectSoundDoWork */
    }
    double s = (now_ms() - t0) / 1e3;
    printf("sound produced: %.0f frames a second of 1500\n", (s_frames - frames0) / s);
    show("start a sound", play, n); show("stop it with a fade", stop, n); show("free it: time", rel, n); show("free it: processor used", relcpu, n);
    fflush(stdout); fflush(stderr); _exit(0);
}
int main(int argc, char **argv)
{
    setenv("MM3_THREAD_MODE", "inline", 1); setenv("RECOMP_PB_EXEC", "1", 0); setenv("RECOMP_FB_WINDOW", "", 0);
    setenv("SDL_AUDIO_DRIVER", "dummy", 0); setenv("RECOMP_HEADLESS", "1", 0); setenv("MM3_LOG_UNBUFFERED", "1", 0);
    return mm3_original_main(argc, argv);
}
