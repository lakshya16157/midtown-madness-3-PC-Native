/* Graphics/clock boundaries are mocked; production control flow is extracted
 * by mm3_present_pacing_contract.py rather than copied into this test. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int UINT;
typedef uint32_t DWORD;
typedef int32_t HRESULT;
typedef struct LARGE_INTEGER { int64_t QuadPart; } LARGE_INTEGER;
typedef int ID3D11Texture2D, ID3D11RenderTargetView, ID3D11Resource;
typedef struct Surface { UINT iw, ih; uint32_t gen; int cpu_present_pending; } Surface;
typedef struct PresentConsts { int unused; } PresentConsts;
typedef struct XboxOverlay { int unused; } XboxOverlay;
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define FAILED(hr) ((HRESULT)(hr) < 0)
#define S_OK ((HRESULT)0)
#define DXGI_STATUS_OCCLUDED ((HRESULT)0x087A0001)
#define DXGI_FORMAT_B8G8R8A8_UNORM 0
#define D3D11_BIND_RENDER_TARGET 0
#define RECOMP_PROFILE_BEGIN(name) ((void)0)
#define RECOMP_PROFILE_END() ((void)0)
#define RECOMP_PROFILE_FRAME() ((void)0)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s (events=%s)\n", __LINE__, #x, events); exit(1); } } while (0)

enum { PROF_PACE, PROF_WRITEBACK, PROF_PRESENT };
static int s_prof_on, s_init_state, s_frame_bg_tex, s_frame_tag_window, s_wb_pending;
/* Frame-local scene state read/reset by the actual flip implementation. */
static int s_depth_hazed;
static unsigned s_frame_scene_draws;
static int64_t s_prof[3];
static Surface *s_shown;
static DWORD s_last_present, s_last_flip;
static float s_loading_phase, displayed_loading_phase;
static int s_loading_enabled;
static unsigned s_frame;
static FILE *s_frame_csv_file;
static LARGE_INTEGER s_frame_csv_freq = {1000};
static int64_t s_frame_csv_present, s_frame_csv_present_prev;
static int64_t s_frame_csv_present_interval;
static ID3D11Texture2D *s_cap_tex;
static ID3D11RenderTargetView *s_cap_rtv;
static UINT s_cap_w, s_cap_h, s_swap_w = 640, s_swap_h = 480;
static int s_swap, s_dev, IID_ID3D11Texture2D;

static Surface surface = {640, 480, 0, 0};
static int native_texture, native_view;
static char events[64];
static size_t event_count;
static unsigned pace_calls, present_calls, csv_calls, scans, texture_releases, view_releases;
static unsigned cpu_syncs, cpu_uploads;
static int cpu_write;
static int64_t clock_ticks, csv_ticks;
static DWORD test_now;
static int init_ok, surface_ok, scan_ok, swap_ok, buffer_ok, view_ok, overlay_ok;
static int cpu_scanout, capture_surface, after_policy;
static int spinner_disabled;
static HRESULT present_result;

static void event(char value)
{
    CHECK(event_count + 1 < sizeof(events));
    events[event_count++] = value;
    events[event_count] = 0;
}

static char *test_getenv(const char *name)
{
    if (strcmp(name, "RECOMP_PACE_AFTER_PRESENT") == 0) return after_policy ? "1" : "0";
    if (strcmp(name, "RECOMP_CAPTURE_SURFACE") == 0) return capture_surface ? "1" : NULL;
    if (strcmp(name, "RECOMP_VSYNC") == 0) return "0";
    if (strcmp(name, "RECOMP_LOADING_SPINNER") == 0) return spinner_disabled ? "0" : NULL;
    return NULL;
}

static int64_t qpc(void) { return clock_ticks; }
/* Live options and map placement are independent boundaries; the renderer
 * display fixture checks option publication and runtime rate changes. */
