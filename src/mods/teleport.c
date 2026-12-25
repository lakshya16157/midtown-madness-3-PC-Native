#define _CRT_SECURE_NO_WARNINGS
#if defined(_WIN32)
#include <windows.h>
#include "xbox_memory_layout.h"
#else
#include "platform/xbox_winnt.h"
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "recomp_types.h"
#include "teleport.h"
#include "guest_state.h"
#include "platform/line_server.h"

#if !defined(_WIN32)
/* Bounds-checked strcpy_s is MSVC-only; the replies here are NUL-terminated. */
#define strcpy_s(dst, size, src) snprintf((dst), (size), "%s", (src))
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#endif

/* PAL XBE: player update 2203E5; primary player manager 3C5CDC+54+D8.
 * Player+19C is the vehicle interface (vtable 383768), whose +8 is the car.
 * Car+3C points at simulation state; its +4 points at the rigid body.
 * Body+A4 is the native 3x4 transform; translation is Body+C8 (X/Y/Z).
 * Ground reset 21ADF3 queries collision through 21848C, then uses vehicle
 * vtable+AC (1D5F90 -> 1CDDA3) and +28 (1D65BC), caches transform, sets +218.
 * These calls belong on the game thread, never on the pipe/UI thread. */
extern void sub_002203E5_original(void);
void mm3_ai_freeze_player(uint32_t player, int after);   /* src/mm3_ai_difficulty.c */
extern void sub_0021ADF3(void);
extern void mm3_mods_player_update(void);
/* Taps on the player update and the pipe's live tuning commands (src/mm3_*.c). */
extern void mm3_police_log_tick(uint32_t player_body);
extern void mm3_stress_tick(uint32_t player, uint32_t body);
extern int mm3_stress_command(const char *command, char *reply, size_t size);
extern void mm3_vehicle_dynamics_player(uint32_t player);
extern void mm3_car_lighting_shape(const float shape[5]);
extern void mm3_car_lighting_field_mask(long mask);
extern float nv2a_d3d_set_local_light_shape(float source, float edge, float power, float white);
extern void mm3_lamp_lighting_tune(float restored, float spill, float reach);
extern void mm3_world_lighting_set_night_light(int percent);
extern void mm3_native_fog_cut_hold(long on);   /* 1 hold the first frame after a camera cut, 0 show it, -1 follow the setting */

static int enabled;
static volatile LONG keyboard_sampled, keyboard_active;
static SRWLOCK lock = SRWLOCK_INIT;
#if defined(_WIN32)
static SRWLOCK request_lock = SRWLOCK_INIT;
#define REQUEST_LOCK() AcquireSRWLockExclusive(&request_lock)
#define REQUEST_TRY_LOCK() TryAcquireSRWLockExclusive(&request_lock)
#define REQUEST_UNLOCK() ReleaseSRWLockExclusive(&request_lock)
#else
/* The compat layer has no TryAcquire for SRWLOCK; a mutex gives the same
 * blocking and non-blocking entry points. */
static pthread_mutex_t request_lock = PTHREAD_MUTEX_INITIALIZER;
#define REQUEST_LOCK() pthread_mutex_lock(&request_lock)
#define REQUEST_TRY_LOCK() (pthread_mutex_trylock(&request_lock) == 0)
#define REQUEST_UNLOCK() pthread_mutex_unlock(&request_lock)
#endif
static HANDLE finished;
static float position[3], destination[3], heading_now;   /* radians, as the pipe takes it */
/* The rigid body's up axis dotted with world up: 1 upright, 0 on its side, -1 upside down.
 * Sampled on the game thread for repeatable steering/rollover checks. */
static float body_up_y;
static float destination_heading = NAN;   /* radians; NAN keeps the car's */
static DWORD sampled;
static unsigned serial, pending, completed;
static DWORD pending_until;
static uint32_t sampled_player, sampled_car, sampled_world, requested_player, requested_car;
static uint32_t requested_world;
static int available;
static char result[128] = "not ready";
/* Every car the player update touches (AI included), for the AI-start check. */
static struct { uint32_t player, vtable; float x, z, fx, fz; DWORD tick; } cars[16];

