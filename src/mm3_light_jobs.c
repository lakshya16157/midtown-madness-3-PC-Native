/* The night lights' volumes, built on other cores.
 *
 * sub_00230970 draws every light of the queue in a loop: sub_00013068 builds a light's outline
 * on the screen, the rest of the loop adds it to the vertex buffer. The builder reads the light's
 * record, the camera and constants, and writes only its own stack, the outline and five bounds
 * (checked over its whole call tree), so all of a frame's outlines are handed out at the first
 * light. The loop still takes them one at a time and in order. A light nobody has begun when its
 * turn comes is built in place, as before.
 *
 * MM3_LIGHT_JOBS=0 leaves it out; MM3_LIGHT_JOBS=check builds each light in place as well and
 * reports any difference. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "recomp_types.h"
#include "xbox_memory_layout.h"
#include "mm3_atomics.h"
#include "mm3_jobs.h"
#include "mm3_light_queue.h"
#include "mm3_light_jobs.h"

extern void sub_00013068_original(void);

#define ARGUMENTS 22u                   /* dwords; the outline is 2, the bounds 3 to 7 */
#define RETURN_ADDRESS 0x00230CCEu
#define LIGHTS 1024u
#define OUTLINE 0x400u                  /* 16 vertices of 64 bytes, the caller's buffer */
#define SLOT (OUTLINE + 0x40u)          /* and the bounds */
#define FEWEST 6u                       /* lights worth waking anyone for */
enum { FREE, TAKEN, DONE };

static struct {
    uint32_t arguments[ARGUMENTS], records[LIGHTS], count, slots;
    uint16_t control;
    uint32_t mxcsr;
    _Atomic uint32_t next;
    _Atomic uint8_t state[LIGHTS];
    uint32_t vertices[LIGHTS];          /* what the builder returned */
    int running;
} s_batch;
static int s_mode = -1;                 /* 0 off, 1 on, 2 check */
static struct { uint64_t lights, helped, waited; uint32_t frames, wrong; } s_total;

static uint32_t slot_of(uint32_t light) { return s_batch.slots + light * SLOT; }

/* The builder on the stack at `top`, its results in the light's slot. */
static uint32_t build(uint32_t light, uint32_t top, uint32_t results)
{
    uint32_t esp = top - (ARGUMENTS + 1u) * 4u, i;
    MEM32(esp) = RETURN_ADDRESS;
    for (i = 0; i != ARGUMENTS; ++i) MEM32(esp + 4u + i * 4u) = s_batch.arguments[i];
    MEM32(esp + 8u) = results;
    for (i = 0; i != 5u; ++i) MEM32(esp + 12u + i * 4u) = results + OUTLINE + i * 4u;
    g_esp = esp;
    g_eax = s_batch.records[light];
    sub_00013068_original();
    return g_eax;
}

static void work(void *context, const Mm3JobWorker *worker)
{
    (void)context;
    g_fp_control_word = s_batch.control;
    g_mxcsr = s_batch.mxcsr;
    g_fp_top = 0;
    g_df = 0;
    for (;;) {
        uint32_t light = atomic_fetch_add_explicit(&s_batch.next, 1u, memory_order_relaxed);
        uint8_t expected = FREE;
        if (light >= s_batch.count) return;
        if (!atomic_compare_exchange_strong_explicit(&s_batch.state[light], &expected, TAKEN, memory_order_relaxed, memory_order_relaxed))
            continue;
        s_batch.vertices[light] = build(light, worker->stack, slot_of(light));
        atomic_store_explicit(&s_batch.state[light], DONE, memory_order_release);
    }
}

static void begin(uint32_t count)
{
    const uint32_t records = mm3_light_queue_slots(s_batch.arguments[0]);
    uint32_t i;
    s_batch.count = count;
    for (i = 0; i != count; ++i) {
        s_batch.records[i] = MEM32(records + i * 4u);
        atomic_store_explicit(&s_batch.state[i], FREE, memory_order_relaxed);
    }
    s_batch.control = g_fp_control_word;
    s_batch.mxcsr = g_mxcsr;
    atomic_store_explicit(&s_batch.next, 1u, memory_order_relaxed);    /* the first is the caller's */
    s_batch.running = 1;
    mm3_jobs_begin(work, NULL);
}