static uint32_t present_options(void) { return 60; }
static void reset_map_placement(void) {}
static void hud_frame_complete(void) {}
static void world_tris_frame_end(void) {}
static int64_t hitch_trace_begin(void) { return 0; }
static void hitch_trace_report(const char *phase, int64_t begin)
{ (void)phase; CHECK(begin == 0); }
static DWORD GetTickCount(void) { return test_now; }
static void present_state_reset(void) {}
/* Whether the display takes a picture is the renderer's own test (nv2a_present_busy_display); here it does. */
static int64_t s_present_api_ticks;
static int display_has_room(int sync, int title_flip) { (void)title_flip; CHECK(sync == 0); return 1; }
static void pace_vblank(void) { event('W'); pace_calls++; clock_ticks += 7; }
static int nv2a_d3d_init(void) { return init_ok; }
static uint32_t phys(uint32_t address) { return address; }
static Surface *surface_find(uint32_t address) { (void)address; return surface_ok ? &surface : NULL; }
static Surface *scan_surface(uint32_t address, uint32_t pitch)
{ (void)address; (void)pitch; scans++; return scan_ok ? &surface : NULL; }
static void surface_sync(Surface *image, int force)
{
    CHECK(image == &surface && force == 1);
    cpu_syncs++;
    if (cpu_write) { image->gen++; cpu_uploads++; cpu_write = 0; }
}
static void writeback_surfaces(void) { event('B'); clock_ticks += 2; }
static int ensure_swapchain(void) { return swap_ok; }
static void prepare_overlay(PresentConsts *pc) { (void)pc; }
static ID3D11Texture2D *make_texture(UINT w, UINT h, int a, int b, int format, int flags, int misc)
{ (void)w; (void)h; (void)a; (void)b; (void)format; (void)flags; (void)misc; return &native_texture; }
static HRESULT ID3D11Device_CreateRenderTargetView(int device, ID3D11Resource *texture, void *description,
                                                  ID3D11RenderTargetView **view)
{
    (void)device; (void)texture; (void)description;
    *view = view_ok ? &native_view : NULL;
    return view_ok ? 0 : -1;
}
static HRESULT IDXGISwapChain1_GetBuffer(int swap, int index, const int *iid, void **buffer)
{ (void)swap; (void)index; (void)iid; *buffer = &native_texture; return buffer_ok ? 0 : -1; }
static HRESULT IDXGISwapChain1_Present(int swap, UINT vsync, int flags)
{ (void)swap; CHECK(vsync == 0 && flags == 0); event('P'); present_calls++; clock_ticks += 3; return present_result; }
static void ID3D11RenderTargetView_Release(ID3D11RenderTargetView *view)
{ CHECK(view != NULL); view_releases++; }
static void ID3D11Texture2D_Release(ID3D11Texture2D *texture)
{ CHECK(texture != NULL); texture_releases++; }
static void composite(ID3D11RenderTargetView *view, UINT w, UINT h, Surface *image, PresentConsts *pc, int window)
{ CHECK(view != NULL); (void)w; (void)h; (void)image; (void)pc; displayed_loading_phase = window ? s_loading_phase : 0; event('C'); clock_ticks += 4; }
static void capture_backbuffer(ID3D11Texture2D *texture) { (void)texture; event('K'); clock_ticks++; }
static void frame_csv_init(void) {}
static void contract_frame_csv_present(int64_t timestamp, HRESULT result);
static void contract_frame_csv(int64_t ticks);
static void frame_csv_present(int64_t timestamp, HRESULT result)
{
    CHECK(timestamp == clock_ticks && result == present_result);
    event('R');
    contract_frame_csv_present(timestamp, result);
}
static void frame_csv(int64_t ticks)
{ event('F'); csv_calls++; csv_ticks = ticks; contract_frame_csv(ticks); }
static void prof_report(void) {}
static void display_config(int immediate) { CHECK(immediate == 0); }
static void rdoc_poll(void) {}
static int xbox_FramebufferScanSource(uint32_t *address, uint32_t *pitch)
{ *address = 0x10000; *pitch = 2560; return cpu_scanout; }
static int xbox_FramebufferOverlay(XboxOverlay *overlay) { (void)overlay; return overlay_ok; }
/* Boundaries added after this contract was written: slow-frame accounting
 * (off), the hitch clock, the cached swap-chain back buffer (acquired as the
 * renderer does) and the black-frame sampler, which runs once per guest flip
 * that reaches the window. */