#ifdef __ANDROID__
/* Which touch controls are on screen: the driving ones while the car is updated in the frames shown.
 * Counted in frames, not time: a hitch shows no frame and so changes nothing (a 500 ms clock put the
 * menu buttons up for a moment at each long one), and the few updates a race gets while it loads are
 * no run of frames, so the loading screen keeps its A button. */
#define DRIVE_FRAMES 10u
extern uint32_t xbox_FramebufferFlips(void);
static volatile LONG drive_flip, drive_run, drive_since;

/* A menu laid out with items to choose from (menu_mouse.c) that came up while the car drove: the race is
 * over. The car is simulated for seconds more behind the results, and the driving controls stayed. One
 * that was there before the driving began is none (whatever it is, the player drives). */
static volatile LONG menu_flip, menu_since;
void mm3_menu_items_shown(unsigned count)
{
    uint32_t now = xbox_FramebufferFlips();
    if (now - (uint32_t)menu_flip > 3u) {
        static unsigned said;
        InterlockedExchange(&menu_since, (LONG)now);
        if ((uint32_t)drive_run >= DRIVE_FRAMES && now - (uint32_t)drive_flip <= DRIVE_FRAMES && said++ < 30u)
            fprintf(stderr, "[MM3_ANDROID] a menu of %u items came up over the drive\n", count);
    }
    InterlockedExchange(&menu_flip, (LONG)now);
}

static int menu_over_drive(void)
{
    uint32_t now = xbox_FramebufferFlips();
    return menu_flip && now - (uint32_t)menu_flip <= 3u && now - (uint32_t)menu_since >= 3u &&
           (uint32_t)menu_since - (uint32_t)drive_since > DRIVE_FRAMES && (uint32_t)menu_since - (uint32_t)drive_since < 1u << 31;
}

static void drive_note(void)
{
    uint32_t now = xbox_FramebufferFlips(), last = (uint32_t)drive_flip;
    if (now == last) return;
    if (now - last > DRIVE_FRAMES) InterlockedExchange(&drive_since, (LONG)now);
    InterlockedExchange(&drive_run, now - last <= DRIVE_FRAMES ? drive_run + 1 : 1);
    InterlockedExchange(&drive_flip, (LONG)now);
}

int mm3_touch_driving(void)
{
    return InterlockedCompareExchange(&keyboard_active, 0, 0) && (uint32_t)drive_run >= DRIVE_FRAMES &&
           xbox_FramebufferFlips() - (uint32_t)drive_flip <= DRIVE_FRAMES && !menu_over_drive() &&
           MEM8(0x00429DB2u) == 0 && MEM32(0x00431610u) == 0;
}
#endif

int mm3_keyboard_driving(void)
{
    DWORD tick = (DWORD)InterlockedCompareExchange(&keyboard_sampled, 0, 0);
    if (!InterlockedCompareExchange(&keyboard_active, 0, 0) ||
        GetTickCount() - tick >= 500u) return 0;
#ifdef __ANDROID__
    if (menu_over_drive()) return 0;           /* taps choose its items at once */
#endif
    /* Pause singleton 1E25C1 returns 429DB0. Open 1E2CD5 sets +2;
     * Resume 1E2BDA clears it. Engine mode 431610 is zero while driving.
     * Check both on each input poll so menu arrows work immediately when
     * a paused car still has a recent update. */
    return MEM8(0x00429DB2u) == 0 && MEM32(0x00431610u) == 0;
}

/* Called several times a frame per player; nearly every query lands in the
 * same committed region, so the last good one is remembered (the hook runs on
 * the game thread only). */
static int mapped(uint32_t va, size_t size)
{
    return size <= UINT32_MAX && xbox_GuestMapped(va, (uint32_t)size);
}

static uint32_t primary_player(void)
{
    uint32_t manager = MEM32(0x003C5CDCu), race;
    if (!mapped(manager, 0x58)) return 0;
    race = MEM32(manager + 0x54);
    if (!mapped(race, 0xDC)) return 0;
    return MEM32(race + 0xD8);
}

/* Player 1 owns the host wheel. The native player update also runs for AI
 * and the second local player, so the steering seam checks this identity. */
int mm3_is_primary_player(uint32_t player)
{
    return player != 0 && primary_player() == player;
}