static void stop(void)
{
    if (!s_batch.running) return;
    mm3_jobs_end();
    s_batch.running = 0;
    if (++s_total.frames == 3600u) {
        fprintf(stderr, "[MM3_LIGHT_JOBS] %u frames: %.0f lights a frame, %.0f%% built by workers, %.1f waited for or built twice%s\n",
                s_total.frames, (double)s_total.lights / s_total.frames, 100.0 * (double)s_total.helped / (double)s_total.lights,
                (double)s_total.waited / s_total.frames, s_total.wrong ? "; SOME DIFFERED" : "");
        memset(&s_total, 0, sizeof s_total);
    }
}

static int available(void)
{
    if (s_mode < 0) {
        const char *setting = getenv("MM3_LIGHT_JOBS");
        s_mode = setting && !strcmp(setting, "0") ? 0 : setting && !strcmp(setting, "check") ? 2 : 1;
        if (s_mode && !mm3_jobs_workers()) s_mode = 0;
        if (s_mode && !(s_batch.slots = xbox_HeapAlloc(LIGHTS * SLOT, 64u))) s_mode = 0;
    }
    return s_mode;
}

/* What the light's builder gave, against the same light built in place. */
static void check(uint32_t light, uint32_t vertices)
{
    static const char *const names[] = { "count", "outline", "bounds" };
    float bounds[5];
    uint32_t i, wrong = 0;
    for (i = 0; i != 5u; ++i) bounds[i] = MEMF(s_batch.arguments[2u + i]);
    if (vertices != g_eax) wrong = 1;
    else if (vertices && memcmp((void *)XBOX_PTR(slot_of(light)), (void *)XBOX_PTR(s_batch.arguments[1]), vertices * 64u)) wrong = 2;
    else if (vertices && memcmp(bounds, (void *)XBOX_PTR(slot_of(light) + OUTLINE), sizeof bounds)) wrong = 3;
    if (wrong && ++s_total.wrong <= 20u)
        fprintf(stderr, "[MM3_LIGHT_JOBS] light %u: %s differs (%u vertices, %u in place)\n", light, names[wrong - 1u], vertices, g_eax);
}

int mm3_light_jobs_build(void)
{
    const uint32_t record = g_eax, arguments = g_esp;
    uint32_t light, i, vertices, slot;
    uint8_t state = FREE;
    unsigned round = 0;
    if (!available() || MEM32(arguments) != RETURN_ADDRESS) return 0;
    light = MEM32(g_ebp + 0x64u);
    if (!light) {
        uint32_t count = MEM32(MEM32(arguments + 4u) + 0x5810u);
        stop();
        if (count < FEWEST || count > LIGHTS) return 0;
        memcpy(s_batch.arguments, (void *)XBOX_PTR(arguments + 4u), sizeof s_batch.arguments);
        begin(count);
    }
    if (!s_batch.running) return 0;
    if (light >= s_batch.count || s_batch.records[light] != record ||
        memcmp(s_batch.arguments, (void *)XBOX_PTR(arguments + 4u), sizeof s_batch.arguments)) { stop(); return 0; }
    ++s_total.lights;
    if (atomic_compare_exchange_strong_explicit(&s_batch.state[light], &state, TAKEN, memory_order_acquire, memory_order_acquire)) {
        /* Nobody's yet: in place, and the workers carry on ahead of here. */
        uint32_t next = atomic_load_explicit(&s_batch.next, memory_order_relaxed);
        while (next <= light && !atomic_compare_exchange_weak_explicit(&s_batch.next, &next, light + 1u, memory_order_relaxed, memory_order_relaxed)) { }
        sub_00013068_original();
    } else {
        /* A worker's. If it is not finished soon, the worker is on one of the slow cores. */
        while (state != DONE && round < (s_mode == 2 ? 1u << 20 : 128u)) {
            mm3_jobs_pause(round++);
            state = atomic_load_explicit(&s_batch.state[light], memory_order_acquire);
        }
        s_total.waited += round != 0;
        s_total.helped += state == DONE;
        vertices = s_batch.vertices[light];
        slot = slot_of(light);
        if (state != DONE) {
            sub_00013068_original();
        } else if (s_mode == 2) {
            sub_00013068_original();
            check(light, vertices);
        } else {
            if (vertices) {
                memcpy((void *)XBOX_PTR(s_batch.arguments[1]), (void *)XBOX_PTR(slot), (vertices < 16u ? vertices : 16u) * 64u);
                for (i = 0; i != 5u; ++i) MEM32(s_batch.arguments[2u + i]) = MEM32(slot + OUTLINE + i * 4u);
            }
            g_eax = vertices;
            g_esp = arguments + 4u + ARGUMENTS * 4u;
        }
    }
    if (light + 1u == s_batch.count) stop();
    return 1;
}