enum { SF_PACE_WAIT, SF_PRESENT_API };
static LARGE_INTEGER s_hitch_freq = {1000};
static int slow_frame_enabled(void) { return 0; }
static int64_t slow_frame_begin(void) { return 0; }
static void slow_frame_add_ticks(unsigned stage, int64_t ticks) { (void)stage; (void)ticks; }
static void slow_frame_end(unsigned stage, int64_t begin) { (void)stage; (void)begin; }
static void slow_frame_boundary(int64_t now, unsigned csv_line) { (void)now; (void)csv_line; }
static ID3D11Texture2D *s_swap_buffer;
static ID3D11RenderTargetView *s_swap_rtv;
static int ensure_swap_backbuffer(void)
{
    void *buffer = NULL;
    ID3D11RenderTargetView *view = NULL;
    if (FAILED(IDXGISwapChain1_GetBuffer(s_swap, 0, &IID_ID3D11Texture2D, &buffer)) || !buffer) return 0;
    if (FAILED(ID3D11Device_CreateRenderTargetView(s_dev, (ID3D11Resource *)buffer, NULL, &view)) || !view) {
        if (view) ID3D11RenderTargetView_Release(view);
        ID3D11Texture2D_Release((ID3D11Texture2D *)buffer);
        return 0;
    }
    s_swap_buffer = (ID3D11Texture2D *)buffer;
    s_swap_rtv = view;
    return 1;
}
static unsigned black_samples;
static void black_frame_sample(Surface *image, const PresentConsts *pc)
{ CHECK(image == &surface && pc != NULL); black_samples++; }
/* The CPU's picture after the last GPU flip gets black widescreen sides. */
static unsigned black_sides;
static void surface_black_sides(Surface *image)
{ CHECK(image == &surface); black_sides++; }
/* The screen-side statistics, read after each present that succeeded, with
 * the pacing wait when it came before that present. */
static unsigned display_reports, display_guest_reports;
static int64_t display_pace;
static void display_after_present(int guest_flip, int64_t pace_ticks)
{
    CHECK(present_result == S_OK);
    display_reports++;
    if (guest_flip) display_guest_reports++;
    display_pace = pace_ticks;
}
/* A flip the title held back: the detector's activity is dropped and the
 * screen-side statistics are told the next present follows a planned repeat. */
static int s_hold_next, s_held_last;
static unsigned s_held_flips, held_marks;
typedef struct { unsigned draws; } BfFrameActivity;
static BfFrameActivity s_bf_frame;
static void dstats_held(void) { event('H'); held_marks++; }

/* The title-requested repeat/interpolated frames and the overlay hooks are not under test:
 * no request is ever raised and no overlay hook is installed. */
static volatile long s_repeat, s_interp_req, s_interp_need;
static volatile float s_interp_t;
static long s_interp_seen;
static struct { int (*idle_present)(uint32_t, int, int); int (*hold_aspect)(void); void (*frame)(void); } s_overlay;
static void request_complete(volatile long *flag) { *flag = 0; }
static int present_kept(void) { return 0; }
long nv2a_pb_frames_done(void) { return 0; }
int nv2a_pb_replay(float t) { (void)t; return 0; }
void nv2a_pb_interp_enable(int on) { (void)on; }
static int s_ctx;
static void keep_image(ID3D11Texture2D *bb) { (void)bb; }
static void xbox_FramebufferRenderHostOverlay(int dev, int ctx, ID3D11RenderTargetView *rtv) { (void)dev; (void)ctx; (void)rtv; }
static void unbind_targets(void) {}
static void screenshot_serve(ID3D11Texture2D *bb) { (void)bb; }
static UINT present_flags(void) { return 0; }
static void spike_check(int64_t interval, int64_t pace) { (void)interval; (void)pace; }
#define getenv test_getenv
#include "production_pacing.inc"
#undef getenv