static uint32_t body_for(uint32_t player, uint32_t *car_out, uint32_t *vehicle_out)
{
    uint32_t vehicle, car, simulation, body;
    if (!mapped(player, 0x7A0)) return 0;
    vehicle = MEM32(player + 0x19C);
    if (!mapped(vehicle, 0x2C) || MEM32(vehicle) != 0x00383768u) return 0;
    car = MEM32(vehicle + 8);
    if (!mapped(car, 0x48)) return 0;
    simulation = MEM32(car + 0x3C);
    if (!mapped(simulation, 8)) return 0;
    body = MEM32(simulation + 4);
    if (!mapped(body, 0x1C4)) return 0;
    *car_out = car;
    *vehicle_out = vehicle;
    return body;
}

uint32_t mm3_debug_repair_player(void)
{
    uint32_t player = primary_player(), car, vehicle;
    /* Native repair follows car+38 to its damage state before resetting
     * components. A live transform alone does not establish that it exists. */
    if (!enabled || !body_for(player, &car, &vehicle) || !mapped(car, 0xC4) ||
        !mapped(MEM32(car + 0x38), 0x34)) return 0;
    uint32_t simulation = MEM32(car + 0x3C), wheels = MEM32(car + 0x40);
    /* 1D5FB7 -> 1CDAD3 -> 1CB424 restores all four wheel parameters and
     * the drivetrain as well as the visible damage state. */
    if (!mapped(simulation, 0xB0) || !mapped(wheels, 16) ||
        !mapped(MEM32(simulation + 0x4C), 0x14) ||
        !mapped(MEM32(simulation + 0x3C), 0x14)) return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (!mapped(MEM32(wheels + i * 4), 0xFC)) return 0;
    return player;
}

static int teleport(uint32_t player, uint32_t vehicle, uint32_t car,
                    uint32_t body, const float xyz[3])
{
    uint32_t wheels = MEM32(car + 0x40);
    if (!mapped(MEM32(player + 0x1AC), 0x1504C) || !mapped(wheels, 4) ||
        !mapped(MEM32(wheels), 0x100)) return 0;
    xbox_guest_state guest;
    uint32_t point = g_esp - 0x100u;
    float heading = isfinite(destination_heading) ? destination_heading
                                                   : atan2f(MEMF(body + 0xBC), MEMF(body + 0xC4));
    int applied;
    (void)vehicle; (void)car;
    xbox_guest_state_save(&guest);
    /* Native 21ADF3 finds ground, clears motion, aligns to the slope, applies
     * car clearance, and updates the cached transform and reset flags. */
    for (unsigned i = 0; i < 3; ++i) MEMF(point + i * 4) = xyz[i];
    g_esp = point - 16;
    g_esp -= 4; MEMF(g_esp) = heading;
    PUSH32(g_esp, 0); /* full-world vertical ray; supplied Y is ignored */
    PUSH32(g_esp, point);
    PUSH32(g_esp, player);
    PUSH32(g_esp, 0);
    sub_0021ADF3();
    applied = (g_eax & 0xFF) != 0;
    xbox_guest_state_restore(&guest, guest.eax);
    return applied;
}

static void sample_car(uint32_t player)
{
    /* body_for without its player-vehicle vtable check: AI opponents may
     * drive through another vehicle interface with the same car layout. */
    uint32_t vehicle, car, simulation, body;
    unsigned i, slot = 16;
    if (!mapped(player, 0x7A0)) return;
    vehicle = MEM32(player + 0x19C);
    if (!mapped(vehicle, 0x2C)) return;
    car = MEM32(vehicle + 8);
    if (!mapped(car, 0x48)) return;
    simulation = MEM32(car + 0x3C);
    if (!mapped(simulation, 8)) return;
    body = MEM32(simulation + 4);
    if (!mapped(body, 0x1C4)) return;
    AcquireSRWLockExclusive(&lock);
    for (i = 0; i < 16; ++i) {
        if (cars[i].player == player || GetTickCount() - cars[i].tick > 2000) { slot = i; break; }
    }
    if (slot < 16) {
        cars[slot].player = player;
        cars[slot].vtable = MEM32(vehicle);
        cars[slot].x = MEMF(body + 0xC8); cars[slot].z = MEMF(body + 0xD0);
        cars[slot].fx = MEMF(body + 0xBC); cars[slot].fz = MEMF(body + 0xC4);
        cars[slot].tick = GetTickCount();
    }
    ReleaseSRWLockExclusive(&lock);
}

