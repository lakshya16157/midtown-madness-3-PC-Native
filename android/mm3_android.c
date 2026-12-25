/* The Android app's way into the game: GameActivity sets the environment, SDL
 * calls mm3_android_main on its own thread, and the touch controls arrive here. */
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv);
void xbox_InputSetTouchPad(int buttons, int lt, int rt, int lx, int ly, int rx, int ry);
int xbox_InputAppState(void);

void xbox_GuestAttach(void);
int xbox_GuestPinnedThreads(int *out, int max);

/* Tells Android how long each frame's work took against its deadline (ADPF, Android 13),
 * so the processor's clocks follow the game instead of guessing from the load. */
void mm3_android_frame(int64_t waited_ns, int fps)
{
    static void *(*manager)(void), *(*create)(void *, const int32_t *, size_t, int64_t);
    static int (*report)(void *, int64_t), (*retarget)(void *, int64_t);
    static void (*close_session)(void *);
    static void *session;
    static int state, known;
    static int64_t last;
    struct timespec ts;
    int64_t now, work, target = 1000000000ll / (fps > 0 ? fps : 60);
    static int frame, calm;
    /* The part of a frame's time the work may take. Told "all of it", Android slowed the cores until the
     * usual frame just fitted: a phone's fast cores ran at 1.25 of 2.8 GHz while a full street's frame, twice
     * the work, came 10 ms late. (Time spent waiting for the GPU is not work: the caller takes it off.) A late frame asks for more room at once, calm seconds give it back. */
    static double room = 0.70, told;
    double ask;
    if (state < 0) return;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = ts.tv_sec * 1000000000ll + ts.tv_nsec;
    work = now - last - waited_ns;
    last = now;
    if (!state) {
        void *lib = dlopen("libandroid.so", RTLD_NOW);
        state = 1;
        if (lib) {
            *(void **)&manager = dlsym(lib, "APerformanceHint_getManager");
            *(void **)&create = dlsym(lib, "APerformanceHint_createSession");
            *(void **)&report = dlsym(lib, "APerformanceHint_reportActualWorkDuration");
            *(void **)&close_session = dlsym(lib, "APerformanceHint_closeSession");
            *(void **)&retarget = dlsym(lib, "APerformanceHint_updateTargetWorkDuration");
        }
        if (!manager || !create || !report || !close_session || !manager()) state = -1;
        return;
    }
    if (++frame % 120 == 1) {       /* the title starts threads as it goes */
        int32_t ids[33];
        int n = xbox_GuestPinnedThreads(ids, 32);
        if (n != known) {
            known = n;
            ids[n++] = gettid();    /* the renderer: this thread */
            if (session) close_session(session);
            session = create(manager(), ids, (size_t)n, (int64_t)((double)target * room));
            told = room;
            fprintf(stderr, "[MM3_ANDROID] performance hints: %s, %d threads, %.1f ms\n",
                    session ? "on" : "refused", n, target / 1e6);
            if (!session) state = -1;
        }
    }
    if (!session || work <= 0 || work >= 1000000000ll) return;
    if (work > target + target / 10) {              /* a loading screen's second is no reason */
        if (work < target * 6) room = room * 0.92 < 0.48 ? 0.48 : room * 0.92;
        calm = 0;
    } else if (++calm >= (fps > 0 ? fps : 60)) {
        room = room + 0.03 > 0.80 ? 0.80 : room + 0.03;
        calm = 0;
    }
    ask = room;
    if (retarget && (ask < told - 0.015 || ask > told + 0.015) && !retarget(session, (int64_t)((double)target * ask))) told = ask;
    report(session, work);
    if (frame % 1200 == 0) fprintf(stderr, "[MM3_ANDROID] frame work asked for: %.0f %% of the frame\n", room * 100);
}

/* stderr is a 64 KB buffered file (main.c). Android ends a background app with
 * no warning, so the log is written out every second. */
static void *log_flusher(void *unused)
{
    (void)unused;
    for (;;) {
        sleep(1);
        fflush(stderr);
    }
    return NULL;
}

__attribute__((visibility("default"))) int mm3_android_main(int argc, char **argv)
{
    const char *dir = getenv("MM3_ANDROID_DIR");
    pthread_t thread;
    int result;
    xbox_GuestAttach();
    if (!dir || chdir(dir)) return 1;
    result = !pthread_create(&thread, NULL, log_flusher, NULL);
    if (result) pthread_detach(thread);
    result = main(argc, argv);
    fflush(NULL);
    /* Guest threads may still run: no destructors, as in mm3_close_game. */
    _exit(result);
}

JNIEXPORT void JNICALL Java_org_mm3native_game_GameActivity_nativePad(
    JNIEnv *env, jclass cls, jint buttons, jint lt, jint rt, jint lx, jint ly, jint rx, jint ry)
{
    (void)env; (void)cls;
    xbox_InputSetTouchPad(buttons, lt, rt, lx, ly, rx, ry);
}

JNIEXPORT void JNICALL Java_org_mm3native_game_GameActivity_nativeRefresh(JNIEnv *env, jclass cls, jlong ns, jfloat rate)
{
    extern void nv2a_d3d_refresh_time(int64_t, double) __attribute__((weak));
    (void)env; (void)cls;
    if (nv2a_d3d_refresh_time) nv2a_d3d_refresh_time(ns, rate);
}

JNIEXPORT jint JNICALL Java_org_mm3native_game_GameActivity_nativeState(JNIEnv *env, jclass cls)
{
    extern int nv2a_d3d_preload_percent(void) __attribute__((weak));
    extern void nv2a_d3d_stuck_check(void) __attribute__((weak));
    (void)env; (void)cls;
    if (nv2a_d3d_stuck_check) nv2a_d3d_stuck_check();
    /* Bits 24-30: 1 + the part of the graphics prepared so far (in percent), while the start waits for it. */
    return (xbox_InputAppState() & 0xFFFFFF) | (nv2a_d3d_preload_percent ? nv2a_d3d_preload_percent() + 1 : 0) << 24;
}