static void reset(void)
{
    memset(events, 0, sizeof(events)); event_count = 0;
    memset(s_prof, 0, sizeof(s_prof)); s_prof_on = 1;
    pace_calls = present_calls = csv_calls = scans = s_frame = 0;
    texture_releases = view_releases = black_samples = black_sides = 0;
    s_frame_scene_draws = 7;
    display_reports = display_guest_reports = 0; display_pace = -2;
    cpu_syncs = cpu_uploads = 0; cpu_write = s_wb_pending = 0;
    surface.gen = 1; surface.cpu_present_pending = 0;
    clock_ticks = 1000; csv_ticks = -1; test_now = 10000;
    init_ok = surface_ok = scan_ok = swap_ok = buffer_ok = view_ok = overlay_ok = 1;
    cpu_scanout = capture_surface = 0; present_result = 0;
    s_init_state = 1; s_last_present = s_last_flip = 0;
    s_loading_phase = displayed_loading_phase = 0;
    s_loading_enabled = -1; spinner_disabled = 0;
    s_depth_hazed = 1;
    s_shown = &surface;
    if (s_frame_csv_file) fclose(s_frame_csv_file);
    s_frame_csv_file = tmpfile(); CHECK(s_frame_csv_file != NULL);
    s_frame_csv_present = s_frame_csv_present_prev = s_frame_csv_present_interval = 0;
    s_cap_tex = NULL; s_cap_rtv = NULL; s_cap_w = s_cap_h = 0;
    s_hold_next = s_held_last = 0; held_marks = 0; s_bf_frame.draws = 0;
}

static void successful_flip(const char *expected)
{
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(strcmp(events, expected) == 0);
    CHECK(pace_calls == 1 && present_calls == 1 && csv_calls == 1 && csv_ticks == 7);
    CHECK(s_prof[PROF_PACE] == 7 && s_prof[PROF_WRITEBACK] == 2);
    CHECK(s_frame == 1 && s_frame_tag_window == 1 && s_frame_bg_tex == 0);
    CHECK(s_depth_hazed == 0 && s_frame_scene_draws == 0 && black_sides == 0);
    CHECK(black_samples == 1);
    CHECK(display_reports == (present_result == S_OK ? 1u : 0u) && display_guest_reports == display_reports);
    CHECK(!display_reports || display_pace == (after_policy ? -1 : 7));
}

static void depth_haze_cases(void)
{
    /* A guest flip starts a new scene even when presentation resources are
     * unavailable. Failed initialization never begins that frame. */
    reset(); surface_ok = scan_ok = 0;
    nv2a_d3d_flip(0x10000, 2560); CHECK(s_depth_hazed == 0);
    reset(); swap_ok = 0;
    nv2a_d3d_flip(0x10000, 2560); CHECK(s_depth_hazed == 0);
    reset(); init_ok = 0;
    nv2a_d3d_flip(0x10000, 2560); CHECK(s_depth_hazed == 1);

    /* Host movie/CPU scanout ticks do not begin a new guest scene and must
     * retain its haze state, including when a tick advances s_frame. */
    reset(); nv2a_d3d_tick(); CHECK(s_depth_hazed == 1);
    reset(); cpu_scanout = 1;
    nv2a_d3d_tick(); CHECK(s_frame == 1 && s_depth_hazed == 1);
}

static void flip_cases(void)
{
    const char *normal = after_policy ? "BCKPRWF" : "BCKWPRF";
    reset(); successful_flip(normal); CHECK(s_prof[PROF_PRESENT] == 8);
    reset(); present_result = -1; successful_flip(normal); CHECK(s_prof[PROF_PRESENT] == 8);
    reset(); capture_surface = 1;
    successful_flip(after_policy ? "BCKCPRWF" : "BCKCWPRF");
    CHECK(s_prof[PROF_PRESENT] == 12);

    reset(); surface_ok = scan_ok = 0;
    nv2a_d3d_flip(0x10000, 0);
    CHECK(strcmp(events, "BWF") == 0 && pace_calls == 1 && present_calls == 0 && csv_ticks == 7);
    CHECK(scans == 0 && s_frame == 1);
    reset(); surface_ok = scan_ok = 0;
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(strcmp(events, "BWF") == 0 && pace_calls == 1 && scans == 1);
    reset(); swap_ok = 0;
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(strcmp(events, "BWF") == 0 && pace_calls == 1 && present_calls == 0);
    reset(); buffer_ok = 0;
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(strcmp(events, "BWF") == 0 && pace_calls == 1 && present_calls == 0);
    reset(); view_ok = 0;
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(strcmp(events, "BWF") == 0 && pace_calls == 1 && present_calls == 0 && csv_calls == 1);
    CHECK(texture_releases == 1 && view_releases == 0);
    CHECK(s_prof[PROF_PRESENT] == 0 && s_prof[PROF_PACE] == 7);

    reset(); s_prof_on = 0;
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(strcmp(events, normal) == 0 && pace_calls == 1 && csv_ticks == 7);
    CHECK(s_prof[PROF_PACE] == 0 && s_prof[PROF_PRESENT] == 0);
    reset(); nv2a_d3d_flip(0x10000, 2560); nv2a_d3d_flip(0x10000, 2560);
    CHECK(pace_calls == 2 && present_calls == 2 && csv_calls == 2 && s_frame == 2);
    CHECK(s_prof[PROF_PACE] == 14 && s_prof[PROF_PRESENT] == 16);
    reset(); init_ok = 0;
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(!events[0] && !pace_calls && !present_calls && !s_frame);
}