/* The "profile <seconds> <file>" pipe command: a sampling profiler for the game thread that
 * needs no elevation. Every millisecond it suspends the thread, reads its RIP and writes one line
 * per sample ("exe <rva>" inside the executable, "<module> <offset>" elsewhere, so waits show up
 * as ntdll). Debug use only, behind MM3_DEBUG_TELEPORT: a suspended thread holding a lock stalls. */
static HANDLE s_prof_thread;
static struct { int seconds; char path[200]; } s_prof_job;
/* The first frame of the (suspended) thread's stack that lies inside the executable: the code that
 * made the call it is blocked in. 0 when the stack has no such frame within 48 levels. */
#ifdef _WIN32 /* the sampling profiler suspends the game thread through Win32 */
static unsigned long long prof_exe_caller(CONTEXT c, unsigned long long base, unsigned long long size)
{
    for (int depth = 0; depth < 48; ++depth) {
        DWORD64 image;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &image, NULL);
        PVOID handler_data;
        DWORD64 frame;
        if (!fn) return 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, fn, &c, &handler_data, &frame, NULL);
        if (!c.Rip) return 0;
        if (c.Rip >= base && c.Rip - base < size) return c.Rip - base;
    }
    return 0;
}

static DWORD WINAPI prof_run(void *arg)
{
    enum { MAXS = 200000 };
    static unsigned long long samples[MAXS], callers[MAXS];
    unsigned n = 0;
    unsigned long long base = (unsigned long long)(uintptr_t)GetModuleHandleW(NULL);
    unsigned long long size = 0x4000000ull; /* the exe image is far smaller than 64 MB */
    DWORD end = GetTickCount() + (DWORD)s_prof_job.seconds * 1000u;
    (void)arg;
    while (GetTickCount() < end && n < MAXS) {
        CONTEXT c;
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_FULL;
        if (SuspendThread(s_prof_thread) != (DWORD)-1) {
            if (GetThreadContext(s_prof_thread, &c)) {
                samples[n] = c.Rip - base;
                callers[n] = samples[n] < size ? 0 : prof_exe_caller(c, base, size);
                ++n;
            }
            ResumeThread(s_prof_thread);
        }
        Sleep(1);
    }
    {
        FILE *f = fopen(s_prof_job.path, "w");
        if (f) {
            for (unsigned i = 0; i < n; ++i) {
                unsigned long long rva = samples[i];
                if (rva < size) { fprintf(f, "exe %llx\n", rva); continue; }
                {
                    HMODULE mod = NULL;
                    wchar_t name[MAX_PATH] = L"?";
                    unsigned long long abs_rip = rva + base;
                    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                           (LPCWSTR)(uintptr_t)abs_rip, &mod)) {
                        GetModuleFileNameW(mod, name, MAX_PATH);
                        fprintf(f, "%ls %llx caller=%llx\n", wcsrchr(name, L'\\') ? wcsrchr(name, L'\\') + 1 : name,
                                abs_rip - (unsigned long long)(uintptr_t)mod, callers[i]);
                    } else fprintf(f, "unknown %llx caller=%llx\n", abs_rip, callers[i]);
                }
            }
            fclose(f);
        }
    }
    return 0;
}
#endif /* _WIN32 */

void sub_002203E5(void)
{
#ifdef _WIN32
    if (!s_prof_thread)
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_prof_thread,
                        THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, 0);