static void hold_cases(void)
{
    /* A held flip paces and finishes like any other but is not presented. */
    reset(); s_bf_frame.draws = 9;
    nv2a_d3d_hold_frame(); nv2a_d3d_flip(0x10000, 2560);
    CHECK(strcmp(events, "BHWF") == 0 && pace_calls == 1 && present_calls == 0 && csv_calls == 1);
    CHECK(held_marks == 1 && !black_samples && !display_reports && s_bf_frame.draws == 0);
    CHECK(s_frame == 1 && s_shown == &surface && s_prof[PROF_PACE] == 7 && s_frame_scene_draws == 0);
    /* The flip after a held one is shown even when asked to hold again... */
    nv2a_d3d_hold_frame(); nv2a_d3d_flip(0x10000, 2560);
    CHECK(present_calls == 1 && held_marks == 1 && black_samples == 1 && pace_calls == 2);
    /* ... one request holds one flip, and holding works again after a shown one. */
    nv2a_d3d_flip(0x10000, 2560);
    CHECK(present_calls == 2 && held_marks == 1);
    nv2a_d3d_hold_frame(); nv2a_d3d_flip(0x10000, 2560);
    CHECK(present_calls == 2 && held_marks == 2 && pace_calls == 4 && s_frame == 4);
    /* Nothing to show holds nothing, and the request is used up. */
    reset(); surface_ok = scan_ok = 0;
    nv2a_d3d_hold_frame(); nv2a_d3d_flip(0x10000, 2560);
    CHECK(held_marks == 0 && !s_held_last && !s_hold_next && pace_calls == 1);
}

static void tick_cases(void)
{
    reset(); cpu_scanout = 1;
    nv2a_d3d_tick();
    CHECK(strcmp(events, "CKP") == 0 && present_calls == 1 && s_frame == 1 && scans == 1);
    CHECK(!pace_calls && !csv_calls && s_prof[PROF_PACE] == 0);
    CHECK(!black_samples);      /* movie/scanout ticks are not guest flips */
    CHECK(display_reports == 1 && !display_guest_reports && display_pace == -1);
    CHECK(!s_frame_csv_present && !s_frame_csv_present_prev);
    reset(); nv2a_d3d_tick();
    CHECK(strcmp(events, "CKP") == 0 && present_calls == 1 && !s_frame);
    CHECK(!pace_calls && !csv_calls && s_prof[PROF_PACE] == 0);
    CHECK(!s_frame_csv_present && !s_frame_csv_present_prev);
    reset(); overlay_ok = 0;
    nv2a_d3d_tick(); CHECK(!events[0] && !pace_calls && s_last_present == test_now);
    reset(); s_last_present = test_now - 15;
    nv2a_d3d_tick(); CHECK(!events[0] && !pace_calls);
    reset(); s_last_flip = test_now - 50;
    nv2a_d3d_tick(); CHECK(!events[0] && !pace_calls);
    reset(); init_ok = 0; s_init_state = 0;
    nv2a_d3d_tick(); CHECK(!events[0] && !pace_calls);
}

static void idle_cpu_cases(void)
{
    int failure;
    reset(); overlay_ok = 0; cpu_write = 1;
    nv2a_d3d_tick();
    CHECK(cpu_syncs == 1 && cpu_uploads == 1 && present_calls == 1);
    CHECK(!surface.cpu_present_pending && strcmp(events, "CKP") == 0);
    CHECK(!s_frame && !pace_calls && !csv_calls && !scans);
    CHECK(!s_frame_csv_present && !s_frame_csv_present_prev);
    CHECK(s_prof[PROF_PACE] == 0);

    /* Same submission epoch, same surface: a later CPU animation frame is
     * checked again; an unchanged frame produces neither upload nor Present. */
    test_now += 16; nv2a_d3d_tick();
    CHECK(cpu_syncs == 2 && cpu_uploads == 1 && present_calls == 1);
    cpu_write = 1; test_now += 16; nv2a_d3d_tick();
    CHECK(cpu_syncs == 3 && cpu_uploads == 2 && present_calls == 2);
    CHECK(!surface.cpu_present_pending && !pace_calls && !csv_calls && !s_frame);

    /* Uploading the guest bytes must wait until queued GPU writeback has
     * finished using the old shadow to protect those very CPU writes. */
    reset(); overlay_ok = 0; cpu_write = s_wb_pending = 1;
    nv2a_d3d_tick();
    CHECK(!cpu_syncs && !cpu_uploads && !present_calls && cpu_write);
    s_wb_pending = 0; test_now += 16; nv2a_d3d_tick();
    CHECK(cpu_syncs == 1 && cpu_uploads == 1 && present_calls == 1);
    CHECK(!surface.cpu_present_pending && !pace_calls && !csv_calls);

    reset(); overlay_ok = 0; cpu_write = 1; s_last_flip = test_now - 50;
    nv2a_d3d_tick(); CHECK(!cpu_syncs && !cpu_uploads && !present_calls && cpu_write && !black_sides);
    test_now++; nv2a_d3d_tick();
    CHECK(cpu_syncs == 1 && cpu_uploads == 1 && present_calls == 1 && black_sides == 1);
    reset(); overlay_ok = 0; cpu_write = 1; s_last_present = test_now - 15;
    nv2a_d3d_tick(); CHECK(!cpu_syncs && !cpu_uploads && !present_calls && cpu_write);

    /* An upload is not proof that the image reached the window. Retry missing
     * swap-chain/resources, failed Present and occlusion without another write. */
    for (failure = 0; failure < 5; failure++) {
        unsigned failed_attempts;
        reset(); overlay_ok = 0; cpu_write = 1;
        if (failure == 0) swap_ok = 0;
        if (failure == 1) buffer_ok = 0;
        if (failure == 2) view_ok = 0;
        if (failure == 3) present_result = -1;
        if (failure == 4) present_result = DXGI_STATUS_OCCLUDED;
        nv2a_d3d_tick();
        CHECK(cpu_syncs == 1 && cpu_uploads == 1 && surface.cpu_present_pending);
        failed_attempts = present_calls;
        CHECK(failed_attempts == (failure >= 3 ? 1u : 0u));
        swap_ok = buffer_ok = view_ok = 1; present_result = S_OK;
        test_now += 16; nv2a_d3d_tick();
        CHECK(cpu_syncs == 2 && cpu_uploads == 1);
        CHECK(present_calls == failed_attempts + 1 && !surface.cpu_present_pending);
        test_now += 16; nv2a_d3d_tick();
        CHECK(cpu_uploads == 1 && present_calls == failed_attempts + 1 && black_sides == 1);
        CHECK(!pace_calls && !csv_calls && !s_frame && !scans);
        CHECK(!s_frame_csv_present && !s_frame_csv_present_prev);
        CHECK(s_prof[PROF_PACE] == 0);
    }
}