#endif
    uint32_t primary = primary_player();
    if (primary && g_ecx == primary) {
        uint32_t car, vehicle;
        uint32_t body = body_for(primary, &car, &vehicle);
        int active = body && isfinite(MEMF(body + 0xC8)) &&
            isfinite(MEMF(body + 0xCC)) && isfinite(MEMF(body + 0xD0));
        InterlockedExchange(&keyboard_sampled, (LONG)GetTickCount());
        InterlockedExchange(&keyboard_active, active);
#ifdef __ANDROID__
        drive_note();
#endif
        if (active) mm3_police_log_tick(body);
    }
    if (enabled) sample_car(g_ecx);
    if (enabled && g_ecx == primary) {
        uint32_t car = 0, vehicle = 0, player = g_ecx;
        uint32_t body = body_for(player, &car, &vehicle);
        AcquireSRWLockExclusive(&lock);
        available = body != 0;
        sampled_player = player;
        sampled_car = body ? car : 0;
        sampled_world = body ? MEM32(player + 0x1AC) : 0;
        if (body) {
            float current[3];
            for (unsigned i = 0; i < 3; ++i) current[i] = MEMF(body + 0xC8 + i * 4);
            available = isfinite(current[0]) && isfinite(current[1]) && isfinite(current[2]);
            if (available) {
                memcpy(position, current, sizeof(current));
                heading_now = atan2f(MEMF(body + 0xBC), MEMF(body + 0xC4));
                body_up_y = MEMF(body + 0xB4);
            }
        }
        sampled = GetTickCount();
        if (pending) {
            if ((LONG)(GetTickCount() - pending_until) >= 0)
                strcpy_s(result, sizeof(result), "game update timeout");
            else if (player != requested_player || car != requested_car || sampled_world != requested_world)
                strcpy_s(result, sizeof(result), "active car or world changed; teleport cancelled");
            else if (available && mapped(g_esp - 0x400, 0x400)) {
                if (teleport(player, vehicle, car, body, destination)) {
                    for (unsigned i = 0; i < 3; ++i) position[i] = MEMF(body + 0xC8 + i * 4);
                    strcpy_s(result, sizeof(result), "applied");
                } else strcpy_s(result, sizeof(result), "no usable ground at destination");
            } else strcpy_s(result, sizeof(result), "no active car");
            completed = pending;
            pending = 0;
            SetEvent(finished);
        }
        ReleaseSRWLockExclusive(&lock);
        if (body) mm3_stress_tick(player, body);
    }
    mm3_vehicle_dynamics_player(g_ecx);
    {
        uint32_t player = g_ecx;
        mm3_ai_freeze_player(player, 0);
        sub_002203E5_original();
        mm3_ai_freeze_player(player, 1);
    }
    mm3_mods_player_update();
}

static int request_teleport(const float xyz[3], float heading, char *reply, size_t size)
{
    int applied;
    REQUEST_LOCK();
    AcquireSRWLockExclusive(&lock);
    if (pending) {
        snprintf(reply, size, "{\"result\":\"another teleport is pending\"}");
        ReleaseSRWLockExclusive(&lock);
        REQUEST_UNLOCK();
        return 0;
    }
    if (available && GetTickCount() - sampled < 500) {
        unsigned request = ++serial;
        memcpy(destination, xyz, sizeof(destination));
        destination_heading = heading;
        ResetEvent(finished);
        pending = request;
        pending_until = GetTickCount() + 2000;
        requested_player = sampled_player; requested_car = sampled_car;
        requested_world = sampled_world;
        ReleaseSRWLockExclusive(&lock);
        WaitForSingleObject(finished, 2000);
        AcquireSRWLockExclusive(&lock);
        if (completed != request) {
            pending = 0; /* cancel; a timed-out request cannot run later */
            strcpy_s(result, sizeof(result), "game update timeout");
        }
    } else strcpy_s(result, sizeof(result), available ? "player update is paused or stalled" : "no active car");
    snprintf(reply, size, "{\"result\":\"%s\",\"x\":%.9g,\"y\":%.9g,\"z\":%.9g}",
             result, position[0], position[1], position[2]);
    applied = strcmp(result, "applied") == 0;
    ReleaseSRWLockExclusive(&lock);
    REQUEST_UNLOCK();
    return applied;
}

void mm3_teleport_state(Mm3TeleportState *state)
{
    AcquireSRWLockShared(&lock);
    memcpy(state->position, position, sizeof position);
    state->heading = heading_now;
    state->player = sampled_player;
    state->car = sampled_car;
    state->world = sampled_world;
    state->available = enabled && available && GetTickCount() - sampled < 300;
    state->pending = pending != 0;
    strcpy_s(state->result, sizeof state->result, result);
    ReleaseSRWLockShared(&lock);
}

int mm3_teleport_queue(float x, float z, float heading)
{
    int accepted = 0;
    if (!isfinite(x) || !isfinite(z) || (!isfinite(heading) && !isnan(heading))) return 0;
    if (!REQUEST_TRY_LOCK()) return 0;
    AcquireSRWLockExclusive(&lock);
    if (enabled && available && GetTickCount() - sampled < 300 && !pending) {
        destination[0] = x; destination[1] = 0; destination[2] = z;
        destination_heading = heading;
        pending = ++serial;
        pending_until = GetTickCount() + 500;
        requested_player = sampled_player; requested_car = sampled_car;
        requested_world = sampled_world;
        strcpy_s(result, sizeof result, "queued");
        accepted = 1;
    }
    ReleaseSRWLockExclusive(&lock);
    REQUEST_UNLOCK();
    return accepted;
}