static void csv_cases(void)
{
    int failure;
    for (failure = 0; failure < 4; failure++) {
        int64_t previous_guest;
        char row[256], last[256] = {0};
        reset();
        nv2a_d3d_flip(0x10000, 2560);
        previous_guest = s_frame_csv_present_prev;
        CHECK(previous_guest > 0 && !s_frame_csv_present);

        /* A successful unpaced movie/scanout must neither become the pending
         * guest timestamp nor replace the preceding successful guest flip. */
        clock_ticks += 100; test_now += 100; cpu_scanout = 1;
        nv2a_d3d_tick();
        CHECK(present_calls == 2 && csv_calls == 1 && pace_calls == 1);
        CHECK(!s_frame_csv_present && s_frame_csv_present_prev == previous_guest);

        if (failure == 0) surface_ok = scan_ok = 0;
        if (failure == 1) buffer_ok = 0;
        if (failure == 2) view_ok = 0;
        if (failure == 3) present_result = -1;
        nv2a_d3d_flip(0x10000, 2560);
        CHECK(csv_calls == 2 && pace_calls == 2 && !s_frame_csv_present);
        CHECK(s_frame_csv_present_prev == previous_guest);
        rewind(s_frame_csv_file);
        while (fgets(row, sizeof(row), s_frame_csv_file)) strcpy(last, row);
        CHECK(strlen(last) >= 3 && strcmp(last + strlen(last) - 3, ",,\n") == 0);

        /* Recovery computes its interval from the last successful guest
         * submission, skipping both the movie tick and failed guest flip. */
        surface_ok = scan_ok = buffer_ok = view_ok = 1; present_result = 0;
        CHECK(fseek(s_frame_csv_file, 0, SEEK_END) == 0);
        nv2a_d3d_flip(0x10000, 2560);
        CHECK(s_frame_csv_present_prev > previous_guest && !s_frame_csv_present);
        CHECK(s_frame_csv_present_interval == s_frame_csv_present_prev - previous_guest);
    }
}

static void loading_cases(void)
{
    reset(); overlay_ok = 0; s_last_flip = test_now - 700;
    nv2a_d3d_tick(); CHECK(!present_calls && !displayed_loading_phase);
    test_now += 33; nv2a_d3d_tick();
    CHECK(present_calls == 1 && displayed_loading_phase > 0 && !s_loading_phase);
    CHECK(!pace_calls && !csv_calls && !s_frame);
    /* Frequent ticks retain the deadline instead of starving the 33ms arc. */
    test_now += 16; nv2a_d3d_tick(); CHECK(present_calls == 1);
    test_now += 16; nv2a_d3d_tick(); CHECK(present_calls == 1);
    test_now += 1; nv2a_d3d_tick(); CHECK(present_calls == 2);
    CHECK(!pace_calls && !csv_calls);
    reset(); overlay_ok = 0; spinner_disabled = 1; s_last_flip = test_now - 1000;
    nv2a_d3d_tick(); CHECK(!present_calls && !s_loading_phase);
    reset(); overlay_ok = 0; nv2a_d3d_tick(); CHECK(!present_calls);
    reset(); s_last_flip = test_now - 1000; nv2a_d3d_tick();
    CHECK(present_calls == 1 && !displayed_loading_phase); /* movie */
    reset(); overlay_ok = 0; s_last_flip = test_now - 1000; cpu_scanout = 1;
    nv2a_d3d_tick(); CHECK(present_calls == 1 && displayed_loading_phase > 0 && !s_loading_phase);
    reset(); overlay_ok = 0; s_last_flip = test_now - 1000; s_loading_phase = 1;
    nv2a_d3d_flip(0x10000, 2560); CHECK(!displayed_loading_phase);
    /* Failed/occluded arc blits stay unpaced and retain CPU retry state. */
    reset(); overlay_ok = 0; s_last_flip = test_now - 1000;
    present_result = DXGI_STATUS_OCCLUDED; cpu_write = 1; nv2a_d3d_tick();
    CHECK(surface.cpu_present_pending && !s_loading_phase && !pace_calls && !csv_calls);
    test_now += 33; present_result = S_OK; nv2a_d3d_tick();
    CHECK(!surface.cpu_present_pending && !pace_calls && !csv_calls);
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    after_policy = strcmp(argv[1], "after") == 0;
    flip_cases(); hold_cases(); tick_cases(); idle_cpu_cases(); csv_cases(); depth_haze_cases(); loading_cases();
    fclose(s_frame_csv_file);
    printf("PASS: %s-present pacing; successful/failed/captured/held flips, missing resources/RTV failure, once-per-flip fallback, unpaced movie/idle CPU ticks, writeback ordering, failed/occluded display retries, guest-only CSV state, profiler accounting and guest-frame haze reset\n",
           after_policy ? "after" : "before");
    return 0;
}