/* The race's checkpoints (src/mm3_race_guidance.c), for "route". */
extern unsigned mm3_race_snapshot(unsigned player, float (*xz)[2], unsigned capacity,
                                  unsigned *current, unsigned *closed);

/* The live tuning commands (self-play and A/B work through the pipe); 1 when the
 * command was one of them. */
static int tuning_answer(const char *command, char *reply, size_t size)
{
    char extra;
    long value;
    float shape[5];
    if (sscanf(command, "carshape %f %f %f %f %f %c", &shape[0], &shape[1], &shape[2],
               &shape[3], &shape[4], &extra) == 5) {
        mm3_car_lighting_shape(shape);
        snprintf(reply, size, "{\"carshape\":[%g,%g,%g,%g,%g]}", shape[0], shape[1], shape[2], shape[3], shape[4]);
    } else if (sscanf(command, "carfields %li %c", &value, &extra) == 1) {
        mm3_car_lighting_field_mask(value);
        snprintf(reply, size, "{\"carfields\":%ld}", value);
    } else if (sscanf(command, "lightshape %f %f %f %f %c", &shape[0], &shape[1], &shape[2],
                      &shape[3], &extra) == 4) {
        float scale = nv2a_d3d_set_local_light_shape(shape[0], shape[1], shape[2], shape[3]);
        snprintf(reply, size, "{\"lightshape\":[%g,%g,%g,%g],\"scale\":%g}",
                 shape[0], shape[1], shape[2], shape[3], scale);
    } else if (sscanf(command, "lamptune %f %f %f %c", &shape[0], &shape[1], &shape[2], &extra) == 3) {
        mm3_lamp_lighting_tune(shape[0], shape[1], shape[2]);
        snprintf(reply, size, "{\"lamptune\":[%g,%g,%g]}", shape[0], shape[1], shape[2]);
    } else if (sscanf(command, "nightlight %li %c", &value, &extra) == 1) {
        mm3_world_lighting_set_night_light((int)value);
        snprintf(reply, size, "{\"nightlight\":%ld}", value);
    } else if (sscanf(command, "cuthold %li %c", &value, &extra) == 1) {
        mm3_native_fog_cut_hold(value);
        snprintf(reply, size, "{\"cuthold\":%ld}", value);
    } else return 0;
    return 1;
}

/* One request in, one JSON reply out. The line server (fork platform/line_server)
 * calls this for both its named pipe and its Unix socket. */
static void teleport_answer(const char *command, char *reply, size_t size)
{
    char extra;
    unsigned peek_at = 0, peek_len = 0;
    float xyz[3];
    xyz[1] = 0;
    float heading = NAN;
    int fields = sscanf(command, "teleport %f %f %f %c", &xyz[0], &xyz[2], &heading, &extra);
    if (mm3_stress_command(command, reply, size)) {
        /* Native work is queued and executed by the player hook. */
    } else if ((fields == 2 || (fields == 3 && isfinite(heading))) &&
        isfinite(xyz[0]) && isfinite(xyz[2])) {
        request_teleport(xyz, fields == 3 ? heading : NAN, reply, size);
    } else if (tuning_answer(command, reply, size)) {
        /* answered */
    } else if (strncmp(command, "profile ", 8) == 0) {
        int secs = 0, off = 0;
        if (sscanf(command + 8, "%d %n", &secs, &off) >= 1 && secs > 0 && s_prof_thread) {
            s_prof_job.seconds = secs;
            snprintf(s_prof_job.path, sizeof s_prof_job.path, "%s", command + 8 + off);
#ifdef _WIN32
            CloseHandle(CreateThread(NULL, 0, prof_run, NULL, 0, NULL));
#endif
            snprintf(reply, size, "{\"result\":\"started\"}");
        } else snprintf(reply, size, "{\"result\":\"no game thread yet\"}");
#ifdef __ANDROID__
    } else if (strncmp(command, "pad ", 4) == 0) {
        /* The on-screen controller held in a state until the next one: buttons (hex, XInput's bits), the two
         * triggers, the left stick. For timed test drives of a developer's build. */
        extern void xbox_InputSetTouchPad(int buttons, int lt, int rt, int lx, int ly, int rx, int ry);
        unsigned buttons = 0;
        int lt = 0, rt = 0, lx = 0, ly = 0;
        int got = sscanf(command + 4, "%x %d %d %d %d", &buttons, &lt, &rt, &lx, &ly);
        if (got >= 1) xbox_InputSetTouchPad((int)buttons, lt, rt, lx, ly, 0, 0);
        snprintf(reply, size, "{\"result\":\"%s\",\"driving\":%d}", got >= 1 ? "set" : "bad", mm3_touch_driving());
#endif
    } else if (strcmp(command, "cars") == 0) {
        uint32_t primary = primary_player();
        size_t n = (size_t)snprintf(reply, size, "{\"cars\":[");
        AcquireSRWLockShared(&lock);
        for (unsigned i = 0; i < 16 && n < size - 160; ++i) {
            if (!cars[i].player || GetTickCount() - cars[i].tick > 500) continue;
            n += (size_t)snprintf(reply + n, size - n,
                "%s{\"id\":%u,\"vt\":%u,\"player\":%s,\"x\":%.6g,\"z\":%.6g,\"fx\":%.6g,\"fz\":%.6g}",
                reply[n - 1] == '[' ? "" : ",", cars[i].player, cars[i].vtable,
                cars[i].player == primary ? "true" : "false",
                cars[i].x, cars[i].z, cars[i].fx, cars[i].fz);
        }
        ReleaseSRWLockShared(&lock);
        snprintf(reply + n, size - n, "]}");
    } else if (strcmp(command, "route") == 0) {
        /* The native race's ordered checkpoints as x,z (Y is automatic on a
         * teleport), the index of the one it waits for (the count when none: the
         * finish), whether the course loops, and the native event mode. */
        float xz[96][2];
        unsigned current = 0, closed = 0, n = mm3_race_snapshot(0, xz, 96, &current, &closed);
        size_t len = (size_t)snprintf(reply, size, "{\"mode\":%u,\"closed\":%s,\"count\":%u,\"current\":%u,\"points\":[",
                                      (unsigned)MEM32(0x407C1C), closed ? "true" : "false", n, current);
        for (unsigned i = 0; i < n && len + 40 < size; ++i)
            len += (size_t)snprintf(reply + len, size - len, "%s[%.1f,%.1f]", i ? "," : "", xz[i][0], xz[i][1]);
        snprintf(reply + len, size - len, "]}");
    } else if (sscanf(command, "peek %x %x", &peek_at, &peek_len) == 2) {
        /* Guest memory as hex, for working out a structure. */
        size_t n = 0;
        if (peek_len > 512) peek_len = 512;
        if (mapped(peek_at, peek_len))
            for (unsigned i = 0; i < peek_len && n + 3 < size; i++)
                n += (size_t)snprintf(reply + n, size - n, "%02X", MEM8(peek_at + i));
        reply[n] = 0;
    } else if (strcmp(command, "position") == 0) {
        AcquireSRWLockShared(&lock);
        snprintf(reply, size, "{\"available\":%s,\"x\":%.9g,\"y\":%.9g,\"z\":%.9g,\"up_y\":%.9g}",
            available && GetTickCount() - sampled < 500 ? "true" : "false",
            position[0], position[1], position[2], body_up_y);
        ReleaseSRWLockShared(&lock);
    } else strcpy_s(reply, size, "{\"error\":\"use position or teleport X Z [heading radians]; height is automatic; coordinates must be finite\"}");
}

void mm3_debug_teleport_init(void)
{
    const char *opt = getenv("MM3_DEBUG_TELEPORT");
    const char *overlay = getenv("MM3_DEBUG_OVERLAY");
    int with_overlay = overlay && *overlay && strcmp(overlay, "0") != 0;   /* as mm3_mod_on */
    if ((!opt || strcmp(opt, "1") != 0) && !with_overlay) return;
    finished = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!finished) return;
    enabled = 1;
    if (!line_server_start("MM3Teleport", teleport_answer)) { enabled = 0; CloseHandle(finished); return; }
}
