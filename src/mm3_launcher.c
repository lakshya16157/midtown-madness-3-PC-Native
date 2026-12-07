/* Windows only: the Win32 settings window and its updater. Off Windows the RmlUi launcher
 * (mm3_launcher.cpp) is the settings window, and AntRecomp/the player handles updates. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <windows.h>
#include <dxgi1_6.h>
#include <commctrl.h>
#include <shellapi.h>
#include <xinput.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")   /* joyGetPosEx: wheel button capture */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "mm3_launcher.h"
#include "mm3_launcher_config.h"
#include "mm3_display_choices.h"
#include "mm3_display_config.h"
#include "mm3_frame_limit.h"
#include "mm3_controller_detection.h"
#include "mm3_performance_profile.h"
#include "mm3_update.h"
#include "mm3_logo.h"   /* generated from the installed game when this is built */

/* The update button's outside world, replaceable by the UI contract test. */
#ifndef MM3_UPDATE_API_URL
#define MM3_UPDATE_API_URL MM3_UPDATE_API
#endif
#ifndef MM3_UPDATE_LIST_API_URL
#define MM3_UPDATE_LIST_API_URL MM3_UPDATE_LIST_API
#endif
#ifndef MM3_UPDATE_TRUSTED
#define MM3_UPDATE_TRUSTED MM3_UPDATE_TRUSTED_PREFIX
#endif
#ifndef MM3_UPDATE_ASK
#define MM3_UPDATE_ASK(window, text) \
    (MessageBoxA(window, text, "Midtown Madness 3", MB_YESNO | MB_ICONQUESTION) == IDYES)
#endif
/* The older-version menu: the index of the chosen entry, or -1. Replaceable by the UI contract test. */
#ifndef MM3_UPDATE_PICK
#define MM3_UPDATE_PICK(ui, versions, count) update_pick(ui, versions, count)
#endif
#ifndef MM3_UPDATE_OPEN
#define MM3_UPDATE_OPEN(setup, folder) update_open_setup(setup, folder)
#endif

/* Folders and logs, the game-files check and its Setup page: the same hooks for the UI contract test,
 * which must not open Explorer or a browser, or depend on a game being installed beside it. */
#ifndef MM3_LAUNCHER_MENU
#define MM3_LAUNCHER_MENU(ui) tools_choose(ui)
#endif
#ifndef MM3_LAUNCHER_OPEN
#define MM3_LAUNCHER_OPEN(path) tools_open(path)
#endif
#ifndef MM3_LAUNCHER_COPY
#define MM3_LAUNCHER_COPY(window, text) clipboard_copy(window, text)
#endif
#ifndef MM3_LAUNCHER_GAME_FILES
#define MM3_LAUNCHER_GAME_FILES(folder, count, missing) game_files_present(folder, count, missing)
#endif
#ifndef MM3_GAME_MISSING_ASK
#define MM3_GAME_MISSING_ASK(window, text)     (MessageBoxW(window, text, L"Midtown Madness 3", MB_YESNO | MB_ICONWARNING) == IDYES)
#endif
#ifndef MM3_LAUNCHER_OPEN_PAGE
#define MM3_LAUNCHER_OPEN_PAGE(url) ((INT_PTR)ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL) > 32)
#endif

#ifndef MM3_LAUNCHER_AUDIO
#define MM3_LAUNCHER_AUDIO 0
#endif
#ifndef MM3_LAUNCHER_NETWORK
#define MM3_LAUNCHER_NETWORK 0
#endif
#ifndef MM3_VERSION
#define MM3_VERSION "development build"
#endif

enum {
    ID_TABS = 100, ID_DEFAULTS, ID_STATUS, ID_KEYBOARD, ID_GROUP, ID_BINDINGS,
    ID_CAPTURE, ID_UNBIND, ID_SOURCE, ID_BIND_LABEL, ID_PAD_STATUS, ID_PAD_PORT, ID_PAD_COUNT,
    ID_RESOLUTION, ID_MODE, ID_FPS, ID_VSYNC, ID_SCALE, ID_ASPECT, ID_MSAA,
    ID_ANISO, ID_DRAW, ID_VIEW, ID_SHOW_FPS, ID_MINIMAP, ID_FOV, ID_PORT, ID_PEERS,
    ID_SCREEN, ID_ORIGINAL, ID_XBOX_GAMEPLAY, ID_DAMAGE, ID_NIGHT, ID_UPDATE, ID_OLDER,
    ID_PRESET, ID_TOOLS, ID_SKIP_LAUNCHER,
    ID_WHEEL_ENABLED, ID_WHEEL_FFB, ID_WHEEL_ROTATION, ID_WHEEL_AXES, ID_WHEEL_DEVICE,
    ID_HELP_TITLE, ID_HELP_VALUE, ID_HELP_BODY, ID_HELP_EFFECT, ID_REQUIRED,
    ID_PAD_SUMMARY, ID_PAD_HINT, ID_TAB_BAR, ID_OWN_DAMAGE, ID_AI_LEVEL, ID_CAMERA_KEY,
    ID_TITLE, ID_SUBTITLE, ID_GUIDE_HEAD1, ID_GUIDE_HEAD2, ID_PLAYER1, ID_PLAYER2, ID_GPU,
    ID_PRESET_NAME, ID_PRESET_SUMMARY, ID_ADVANCED,
    ID_OPTION = 300,
    /* The "Folders and logs" menu's items. */
    ID_TOOL_GAME = 700, ID_TOOL_LOGS, ID_TOOL_SETTINGS, ID_TOOL_COPY,
    LAUNCHER_OLDER_MAX = 16,
    LAUNCHER_WIDTH = 1215, LAUNCHER_HEIGHT = 754,
    /* Settings, Controls, Visual + audio mods, Gameplay mods. */
    LAUNCHER_PAGES = 4
};
/* Messages from the update worker thread to the window. */
enum { WM_UPDATE_DONE = WM_APP + 1, WM_UPDATE_PROGRESS };
/* One "Check for updates" step on its own thread: the check, then (if the
 * player agrees) the download. The thread touches nothing but this block and
 * posts it back; the window frees it. */
typedef struct UpdateJob {
    HWND window;
    volatile LONG cancel;
    int download, result;       /* result: what mm3_update_check/download returned */
    int list;                   /* list the older versions instead (result: how many) */
    unsigned long long reported;
    MM3Update update;
    MM3Update versions[LAUNCHER_OLDER_MAX];
    wchar_t target[2 * MAX_PATH];
    char message[512];
} UpdateJob;
/* advanced: 0 always shown on its page, 1 only with Advanced open, 2 only with it closed. */
typedef struct LauncherControl { HWND window; int page, advanced; } LauncherControl;
/* A connected display, for the Screen choice. number is the N of \\.\DISPLAYN,
 * which is usually the number Windows shows when it identifies displays. */
typedef struct LauncherScreen {
    char device[32], name[128];
    int number, width, height, hertz, primary;
} LauncherScreen;
enum { SCREEN_MAIN = 0, SCREEN_MISSING = 99, LAUNCHER_SCREENS = 16 };
typedef struct Launcher {
    HWND window, tabs;
    HFONT font, heading, section;
    HBRUSH accent, tab_idle;
    LauncherControl controls[192];
    int control_count, page, result, done, smoke, capture, capture_armed, group;
    int page_shift;                 /* pixels page content moves down to clear the tab bar */
    int advanced, adding_advanced;  /* Settings' Advanced graphics open; the group add() is filling */
    WORD previous_pad[4];
    int pad_seen[4];
    DWORD wheel_previous[16];       /* WinMM joystick buttons down at the last capture poll */
    int dualsense_count;
    ULONGLONG device_poll_time;
    float scale;
    int help_id;
    MM3LauncherConfig config;
    MM3DisplaySettings display;
    LauncherScreen screens[LAUNCHER_SCREENS];
    int screen_count;
    UpdateJob *update_job;          /* the step in flight, if any */
    int close_after_update;         /* Cancel or Close was pressed while it ran */
    MM3Update update_found;
    HBITMAP banner;                 /* the header band: logo on dark blue, gold edge */
    HBRUSH band_brush, card_brush;
    int band_height, logo_right;    /* band size in pixels; where the logo ends (0: none) */
} Launcher;

/* One palette for the whole window: the dark header, the white guide card, the
 * blue of the open tab and of the main button. */
#define COLOR_BAND RGB(14, 24, 44)
#define COLOR_BAND_TEXT RGB(214, 226, 245)
#define COLOR_GOLD RGB(242, 183, 5)
#define COLOR_ACCENT RGB(0, 103, 192)
#define COLOR_CARD RGB(255, 255, 255)
#define COLOR_CARD_EDGE RGB(206, 213, 224)
#define COLOR_INK RGB(27, 36, 48)
#define COLOR_MUTED RGB(102, 112, 133)

static const char *const drive_labels[MM3_LAUNCHER_DRIVE_KEYS] = {
    "Accelerate", "Brake / reverse", "Steer left", "Steer right", "Handbrake",
    "Manual gear up", "Manual gear down", "Change camera"
};
static const char *const key_labels[MM3_LAUNCHER_KEYS] = {
    "Xbox A", "Xbox B", "Xbox X", "Xbox Y", "White", "Black", "Left trigger", "Right trigger",
    "Start / pause", "Back", "D-pad up", "D-pad down", "D-pad left", "D-pad right",
    "Left stick click", "Right stick click", "Left stick left", "Left stick right",
    "Left stick down", "Left stick up", "Right stick left", "Right stick right",
    "Right stick down", "Right stick up"
};

/* With a wheel, player 1 drives with the Xbox Configuration C (scripts/mm3_wheel_layout_seam.cmake);
 * its bindings (sub_001F39FC) give these Xbox buttons their actions. */
static const char *const wheel_button_labels[MM3_LAUNCHER_WHEEL_BUTTONS] = {
    "Gear down (Xbox A)", "Handbrake (Xbox B)", "Gear up (Xbox X)", "Xbox Y", "Change camera (Black)",
    "White", "Pause (Start)", "Back", "Left stick click", "Right stick click"
};

/* Binding groups: 0 controller buttons, 1 and 3 keyboard Xbox buttons, 2 and 4
 * keyboard driving keys (3 and 4 are the second keyboard set), 5 wheel buttons. */
enum { GROUP_WHEEL = 5 };
static int keyboard_group(const Launcher *ui) { return ui->group != 0 && ui->group != GROUP_WHEEL; }
static int *group_keys(Launcher *ui)
{
    return ui->group == 1 ? ui->config.keys : ui->group == 2 ? ui->config.drive_keys :
           ui->group == 3 ? ui->config.keys2 : ui->config.drive_keys2;
}
static const char *group_label(const Launcher *ui, int i) { return ui->group & 1 ? key_labels[i] : drive_labels[i]; }
static void wheel_button_name(int button, char *text, size_t capacity)
{
    if (button) snprintf(text, capacity, "Wheel button %d", button);
    else snprintf(text, capacity, "None");
}

static HWND control(Launcher *ui, int id) { return GetDlgItem(ui->window, id); }
/* Two options switch off a retail HUD element. Their boxes offer hiding it,
 * so on both mods tabs a tick always means a change from the Xbox game. */
static int option_inverted(int option)
{ return option == MM3_LAUNCH_NORTH_MARKER || option == MM3_LAUNCH_RACE_ARROW; }
static const char *option_caption(int option)
{
    if (option == MM3_LAUNCH_NORTH_MARKER) return "Hide the minimap compass pins";
    if (option == MM3_LAUNCH_RACE_ARROW) return "Hide the race direction arrow";
    return mm3_launcher_options[option].label;
}
/* The two choices at the top of the mods tabs. */
static int radio_choice(int id)
{
    return id == ID_ORIGINAL || id == ID_OPTION + MM3_LAUNCH_IMPROVED ||
           id == ID_XBOX_GAMEPLAY || id == ID_OPTION + MM3_LAUNCH_GAMEPLAY;
}
static void help_show(Launcher *ui, int id);
static HWND push_button(Launcher *ui, int page, const char *text, int id, int x, int y, int width, int height);
static LRESULT CALLBACK help_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                                  UINT_PTR subclass, DWORD_PTR reference)
{
    Launcher *ui = (Launcher *)reference;
    HWND field = window;
    (void)subclass;
    while (GetParent(field) && GetParent(field) != ui->window) field = GetParent(field);
    if (message == WM_SETFOCUS || (message == WM_MOUSEMOVE && ui->help_id != GetDlgCtrlID(field)))
        help_show(ui, GetDlgCtrlID(field));
    return DefSubclassProc(window, message, wparam, lparam);
}
static HWND add(Launcher *ui, int page, const char *kind, const char *text,
                DWORD style, int id, int x, int y, int width, int height)
{
    if (page >= 0) y += 27; /* Leave the tab headers above page content. */
    x = (int)lroundf((float)x * ui->scale); y = (int)lroundf((float)y * ui->scale);
    if (page >= 0) y += ui->page_shift;
    width = (int)lroundf((float)width * ui->scale); height = (int)lroundf((float)height * ui->scale);
    HWND child = CreateWindowExA(!strcmp(kind, "EDIT") ? WS_EX_CLIENTEDGE : 0,
        kind, text, WS_CHILD | (page == 0 || page < 0 ? WS_VISIBLE : 0) | style,
        x, y, width, height, ui->window, (HMENU)(INT_PTR)id, GetModuleHandleA(NULL), NULL);
    if (child) {
        SendMessageA(child, WM_SETFONT, (WPARAM)ui->font, TRUE);
        if (id > 0 && id < ID_HELP_TITLE) {
            SetWindowSubclass(child, help_proc, 2, (DWORD_PTR)ui);
            if (!strcmp(kind, "COMBOBOX")) {
                COMBOBOXINFO info = {sizeof info};
                if (GetComboBoxInfo(child, &info) && info.hwndItem != child)
                    SetWindowSubclass(info.hwndItem, help_proc, 2, (DWORD_PTR)ui);
            }
        } else if (id == ID_REQUIRED || id == ID_ADVANCED || (id >= ID_OPTION && id < ID_OPTION + MM3_LAUNCH_OPTION_COUNT))
            SetWindowSubclass(child, help_proc, 2, (DWORD_PTR)ui);
        if (ui->control_count < (int)(sizeof ui->controls / sizeof ui->controls[0])) {
            ui->controls[ui->control_count].window = child;
            ui->controls[ui->control_count].advanced = ui->adding_advanced;
            ui->controls[ui->control_count++].page = page;
        }
    }
    return child;
}
static void label(Launcher *ui, int page, const char *text, int x, int y, int width)
{ add(ui, page, "STATIC", text, 0, -1, x, y, width, 24); }
static void combo_item(HWND combo, const char *text, int value)
{
    LRESULT at = SendMessageA(combo, CB_ADDSTRING, 0, (LPARAM)text);
    if (at >= 0) SendMessageA(combo, CB_SETITEMDATA, (WPARAM)at, value);
}
/* A value the list does not offer (from the settings file) goes where its size puts it, in a list
 * that is sorted smallest first; an Automatic entry (value 0) stays at the top. */
static void combo_item_sorted(HWND combo, const char *text, int value)
{
    int count = (int)SendMessageA(combo, CB_GETCOUNT, 0, 0), at = count;
    LRESULT item;
    for (int i = 0; i < count; ++i)
        if ((int)SendMessageA(combo, CB_GETITEMDATA, (WPARAM)i, 0) > value) { at = i; break; }
    item = SendMessageA(combo, CB_INSERTSTRING, (WPARAM)at, (LPARAM)text);
    if (item >= 0) SendMessageA(combo, CB_SETITEMDATA, (WPARAM)item, value);
}
static void combo_select(HWND combo, int value)
{
    int count = (int)SendMessageA(combo, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < count; ++i)
        if ((int)SendMessageA(combo, CB_GETITEMDATA, i, 0) == value) {
            SendMessageA(combo, CB_SETCURSEL, i, 0); return;
        }
}
static int combo_value(HWND combo)
{
    LRESULT at = SendMessageA(combo, CB_GETCURSEL, 0, 0);
    return at == CB_ERR ? -1 : (int)SendMessageA(combo, CB_GETITEMDATA, (WPARAM)at, 0);
}

static BOOL CALLBACK screen_found(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM data)
{
    Launcher *ui = (Launcher *)data;
    LauncherScreen *screen;
    MONITORINFOEXA info;
    DISPLAY_DEVICEA device;
    DEVMODEA mode;
    const char *digits;
    (void)dc; (void)rect;
    if (ui->screen_count >= LAUNCHER_SCREENS) return FALSE;
    memset(&info, 0, sizeof info);
    info.cbSize = sizeof info;
    if (!GetMonitorInfoA(monitor, (MONITORINFO *)&info) || !mm3_display_monitor_valid(info.szDevice))
        return TRUE;
    screen = &ui->screens[ui->screen_count];
    memset(screen, 0, sizeof *screen);
    snprintf(screen->device, sizeof screen->device, "%s", info.szDevice);
    screen->primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    screen->width = info.rcMonitor.right - info.rcMonitor.left;
    screen->height = info.rcMonitor.bottom - info.rcMonitor.top;
    memset(&mode, 0, sizeof mode);
    mode.dmSize = sizeof mode;
    if (EnumDisplaySettingsA(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
        screen->width = (int)mode.dmPelsWidth;
        screen->height = (int)mode.dmPelsHeight;
        screen->hertz = mode.dmDisplayFrequency > 1 ? (int)mode.dmDisplayFrequency : 0;
    }
    memset(&device, 0, sizeof device);
    device.cb = sizeof device;
    snprintf(screen->name, sizeof screen->name, "%s",
             EnumDisplayDevicesA(info.szDevice, 0, &device, 0) && device.DeviceString[0]
             ? device.DeviceString : "A display");
    for (digits = info.szDevice + strlen(info.szDevice);
         digits > info.szDevice && isdigit((unsigned char)digits[-1]); --digits) {}
    screen->number = *digits ? atoi(digits) : ui->screen_count + 1;
    ui->screen_count++;
    return TRUE;
}

/* The connected displays, in the order Windows numbers them. */
static void screens_find(Launcher *ui)
{
    ui->screen_count = 0;
    EnumDisplayMonitors(NULL, NULL, screen_found, (LPARAM)ui);
    for (int i = 1; i < ui->screen_count; ++i)
        for (int j = i; j > 0 && ui->screens[j].number < ui->screens[j - 1].number; --j) {
            LauncherScreen swap = ui->screens[j];
            ui->screens[j] = ui->screens[j - 1];
            ui->screens[j - 1] = swap;
        }
}
static HWND combo(Launcher *ui, int page, int id, const char *caption, int x, int y,
                  int width)
{
    label(ui, page, caption, x, y, width);
    return add(ui, page, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
               id, x, y + 24, width, 240);
}
static LRESULT CALLBACK checkbox_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                                      UINT_PTR subclass, DWORD_PTR reference)
{
    (void)subclass; (void)reference;
    if (message == BM_SETCHECK) {
        SetWindowLongPtrA(window, GWLP_USERDATA, wparam == BST_CHECKED);
        InvalidateRect(window, NULL, TRUE); return 0;
    }
    if (message == BM_GETCHECK) return GetWindowLongPtrA(window, GWLP_USERDATA) ? BST_CHECKED : BST_UNCHECKED;
    return DefSubclassProc(window, message, wparam, lparam);
}
static HWND check(Launcher *ui, int page, int id, const char *caption, int x, int y, int width)
{
    HWND window = add(ui, page, "BUTTON", caption, BS_OWNERDRAW | WS_TABSTOP, id, x, y, width, 24);
    SetWindowSubclass(window, checkbox_proc, 1, 0);
    return window;
}
static int checked(Launcher *ui, int id)
{ return SendMessageA(control(ui, id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void set_checked(Launcher *ui, int id, int on)
{ SendMessageA(control(ui, id), BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }

static void wheel_fields_enable(Launcher *ui)
{
    int enabled = checked(ui, ID_WHEEL_ENABLED);
    for (int id = ID_WHEEL_FFB; id <= ID_WHEEL_DEVICE; ++id)
        EnableWindow(control(ui, id), enabled);
}
static void key_name(int vk, char *text, size_t capacity)
{
    char key[80];
    UINT scan;
    if (!vk) { snprintf(text, capacity, "Unbound"); return; }
    switch (vk) {
    case VK_LBUTTON: snprintf(text, capacity, "Left mouse"); return;
    case VK_RBUTTON: snprintf(text, capacity, "Right mouse"); return;
    case VK_MBUTTON: snprintf(text, capacity, "Middle mouse"); return;
    case VK_XBUTTON1: snprintf(text, capacity, "Mouse side 1"); return;
    case VK_XBUTTON2: snprintf(text, capacity, "Mouse side 2"); return;
    case VK_LSHIFT: snprintf(text, capacity, "Left Shift"); return;
    case VK_RSHIFT: snprintf(text, capacity, "Right Shift"); return;
    case VK_LCONTROL: snprintf(text, capacity, "Left Ctrl"); return;
    case VK_RCONTROL: snprintf(text, capacity, "Right Ctrl"); return;
    case VK_LMENU: snprintf(text, capacity, "Left Alt"); return;
    case VK_RMENU: snprintf(text, capacity, "Right Alt"); return;
    }
    scan = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC);
    if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN ||
        vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END ||
        vk == VK_PRIOR || vk == VK_NEXT || vk == VK_DIVIDE) scan |= 0x100;
    if (GetKeyNameTextA((LONG)(scan << 16), key, sizeof key)) snprintf(text, capacity, "%s", key);
    else snprintf(text, capacity, "VK %02X", vk);
}

/* ---- Graphics quality slider ---------------------------------------------
 * A level fills in the graphics choices with one performance profile's values (the profiles the
 * game already has: mm3_performance_profile.h). It saves nothing of its own: the controls it
 * sets are what Play saves, so launcher.ini and display.ini keep their format. The slider shows
 * whichever level the controls spell out; otherwise its caption says Custom. Slider stop i is
 * level i + 1. The LowPower profile stays for MM3_PERFORMANCE_PROFILE but has no stop. */
static const char *const preset_names[] = {NULL, "Lowest", "Xbox", "Balanced", "Quality"};
static const char *const preset_labels[] = {"Custom", "Lowest", "Xbox", "Medium", "Max"};
#define PRESET_COUNT ((int)(sizeof preset_names / sizeof preset_names[0]))

static int preset_scale(const MM3PerformanceProfile *profile)
{ return (int)lroundf((float)atof(profile->render_scale) * 1000.f); }
static int preset_distance(const MM3PerformanceProfile *profile)
{ return (int)lroundf((float)atof(profile->draw_distance) * 1000.f); }

/* A whole number typed in a box, blanks around it allowed; -1 when it is anything else. */
static int whole_number(const char *text)
{
    char *end;
    long number;
    text += strspn(text, " \t");
    number = strtol(text, &end, 10);
    if (end == text || number < 0 || number > 1000000) return -1;
    while (*end == ' ' || *end == '\t') ++end;
    return *end ? -1 : (int)number;
}

static int preset_current(Launcher *ui)
{
    char fps[32];
    GetWindowTextA(control(ui, ID_FPS), fps, sizeof fps);
    for (int i = 1; i < PRESET_COUNT; ++i) {
        const MM3PerformanceProfile *p = mm3_performance_profile(preset_names[i]);
        if (combo_value(control(ui, ID_SCALE)) == preset_scale(p) && combo_value(control(ui, ID_MSAA)) == atoi(p->msaa) &&
            combo_value(control(ui, ID_ANISO)) == atoi(p->aniso) &&
            combo_value(control(ui, ID_DRAW)) == preset_distance(p) &&
            combo_value(control(ui, ID_VIEW)) == preset_distance(p) && whole_number(fps) == atoi(p->fps_limit) &&
            checked(ui, ID_OPTION + MM3_LAUNCH_DSP) == atoi(p->apu_dsp) &&    /* Lowest and Xbox differ only here */
            checked(ui, ID_OPTION + MM3_LAUNCH_HRTF) == atoi(p->apu_hrtf))
            return i;
    }
    return 0;
}

static void preset_summary(const MM3PerformanceProfile *p, char *text, size_t capacity);
/* The slider, its caption and the closed-Advanced summary follow what the controls spell out. */
static void preset_show(Launcher *ui)
{
    int pick = preset_current(ui);
    char caption[64], summary[320], text[400];
    if (!control(ui, ID_PRESET)) return;
    /* The thumb always shows the truth: a level's stop, or the last stop (Custom) when the controls
     * spell out none, so it never stays on the level that was picked before they were changed. */
    SendMessageA(control(ui, ID_PRESET), TBM_SETPOS, TRUE, pick ? pick - 1 : PRESET_COUNT - 1);
    snprintf(caption, sizeof caption, "Graphics quality: %s", preset_labels[pick]);
    SetWindowTextA(control(ui, ID_PRESET_NAME), caption);
    if (pick) {
        preset_summary(mm3_performance_profile(preset_names[pick]), summary, sizeof summary);
        snprintf(text, sizeof text, "%s: %s.", preset_labels[pick], summary);
    } else
        snprintf(text, sizeof text, "Custom: your own graphics choices. Open Advanced settings to see or change them.");
    SetWindowTextA(control(ui, ID_PRESET_SUMMARY), text);
}

/* Show the Settings controls of the open or closed Advanced state (on page 0 only). */
static void advanced_show(Launcher *ui)
{
    for (int i = 0; i < ui->control_count; ++i)
        if (ui->controls[i].advanced)
            ShowWindow(ui->controls[i].window, ui->controls[i].page == ui->page &&
                       ui->controls[i].advanced == 2 - ui->advanced ? SW_SHOW : SW_HIDE);
    if (control(ui, ID_ADVANCED))
        SetWindowTextA(control(ui, ID_ADVANCED), ui->advanced ? "Hide advanced settings" : "Advanced settings");
}

/* What a preset sets, in words (also the guide's text and the status line). */
static void preset_summary(const MM3PerformanceProfile *p, char *text, size_t capacity)
{
    char filtering[16], antialiasing[24];
    snprintf(filtering, sizeof filtering, "%sx", p->aniso);
    if (atoi(p->msaa) > 1) snprintf(antialiasing, sizeof antialiasing, "%sx MSAA", p->msaa);
    else snprintf(antialiasing, sizeof antialiasing, "no anti-aliasing");
    snprintf(text, capacity, "%dp internal resolution, %s, %s texture filtering, %sx distances, %s FPS%s",
             mm3_scale_lines((float)atof(p->render_scale)), antialiasing, filtering, p->draw_distance, p->fps_limit,
             atoi(p->apu_dsp) ? "" : ", accurate sound processor and 3D headphone sound off, no wait for the GPU");
}

static void preset_apply(Launcher *ui, int preset)
{
    const MM3PerformanceProfile *p;
    char text[320], fps[24], line[480];
    if (preset < 1 || preset >= PRESET_COUNT) return;
    p = mm3_performance_profile(preset_names[preset]);
    combo_select(control(ui, ID_SCALE), preset_scale(p));
    combo_select(control(ui, ID_MSAA), atoi(p->msaa));
    combo_select(control(ui, ID_ANISO), atoi(p->aniso));
    combo_select(control(ui, ID_DRAW), preset_distance(p));
    combo_select(control(ui, ID_VIEW), preset_distance(p));
    snprintf(fps, sizeof fps, "%d", atoi(p->fps_limit));
    SetWindowTextA(control(ui, ID_FPS), fps);
    set_checked(ui, ID_OPTION + MM3_LAUNCH_DSP, atoi(p->apu_dsp));
    set_checked(ui, ID_OPTION + MM3_LAUNCH_HRTF, atoi(p->apu_hrtf));
#ifdef _WIN32
    set_checked(ui, ID_OPTION + MM3_LAUNCH_NO_GPU_WAIT, p->no_gpu_wait);
#else
    set_checked(ui, ID_OPTION + MM3_LAUNCH_NO_GPU_WAIT, 1);   /* Linux always defaults to it */
#endif
    preset_summary(p, text, sizeof text);
    snprintf(line, sizeof line, "%s graphics filled in: %s. Play saves it; Cancel discards it.", preset_labels[preset], text);
    SetWindowTextA(control(ui, ID_STATUS), line);
}

/* Read the controls, not the saved configuration: the guide follows edits
 * immediately, before Play validates and commits the user's preferences. */
static void help_show(Launcher *ui, int id)
{
    const char *title = NULL, *body = NULL, *effect = NULL;
    char value[640] = "", detail[640] = "", consequence[512] = "";
    int selected;
    if (!control(ui, ID_HELP_TITLE)) return;
    if (id >= ID_OPTION && id < ID_OPTION + MM3_LAUNCH_OPTION_COUNT) {
        static const char *const descriptions[MM3_LAUNCH_OPTION_COUNT] = {
            "Use keyboard and mouse bindings for player 1 alongside a controller. Inputs work while the game window has focus.",
            "Fit the driving view and HUD to the selected aspect ratio. Off uses the original 4:3 presentation, regardless of the aspect-ratio choice.",
            "Enable the object-detail and building-distance multipliers on Settings. Off uses the original Xbox distances, even if those values are higher than 1x.",
            "Smooth the enlarged panorama of distant buildings to reduce blocky skyline edges. This affects the horizon artwork, separately from distance fog.",
            "Add illumination around vehicle lamps and on the road. Front lights activate in evening/night; morning/afternoon rear-light spill is small and faint. Off uses retail vehicle lighting.",
            "Add warm, local illumination around street lamps, with source-sized reach. Keeps the lamps' placement, activation and breakage. Off uses retail lamp lighting.",
            "Adjust world and local-light composition. Daylight keeps its authored colors; default night fill is darker so lamps stand out. Softens overlapping light fields. Off uses retail composition.",
            "Changes the gameplay. Make all installed vehicles, including hidden bonus cars, selectable without earning them. This adds no downloads and does not complete career missions.",
            "Allow the game's developer scripts and commands. The developer HUD, menu, camera modes and E3 preset below depend on this switch and on the scripts prepared by tools\\debug-features\\prepare.py; they invoke the game's own developer commands.",
            "Show the game's diagnostic HUD at race start, including position and vehicle data. Requires developer tools and prepared scripts.",
            "Open the game's developer menu at race start. Its experimental commands can change the current scene and do not pause the mission timer. Requires developer tools and prepared scripts.",
            "Enable additional camera modes through the game's developer commands. Requires developer tools and prepared scripts.",
            "Run the original E3 demonstration settings, including camera, LOD and streaming-sound changes. It can replace other visual choices. Requires developer tools and prepared scripts.",
            "Show an animated spinner when new game frames stop briefly during loading. It is an activity indicator, not a percentage or estimate of remaining load time. Hidden during movies.",
            "Use scene depth for distance haze and a smoother horizon transition. Off restores the game's original fog and horizon path.",
            "Run the game's sound-processor programs for effects such as reverb, spatial processing and final mixing. Off uses a simpler voice mix.",
            "Enable System Link networking for local multiplayer and configured UDP peers. This does not provide Xbox Live sign-in. Leave off for ordinary offline play.",
            "Hide the compass pins on the edge of the round minimap: the N letter and the east, south and west pins, which turn with the map. Off shows them, as on the Xbox.",
            "Changes the gameplay. Hide the game's yellow arrow at the top of the screen, which points toward the next checkpoint in races. Off shows it, as on the Xbox. With the route line on, the minimap still shows the way.",
            "Changes the gameplay. Draw the route to the next checkpoint or job target on the race map, like a navigation system, along the roads the course takes. Off shows the map without a drawn route, as on the Xbox.",
            "Changes the gameplay. A car close behind another pulls a little harder on the throttle: up to about 6 km/h more each second at high speed. Never while touching the car in front or after a crash. You and the AI alike. Off (default): no slipstream, as in the original game.",
            "Changes the gameplay. Some original cars could roll over in hard corners. Once a car on its wheels leans past 20 degrees, its roll is damped and eased back; crashes, jumps and upside-down cars are left alone. Off (default): original handling.",
            "In circuit races the opponents may drive any installed car, DLC and extra cars included, and the rival takes the best car of a faster group than yours. Off keeps the opponents to the original cars. The original races always give the opponents the Xbox cars.",
            "Play with the visual and audio mods on this tab: better lighting, longer view distance, exhaust smoke, the in-game Graphics menu and more. The closest chase camera also sits a little farther back. Original look shows the Xbox visuals, camera, menus and HUD, with only the PC graphics and audio upgrades. Nothing on this tab changes the gameplay.",
            "Add Graphics Settings to the game's own main and pause menus, to change resolution, quality and the HUD without leaving the game. Off: the menus are as on the Xbox; F10 still opens the settings window.",
            "Changes the gameplay. Add Circuit mode to Single Player: lap races through Washington DC and Paris, with AI opponents. Off: the original modes only.",
            "Changes the gameplay. Show the cars you added with the installer's Car Workshop in the vehicle menu, to drive them yourself. Off shows only the Xbox cars and the official downloadable ones.",
            "Give the downloadable Blitz and Checkpoint races their own names, descriptions and course pictures, in the game's language. Off: they appear as the Xbox showed them.",
            "Changes the gameplay. Small trees and lamp posts tip over and fall when a car hits them hard. Off: they react as on the Xbox.",
            "Cars breathe soft exhaust smoke from their own exhaust pipes: a light haze standing still, more of it and leaving the pipe faster the faster they go and the harder they accelerate. It drifts in the air, spreads and fades away.",
            "Play with the gameplay mods ticked on this tab. Xbox gameplay drives, races and progresses exactly as the Xbox game: no driving assists, falling trees, extra races or cars, unlocks, developer commands or route line, and the game's own race arrow and minimap.",
            "Put Quit in the main menu, in place of Sign In (Xbox Live, which no longer exists). Quit closes the game, as closing its window does. Off shows Sign In, as on the Xbox.",
            "Changes the gameplay. In Checkpoint and circuit races every opponent drives the same car as you, whichever car you pick. Career jobs keep their own cars. Off: the opponents get the game's own cars.",
            "In a race, the Free camera key flies the view away from your car: W/A/S/D or the left stick move, Q/E or the triggers go down and up, the arrows, right stick or mouse with its right button look. Shift/RB faster, Ctrl/LB slower. Your car gets no input meanwhile.",
            "Photo mode. In a race, F2 holds everything still and F2 again lets it run. While held, the free camera key (F8) flies the camera: W/A/S/D move, Q/E down and up, the mouse looks. F3 (pad A) saves a PNG to Pictures\\Midtown Madness 3, F4 (pad X) hides the HUD. Off: these keys do nothing.",
            "Skips the logo and intro movies when the game starts, as if you pressed Start. Untick it to watch the intro every time. Story movies always play.",
            "Car paint mirrors the scene a little blurred, so lamps are soft glows rather than hard bright spots. Untick it for the sharp mirror of the Xbox, which makes the reflections on cars easier to see. The Original look is always sharp.",
            "Play with the Vulkan renderer, the one Linux and the Steam Deck use, instead of DirectX 11. Same game and settings; it starts mm3_recomp_vulkan.exe from the game folder. Untick it for DirectX 11 if something looks wrong, and please report it.",
            "Normally the game waits each frame until the GPU has handed back the small pictures it reads (lamp glow visibility, the sun flare), as on the Xbox. Tick this only on a slow GPU such as the Steam Deck: faster there, but lamp glows can flash on building windows. No speed difference on a fast PC.",
            "Vulkan only. Builds every graphics pipeline the game has seen before while it starts, so nothing is built mid-race and the game does not stutter the first time something is drawn. Start-up takes a few seconds longer. No effect with DirectX 11.",
            "The Xbox sound chip filters every positioned sound (cars, sirens, crashes) so it seems to come from its place around you on headphones. Untick it on a slow PC: those sounds are then panned left and right only, which costs less CPU. The Lowest preset turns it off.",
            "Changes the gameplay. Every car offers all its paint jobs in the car selection, as if you had found every paint-job hideout in Cruise. Your save is not changed: untick it and only the paint jobs you found remain.",
            "Use the digital speedometer, the speed number the game shows in split screen, in normal play too, for every car including cars added with the Car Workshop. Off keeps the round dial. Needs the Improved look.",
            "Changes the gameplay. Every installed Checkpoint race (including circuits and downloaded races) and every Undercover job is open in the menus, without playing the earlier ones. Your save is not changed: no race is marked won, and untick it to see only what you earned.",
            "A detailed log for bug reports: game stalls with the functions it was busy in, timed file reads, every missing game file and the controller input. Tick it, reproduce the problem, then attach the newest file in the logs folder to your issue. It costs a little speed.",
            "Changes the gameplay. Opponents, police and other computer cars use the detailed model of the car, as yours does, not the simpler Xbox model. That model has its own collision shape, so crashes with them can differ a little. Off: as on the Xbox.",
        };
        int option = id - ID_OPTION, on = checked(ui, id), master = mm3_launcher_option_master(option);
        title = option_caption(option);
        body = descriptions[option];
        snprintf(value, sizeof value, "%s", on ? "On" : "Off");
        effect = "Applies when you press Play. Your choice is saved for the next launch.";
        if (option == MM3_LAUNCH_IMPROVED || option == MM3_LAUNCH_GAMEPLAY)
            effect = "Every option on this tab can still be turned on or off one by one.";
        else if (master == MM3_LAUNCH_IMPROVED && !checked(ui, ID_OPTION + master))
            effect = option_inverted(option) ? "The Original look is selected, so the game shows it, as on the Xbox. Choose Improved look to hide it." :
                     "The Original look is selected, so this mod stays off. Choose Improved look to use it.";
        else if (master == MM3_LAUNCH_GAMEPLAY && !checked(ui, ID_OPTION + master))
            effect = option_inverted(option) ? "Xbox gameplay is selected, so the game shows it, as on the Xbox. Choose Modded gameplay to hide it." :
                     "Xbox gameplay is selected, so this stays off, as on the Xbox. Choose Modded gameplay to use it.";
        else if (option == MM3_LAUNCH_HRTF)
            effect = on ? "Positioned sounds (cars, sirens) are filtered the way the Xbox's sound chip does for headphones, at some CPU cost." :
                          "Positioned sounds are panned in plain stereo. Uses less CPU (the Lowest preset).";
        else if (option == MM3_LAUNCH_DSP)
            effect = MM3_LAUNCHER_AUDIO ? (on ? "More accurate effects and mixing, with higher CPU use. Turn off if audio processing limits performance." : "Uses less CPU, with simpler audio effects and mixing.") : "This build does not include the sound-processor option.";
        else if (option >= MM3_LAUNCH_DEV_HUD && option <= MM3_LAUNCH_E3)
            effect = checked(ui, ID_OPTION + MM3_LAUNCH_DEV_TOOLS) ? "Needs the optional prepared developer scripts. These are experimental game commands." : "Enable retail developer tools first. Prepared developer scripts are also required.";
        else if (option == MM3_LAUNCH_NETWORK)
            effect = MM3_LAUNCHER_NETWORK ? "For two copies on one PC, use separate instances, saves and local UDP ports. Other machines can use the same port." : "This build does not include networking.";
    } else {
        GetWindowTextA(control(ui, id), value, sizeof value);
        switch (id) {
        case ID_RESOLUTION:
            title = "Window size";
            body = "Size of the game area in windowed mode. Fullscreen fills the current monitor at its native size. Automatic internal resolution also follows the fitted game area.";
            effect = combo_value(control(ui, ID_MODE)) ? "Fullscreen is selected, so this size is used when you return to windowed mode." : "A larger window takes more screen space. With Automatic internal resolution it also increases GPU work.";
            break;
        case ID_MODE:
            title = "Window mode";
            body = combo_value(control(ui, id)) ? "Borderless fullscreen fills the current monitor at its native size. The Window size setting is retained for windowed mode." : "Play in a movable desktop window at the selected Window size.";
            effect = "F11 or Alt+Enter switches fullscreen on and off while playing.";
            break;
        case ID_SCREEN: {
            int at = combo_value(control(ui, id));
            const LauncherScreen *screen = NULL;
            title = "Screen";
            body = "The display the game opens on. Fullscreen fills that screen at its native size; a window opens centred on it. Windows main display follows whichever display Windows uses as its main one.";
            if (checked(ui, ID_OPTION + MM3_LAUNCH_VULKAN)) {
                effect = "The Vulkan renderer opens on the Windows main display, so this choice is not used. Untick Vulkan to choose a screen.";
                break;
            }
            if (at >= 1 && at <= ui->screen_count) screen = &ui->screens[at - 1];
            for (int i = 0; !screen && at == SCREEN_MAIN && i < ui->screen_count; ++i)
                if (ui->screens[i].primary) screen = &ui->screens[i];
            if (at == SCREEN_MISSING)
                effect = "That screen is not connected now, so the game opens on the main display until it is.";
            else if (screen) {
                char rate[24] = "";
                if (screen->hertz) snprintf(rate, sizeof rate, " at %d Hz", screen->hertz);
                snprintf(consequence, sizeof consequence, "%s: Screen %d, %s, %d x %d%s.",
                         at == SCREEN_MAIN ? "Now" : "Selected", screen->number, screen->name,
                         screen->width, screen->height, rate);
                effect = consequence;
            } else
                effect = "F11 or Alt+Enter still switches fullscreen on the screen the window is on.";
            break;
        }
        case ID_ASPECT:
            title = "Aspect ratio";
            body = !strcmp(value, "auto") ? "Auto matches the game's view to the actual window or fullscreen area. Resizing the window updates the view's shape." : "Choose the shape of the game view. 4:3 is the original Xbox shape; 16:9 is widescreen, 16:10 is slightly taller, and 21:9 is ultrawide. Unused space is letterboxed when shapes differ.";
            effect = checked(ui, ID_OPTION + MM3_LAUNCH_WIDESCREEN) ? "Wider ratios show more at the sides. The widescreen mod keeps the HUD correctly placed." : "Widescreen view and HUD is off, so the game will use 4:3. Enable that mod to use this choice.";
            break;
        case ID_FPS: {
            char *end;
            long fps = strtol(value, &end, 10);
            title = "Maximum FPS";
            body = "1-120 frames per second. 120 is the game engine's hard limit: the cars' physics runs 120 steps a second, so more frames would only repeat positions. 30 is the Xbox's own rate and 60 is smoother. VSync off shows frames at once (may tear).";
            if (end == value || *end || fps < 1 || fps > MM3_FPS_LIMIT_MAX)
                effect = "Enter a whole number from 1 to 120 before pressing Play.";
            else {
                snprintf(consequence, sizeof consequence, "%ld FPS allows about %.1f ms per frame. Higher values look smoother but need more CPU/GPU work; lower values reduce demand.", fps, 1000.0 / (double)fps);
                effect = consequence;
            }
            break;
        }
        case ID_VSYNC:
            title = "VSync"; snprintf(value, sizeof value, "%s", checked(ui, id) ? "On" : "Off");
            body = "Synchronize presentation with the monitor to reduce screen tearing. The Maximum FPS limit still applies.";
            effect = checked(ui, id) ? "Can add input delay or reduce the achieved frame rate when rendering misses a refresh." : "May respond sooner, but moving scenes can show tearing.";
            break;
        case ID_SCALE: {
            int scale = combo_value(control(ui, id));
            title = "Internal resolution";
            body = "Resolution used to render the 3D scene before fitting it into the window. Higher settings sharpen edges and distant detail; they do not enlarge the window.";
            if (scale == 0) {
                const char *setting = getenv("RECOMP_SUPERSAMPLE");
                int samples = setting ? atoi(setting) : 2;
                if (samples < 1) samples = 1; if (samples > 4) samples = 4;
                snprintf(consequence, sizeof consequence, "Automatic currently uses %dx the fitted window width and height, then downsamples (480-3840 vertical lines). At 2x this is about four times the pixels.", samples);
            } else {
                snprintf(consequence, sizeof consequence, "Renders about %d vertical lines. Doubling this resolution draws roughly four times the pixels and needs more GPU time and memory.", (int)lroundf((float)scale * .48f));
            }
            effect = consequence;
            break;
        }
        case ID_MSAA:
            title = "Anti-aliasing";
            body = "Smooth polygon edges such as car outlines and building silhouettes. This is separate from internal resolution and texture filtering.";
            selected = combo_value(control(ui, id));
            if (checked(ui, ID_OPTION + MM3_LAUNCH_VULKAN)) effect = "The Vulkan renderer has no anti-aliasing: its internal resolution supersamples instead.";
            else if (selected == 1) effect = "Off uses less GPU memory and work, with more visible jagged edges.";
            else { snprintf(consequence, sizeof consequence, "%dx MSAA uses more edge samples. Higher values smooth edges further and increase GPU memory and rendering cost.", selected); effect = consequence; }
            break;
        case ID_ANISO:
            title = "Texture filtering";
            body = "Keep textures sharper when viewed at a shallow angle, especially road markings and surfaces stretching into the distance.";
            selected = combo_value(control(ui, id));
            if (selected == 1) effect = "1x uses basic filtering. Angled road textures can look blurrier.";
            else { snprintf(consequence, sizeof consequence, "%dx anisotropic filtering preserves more detail at angles. Higher values may cost some GPU time.", selected); effect = consequence; }
            break;
        case ID_DRAW: case ID_VIEW:
            title = id == ID_DRAW ? "Object detail distance" : "Building view distance";
            body = id == ID_DRAW ? "Keep detailed objects, pedestrian models and blob shadows visible farther away. 1x uses the Xbox distances; 2x-4x extend them. This does not set the city's building visibility range." : "Extend city/building visibility and the camera's far range. 1x uses the Xbox range. Streamed city cells limit how much extra geometry is available; facade detail extends only up to 2x.";
            effect = !checked(ui, ID_OPTION + MM3_LAUNCH_IMPROVED) ? "The Original look is selected (Visual + audio mods tab), so the Xbox distances (1x) are used." :
                     checked(ui, ID_OPTION + MM3_LAUNCH_DISTANCE) ? (id == ID_DRAW ? "Higher values increase scene and CPU/GPU work. Lower this if dense streets reduce performance." : "Higher values can increase rendering work; 3x/4x may not reveal more buildings where the streamed-city limit is reached.") : "Extended detail and building distance is off. Both distances will use 1x until you enable that mod.";
            break;
        case ID_SHOW_FPS:
            title = "Show FPS"; snprintf(value, sizeof value, "%s", checked(ui, id) ? "On" : "Off");
            body = "Display the current frame rate in the game window's title bar. This is a readout and does not change the Maximum FPS limit.";
            effect = "Useful for comparing settings. The title bar is normally hidden in fullscreen.";
            break;
        case ID_MINIMAP:
            title = "Minimap style";
            body = combo_value(control(ui, id)) ? "Draw transparent roads in perspective, with framing that widens with driving speed, so more of the map shows at speed." : "Use the original Xbox minimap appearance and framing.";
            effect = !checked(ui, ID_OPTION + MM3_LAUNCH_IMPROVED) ? "The Original look is selected (Visual + audio mods tab), so the original Xbox minimap is used." :
                     !checked(ui, ID_OPTION + MM3_LAUNCH_GAMEPLAY) ? "Xbox gameplay is selected (Gameplay mods tab). The improved minimap shows more of the map at speed, so the original Xbox minimap is used." :
                     "Choose the style you find easier to read. Mission goals and the actual road layout are unchanged.";
            break;
        case ID_FOV: {
            char *end;
            long degrees = strtol(value, &end, 10);
            title = "Horizontal field of view";
            body = "Set the horizontal angle seen by the driving camera. 0 keeps the original camera framing with the selected aspect-ratio correction. Custom values must be 60-110 degrees.";
            if (end == value || *end || degrees < 0 || degrees > 110 || (degrees && degrees < 60))
                effect = "Enter 0 for retail framing, or a whole number from 60 to 110.";
            else effect = degrees ? "Higher angles show more at the sides, make objects appear smaller and increase edge distortion. Lower angles zoom in. Menus and mirrors keep their own cameras." : "Uses the game's own camera framing. Set a value from 60 to 110 to choose a fixed horizontal angle.";
            break;
        }
        case ID_PORT:
            title = "Local UDP port";
            body = "Network port used by this copy for System Link peer traffic. The default is 3075. Other players use this port when adding this copy as a peer.";
            effect = "Used with System Link enabled. Enter 1-65535; two simultaneous copies on one PC need different ports.";
            break;
        case ID_PEERS:
            title = "System Link peers";
            if (!*value) snprintf(value, sizeof value, "Empty (no configured peer destinations)");
            else {
                int peers = 1;
                for (const char *at = value; *at; ++at) if (*at == ',') ++peers;
                snprintf(value, sizeof value, "%d configured peer destination%s", peers, peers == 1 ? "" : "s");
            }
            body = "Add up to eight remote host:port destinations, separated by commas. Example: 192.168.1.20:3075,192.168.1.21:3075. An empty field leaves the peer-destination list empty.";
            effect = "Used with System Link enabled. Each port must match that remote copy's local UDP port. These are game-network destinations, not Xbox Live accounts.";
            break;
        case ID_KEYBOARD:
            title = "Keyboard controls"; snprintf(value, sizeof value, "%s", checked(ui, id) ? "On" : "Off");
            body = "Use keyboard and mouse bindings for player 1 while the game window has focus. A controller can still be used alongside them.";
            effect = checked(ui, id) ? "Edit Xbox-button bindings or driving shortcuts below. F10 and F11 remain reserved for graphics settings and fullscreen." : "Keyboard gameplay bindings are disabled. Controllers and reserved window shortcuts remain available.";
            break;
        case ID_WHEEL_ENABLED:
            title = "Racing wheel";
            body = "A detected racing wheel automatically uses the original Xbox Configuration C for player 1. Connect the wheel in its native mode.";
            effect = "Controller Setup shows your saved gamepad preset. It applies again when the game next sets up driving controls without the wheel.";
            break;
        case ID_WHEEL_FFB:
            title = "Wheel feedback strength";
            body = "Set steering feedback from 0 to 25 percent: a centring spring while you drive, plus the game's vibration effects on compatible wheels.";
            effect = "Set this to 0 to keep the wheel motor idle.";
            break;
        case ID_WHEEL_ROTATION:
            title = "Wheel rotation";
            body = "Enter how far your wheel turns from lock to lock in degrees, as set in its driver (900 on many wheels). The game then steers fully at 90 degrees each way.";
            effect = "Leave it blank to steer across the wheel's whole turn. Enter a smaller number for quicker steering.";
            break;
        case ID_WHEEL_AXES:
            title = "Wheel axes";
            body = "Enter the axis numbers for steering, accelerator and brake in that order, starting at 1. Use a minus sign to reverse steering. Pedals work either way round: each is released where it rests when the game starts.";
            effect = "Try 1,-2,-3 first. Use three different axes. With Detailed log on, the log names each axis you move ([WHEEL] Axis N moved).";
            break;
        case ID_WHEEL_DEVICE:
            title = "Wheel USB ID";
            body = "Leave this blank to use the first recognized racing wheel, or enter the wheel's USB vendor and product ID as VID:PID.";
            effect = "A specific ID is useful when more than one wheel is connected.";
            break;
        case ID_PLAYER1: case ID_PLAYER2: {
            int player = id == ID_PLAYER2;
            title = player ? "Player 2 plays with" : "Player 1 plays with";
            snprintf(value, sizeof value, "%s", mm3_launcher_player_names[player][combo_value(control(ui, id))]);
            body = "Each player's controller or keyboard for split screen. Two players can share one keyboard, no key in common. Keyboard: arrows, Right Ctrl = A / handbrake, Right Shift = camera, / = back, Enter = pause. Keyboard 2: W/A/S/D, Space = A / handbrake, Left Shift = camera, Q = back, Tab = pause.";
            effect = "Two keyboards move Keyboard to the right half (your own key changes are kept). Picking the other player's device moves them on.";
            break;
        }
        case ID_PAD_COUNT:
            title = "Controllers in game";
            body = "Automatic gives the game one Xbox controller per connected controller, as the Xbox did, so whoever presses Start plays. 1-4 exposes that many ports instead; choosing 4 does not create four physical controllers.";
            effect = "Player 1 and Player 2 use the controller or keyboard chosen above; players 3 and 4 use controllers 3 and 4.";
            break;
        case ID_GROUP:
            title = "Binding group";
            body = ui->group == 0 ? "Map physical controller buttons and triggers to Xbox inputs. The same mapping is used by all four players; stick axes keep their analog movement." :
                   ui->group == GROUP_WHEEL ? "Choose which racing wheel button presses each Xbox button for player 1. With a wheel the game uses its Configuration C: X shifts up, A shifts down, B is the handbrake, Black changes the camera. The wheel's hat is the d-pad (look around)." : ui->group & 1 ? "Map keyboard keys or mouse buttons to Xbox buttons and stick directions. These generic Xbox inputs are interpreted by the game's current control layout." : "Map direct driving shortcuts for acceleration, braking, steering, gears, handbrake and camera. They take priority over colliding generic keyboard bindings while driving.";
            if (ui->group == GROUP_WHEEL)
                effect = "Gear buttons change gear only in a car with the manual gearbox. Enable racing wheel below; changes are saved when you press Play.";
            else if (ui->group >= 3)
                effect = "Keyboard 2 is for a second player on the same keyboard. While a player uses it, its keys belong to it alone: the first keyboard set ignores them.";
            else
            effect = "Select an action in the list, then capture an input or clear that action. Changes are saved only when you press Play.";
            break;
        case ID_BINDINGS: case ID_SOURCE: case ID_CAPTURE: case ID_UNBIND: case ID_PAD_PORT: {
            int action = (int)SendMessageA(control(ui, ID_BINDINGS), LB_GETCURSEL, 0, 0);
            char binding[80];
            if (action < 0) action = 0;
            title = id == ID_PAD_PORT ? "Controller used for capture" : id == ID_CAPTURE ? "Capture a binding" : id == ID_UNBIND ? "Clear selected binding" : "Selected binding";
            if (ui->group == 0) {
                snprintf(value, sizeof value, "Xbox %s <- %s", mm3_launcher_pad_names[action], mm3_launcher_pad_sources[ui->config.pad[action]]);
                body = "Choose the physical button or trigger that will produce this Xbox input. NONE unbinds it. The mapping applies equally to all players; stick axes remain analog.";
                effect = "Triggers keep analog pressure for analog inputs. For digital actions they activate after about one-third travel.";
            } else if (ui->group == GROUP_WHEEL) {
                wheel_button_name(ui->config.wheel_buttons[action], binding, sizeof binding);
                snprintf(value, sizeof value, "%s <- %s", wheel_button_labels[action], binding);
                body = "This racing wheel button presses the selected Xbox button for player 1. Buttons are numbered as Windows numbers them; the game's log names each one you press ([WHEEL] Button N pressed).";
                effect = "Capture listens to every wheel and joystick. Escape cancels capture.";
            } else {
                key_name(group_keys(ui)[action], binding, sizeof binding);
                snprintf(value, sizeof value, "%s <- %s", group_label(ui, action), binding);
                body = ui->group & 1 ? "This key or mouse button produces the selected Xbox input. Its game action follows the in-game control layout." : "This key or mouse button activates the selected driving shortcut. It takes priority over a generic Xbox-key binding on the same key while driving.";
                effect = "Capture accepts a key or mouse button. Escape cancels capture; F10 and F11 are reserved.";
            }
            if (id == ID_PAD_PORT) {
                GetWindowTextA(control(ui, id), value, sizeof value);
                body = "Choose which physical controller to listen to when capturing a button or trigger. This affects capture only, not which player uses that controller.";
                effect = "Release held buttons, choose Capture, then press a button on this controller. The resulting mapping is shared by all players.";
            } else if (id == ID_UNBIND)
                effect = "Clears only this action. Other bindings stay as they are; Play saves the edit and Cancel discards it.";
            else if (id == ID_CAPTURE)
                effect = ui->capture ? "Listening now. Press the desired input, or Escape to cancel." :
                         ui->group == GROUP_WHEEL ? "Start capture, then press a button on the wheel. Escape cancels." :
                         "Start capture, then press the desired input. Release controller buttons before capturing. Escape cancels.";
            break;
        }
        case ID_ORIGINAL:
            title = "Original look"; snprintf(value, sizeof value, "%s", checked(ui, id) ? "On" : "Off");
            body = "The Xbox visuals, camera, menus and HUD, at your PC's resolution and frame rate, with the PC graphics and audio upgrades: widescreen, sharper rendering, native fog and the accurate sound processor. No new lighting, effects or menus.";
            effect = "The Improved visual mods stay off. Your choices there are kept for when you choose Improved look again. The gameplay is set on the Gameplay mods tab.";
            break;
        case ID_XBOX_GAMEPLAY:
            title = "Xbox gameplay"; snprintf(value, sizeof value, "%s", checked(ui, id) ? "On" : "Off");
            body = "Drive, race and progress exactly as in the Xbox game: its physics and damage, its cars for you and the opponents, its races, its unlocks, its race arrow and its minimap. The PC port's fixes that restore Xbox behaviour stay on.";
            effect = "Every gameplay mod stays off. Your choices there are kept for when you choose Modded gameplay again.";
            break;
        case ID_DAMAGE:
            title = "Damage Dealt";
            selected = combo_value(control(ui, id));
            body = "How much damage every other car takes in a crash: the opponents, the traffic, the police and the cars a job asks you to wreck. Your own car is set by Damage Received. 100% is the Xbox game.";
            effect = !checked(ui, ID_OPTION + MM3_LAUNCH_GAMEPLAY) ? "Xbox gameplay is selected, so crashes do the Xbox damage (100%). Choose Modded gameplay to change it." :
                     selected == 0 ? "No other car is ever damaged or wrecked, so jobs where you must wreck a car cannot be won." :
                     selected < 100 ? "Other cars take less damage: a car you must wreck needs more hits." :
                     selected > 100 ? "Other cars take more damage: a car you must wreck goes down faster." :
                     "Other cars take the Xbox damage.";
            break;
        case ID_OWN_DAMAGE:
            title = "Damage Received";
            selected = combo_value(control(ui, id));
            body = "How much damage your own car takes in a crash. Only your car: every other car is set by Damage Dealt. 100% is the Xbox game.";
            effect = !checked(ui, ID_OPTION + MM3_LAUNCH_GAMEPLAY) ? "Xbox gameplay is selected, so your car takes the Xbox damage (100%). Choose Modded gameplay to change it." :
                     selected == 0 ? "Your car is never damaged or wrecked, whatever it hits." :
                     selected < 100 ? "Your car takes less damage and survives more crashes." :
                     selected > 100 ? "Your car takes more damage and wrecks sooner." :
                     "Your car takes the Xbox damage.";
            break;
        case ID_AI_LEVEL:
            title = "Opponents' difficulty";
            selected = combo_value(control(ui, id));
            body = "How hard the race opponents drive, 0 to 9; 5 is the Xbox game. Higher: they accelerate and brake harder, brake later, corner a little faster and no longer wait for you in the first races. Lower: slower and more careful, they ease off sooner and harder once they lead you, and come back from behind much more slowly. Police and traffic are unchanged.";
            effect = !checked(ui, ID_OPTION + MM3_LAUNCH_GAMEPLAY) ? "Xbox gameplay is selected, so the opponents drive as on the Xbox (5). Choose Modded gameplay to change it." :
                     selected > 5 ? "Harder races: opponents are quicker everywhere. At 8 and 9 they may overshoot some corners." :
                     selected < 5 ? "Easier races: opponents are slower, hold back as soon as they get ahead of you, and are slow to catch up when behind." :
                     "The opponents drive as on the Xbox.";
            break;
        case ID_CAMERA_KEY:
            title = "Free camera key";
            body = "The key that turns the free camera on and off during a race. The camera stays within 400 m of your car, where the city is loaded.";
            effect = !checked(ui, ID_OPTION + MM3_LAUNCH_GAMEPLAY) ? "Xbox gameplay is selected, so there is no free camera. Choose Modded gameplay to use it." :
                     !checked(ui, ID_OPTION + MM3_LAUNCH_FREE_CAMERA) ? "The free camera is off. Tick Free camera to use this key." :
                     "Choose a key you have not bound to a controller button on the Controls tab.";
            break;
        case ID_NIGHT:
            title = "Night brightness";
            selected = combo_value(control(ui, id));
            body = "How bright the city is at night where no lamp, headlight or window lights it: the share of the game's own night light. Street lamps, headlights and lit windows stay as they are. F10 changes it while you play.";
            effect = !checked(ui, ID_OPTION + MM3_LAUNCH_IMPROVED) ? "The Original look is selected, so nights keep the game's own light." :
                     !checked(ui, ID_OPTION + MM3_LAUNCH_WORLD_LIGHT) ? "Improved world lighting is off, so nights keep the game's own light. Tick it to use this choice." :
                     selected >= 100 ? "Nights as bright as on the Xbox: lamps and headlights stand out less." :
                     selected < MM3_NIGHT_LIGHT_DEFAULT ? "Darker nights: streets away from lamps are hard to see, lamps and headlights stand out more." :
                     selected > MM3_NIGHT_LIGHT_DEFAULT ? "Brighter nights: more of the city shows away from lamps." :
                     "The default: dark nights lit mostly by lamps, headlights and windows.";
            break;
        case ID_REQUIRED:
            title = "Collision-cell safety repair"; snprintf(value, sizeof value, "Always on");
            body = "Repair decoded collision cells before the game's collision queries use them. This compatibility fix is required for reliable native gameplay.";
            effect = "Always enabled. It is a compatibility repair, not an optional visual effect.";
            break;
        case ID_DEFAULTS:
            title = "Restore defaults"; value[0] = 0;
            body = "Reset the choices in this launcher to the current performance-profile defaults, including graphics, mods and input bindings.";
            effect = "Changes stay in this window until Play saves them. Cancel keeps your previously saved preferences.";
            break;
        case IDOK:
            title = "Ready to play"; value[0] = 0;
            body = "Play validates and saves every tab, then launches the game with these preferences. Changing a control here does not alter a game that is already running.";
            effect = "Hover over, focus or change any setting to see its current value and what it does. In-game Graphics Settings are available with F10.";
            break;
        case ID_SKIP_LAUNCHER:
            title = "Skip the settings window next time";
            snprintf(value, sizeof value, "%s", checked(ui, id) ? "Start the game directly" : "Show settings at startup");
            body = "Play saves this choice along with the rest of your settings.";
            effect = "To reopen this window, start the game with --settings.";
            break;
        case ID_PRESET: {
            int pick = preset_current(ui);
            title = "Graphics quality";
            snprintf(value, sizeof value, "%s", preset_labels[pick]);
            body = "Slide to set resolution, anti-aliasing, filtering, distances, the FPS limit and the sound processor at once. Lowest: slow PCs such as 2-core laptops. Xbox: as on the console. Medium: balanced. Max: a strong graphics card. Advanced settings shows every value.";
            if (!pick) {
                effect = "These graphics choices are your own mix. Move the slider to replace them; nothing is saved until you press Play.";
            } else {
                preset_summary(mm3_performance_profile(preset_names[pick]), consequence, sizeof consequence);
                effect = consequence;
            }
            break;
        }
        case ID_ADVANCED:
            title = "Advanced settings";
            snprintf(value, sizeof value, "%s", ui->advanced ? "Shown" : "Hidden");
            body = "Show or hide the individual graphics choices the slider sets: FPS limit, internal resolution, anti-aliasing, texture filtering and the two distances.";
            effect = "Hiding them changes nothing. Any value you change makes the slider say Custom.";
            break;
        case ID_TOOLS:
            title = "Folders and logs"; value[0] = 0;
            body = "Open the game folder, the logs folder or the settings folder in Explorer, or copy the version and folder paths to the clipboard. The log of the last run is the first thing to send when something goes wrong.";
            effect = "Opening a folder changes nothing. The copied text hides your Windows user name.";
            break;
        case ID_UPDATE:
            title = "Check for updates"; value[0] = 0;
            body = "Ask GitHub whether a newer version of Midtown Madness 3 PC has been published. If there is one, the launcher offers to download its Setup, checks the download against the release's checksum, closes and opens Setup so you can install it.";
            effect = "Nothing is changed until you choose to download and then install in Setup. Your saved games, DLC and settings stay. It needs an internet connection.";
            break;
        case ID_OLDER:
            title = "Install an older version"; value[0] = 0;
            body = "Ask GitHub for the earlier versions of Midtown Madness 3 PC and pick one. The launcher downloads its Setup, checks it against the release's checksum, closes and opens Setup to install it over this one.";
            effect = "Nothing changes until you pick a version, confirm and install in Setup. Saves, DLC and settings stay. Needs internet.";
            break;
        case IDCANCEL:
            title = "Cancel"; value[0] = 0;
            body = "Close the launcher without saving the edits in this window or starting the game. During input capture, Cancel stops capture first.";
            effect = "Your previously saved preferences remain available for the next launch.";
            break;
        case ID_TABS:
            title = ui->page == 0 ? "Game settings" : ui->page == 1 ? "Controls" : ui->page == 2 ? "Visual and audio mods" : "Gameplay mods"; value[0] = 0;
            body = ui->page == 0 ? "Set the display, rendering quality, minimap, audio and System Link options. Select any setting to read an explanation and its performance tradeoffs." :
                   ui->page == 1 ? "Set up keyboard, mouse and controller inputs. Select a binding to see what it currently uses and how capture works." :
                   ui->page == 2 ? "Choose the Original look or the Improved look, then pick the visual and audio mods you want. None of them changes the gameplay." :
                   "Choose Xbox gameplay or Modded gameplay, then pick the gameplay mods you want. With Xbox gameplay the game plays as on the Xbox.";
            effect = "Every choice is saved when you press Play. Cancel discards this launcher's edits.";
            break;
        default: return;
        }
    }
    ui->help_id = id;
    if (*value) snprintf(detail, sizeof detail, "Selected: %s", value);
    SetWindowTextA(control(ui, ID_HELP_TITLE), title);
    SetWindowTextA(control(ui, ID_HELP_VALUE), detail);
    SetWindowTextA(control(ui, ID_HELP_BODY), body);
    SetWindowTextA(control(ui, ID_HELP_EFFECT), effect);
}

static void page_show(Launcher *ui, int page)
{
    ui->page = page;
    ui->capture = 0;
    for (int i = 0; i < ui->control_count; ++i)
        if (ui->controls[i].page >= 0)
            ShowWindow(ui->controls[i].window, ui->controls[i].page == page ? SW_SHOW : SW_HIDE);
    advanced_show(ui);
    TabCtrl_SetCurSel(ui->tabs, page);
    help_show(ui, ID_TABS);
    InvalidateRect(ui->window, NULL, TRUE);
}
static void bindings_refresh(Launcher *ui);
static void mods_enable(Launcher *ui);
static void binding_detail(Launcher *ui)
{
    int selected = (int)SendMessageA(control(ui, ID_BINDINGS), LB_GETCURSEL, 0, 0);
    char text[256], key[80];
    if (selected < 0) return;
    if (ui->group == 0) {
        snprintf(text, sizeof text, "Xbox %s is controlled by %s.", mm3_launcher_pad_names[selected],
                  mm3_launcher_pad_sources[ui->config.pad[selected]]);
        combo_select(control(ui, ID_SOURCE), ui->config.pad[selected]);
    } else if (ui->group == GROUP_WHEEL) {
        wheel_button_name(ui->config.wheel_buttons[selected], key, sizeof key);
        snprintf(text, sizeof text, "%s: %s", wheel_button_labels[selected], key);
    } else {
        key_name(group_keys(ui)[selected], key, sizeof key);
        snprintf(text, sizeof text, "%s: %s", group_label(ui, selected), key);
    }
    SetWindowTextA(control(ui, ID_BIND_LABEL), text);
    EnableWindow(control(ui, ID_SOURCE), ui->group == 0);
    EnableWindow(control(ui, ID_PAD_PORT), ui->group == 0);
    SetWindowTextA(control(ui, ID_CAPTURE), ui->group == 0 ? "Capture controller button" :
                   ui->group == GROUP_WHEEL ? "Capture wheel button" : "Capture key or mouse button");
    SetWindowTextA(control(ui, ID_UNBIND), "Clear selected binding");
}
static void bindings_refresh(Launcher *ui)
{
    HWND list = control(ui, ID_BINDINGS);
    int old = (int)SendMessageA(list, LB_GETCURSEL, 0, 0);
    int count = ui->group == 0 ? MM3_LAUNCHER_PAD_INPUTS : ui->group == GROUP_WHEEL ? MM3_LAUNCHER_WHEEL_BUTTONS :
                ui->group & 1 ? MM3_LAUNCHER_KEYS : MM3_LAUNCHER_DRIVE_KEYS;
    SendMessageA(list, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < count; ++i) {
        char text[160], key[80];
        const char *name;
        if (ui->group == 0) {
            name = mm3_launcher_pad_names[i];
            snprintf(key, sizeof key, "%s", mm3_launcher_pad_sources[ui->config.pad[i]]);
        } else if (ui->group == GROUP_WHEEL) {
            name = wheel_button_labels[i];
            wheel_button_name(ui->config.wheel_buttons[i], key, sizeof key);
        } else {
            name = group_label(ui, i);
            key_name(group_keys(ui)[i], key, sizeof key);
        }
        snprintf(text, sizeof text, "%s     :     %s", name, key);
        SendMessageA(list, LB_ADDSTRING, 0, (LPARAM)text);
    }
    SendMessageA(list, LB_SETCURSEL, old >= 0 && old < count ? old : 0, 0);
    binding_detail(ui);
}
static void binding_set(Launcher *ui, int value)
{
    int selected = (int)SendMessageA(control(ui, ID_BINDINGS), LB_GETCURSEL, 0, 0);
    if (selected < 0) return;
    if (keyboard_group(ui) && (value == VK_F10 || value == VK_F11)) {
        SetWindowTextA(control(ui, ID_STATUS), "F10 and F11 are reserved for Graphics Settings and fullscreen. Choose another key, or Escape to cancel.");
        return;
    }
    if (ui->group == 0) ui->config.pad[selected] = value;
    else if (ui->group == GROUP_WHEEL) ui->config.wheel_buttons[selected] = value;
    else group_keys(ui)[selected] = value;
    ui->capture = 0;
    SetWindowTextA(control(ui, ID_STATUS), "Binding updated. Play saves your preferences.");
    bindings_refresh(ui);
    help_show(ui, ID_BINDINGS);
}

/* Both keyboard sets in play: the first one moves to the right half of the
 * keyboard, beside the second set's left half, and back to its one-player
 * keys when they no longer share it. Keys the player changed are left alone. */
static void keyboard_layout_follow(Launcher *ui)
{
    int share = mm3_launcher_players_share_keyboard(combo_value(control(ui, ID_PLAYER1)),
                                                    combo_value(control(ui, ID_PLAYER2)), checked(ui, ID_KEYBOARD));
    if (!mm3_launcher_keyboard1_is(&ui->config, !share)) return;
    mm3_launcher_keyboard1_set(&ui->config, share);
    bindings_refresh(ui);
    SetWindowTextA(control(ui, ID_STATUS), share ?
        "Two players on one keyboard: Keyboard now uses the right half (arrows, Right Ctrl, Right Shift, Enter) and Keyboard 2 the left half (W/A/S/D, Space, Left Shift, Tab). No key is shared." :
        "Keyboard is back to its one-player keys.");
}

/* A player who takes the other's controller or keyboard moves the other one
 * on (mm3_launcher_player1_for); a keyboard choice ticks keyboard controls,
 * and a second player's choice opens a second controller port. */
static void players_changed(Launcher *ui, int id)
{
    int player1 = combo_value(control(ui, ID_PLAYER1)), player2 = combo_value(control(ui, ID_PLAYER2));
    for (int i = 0; id == ID_PLAYER1 && i < MM3_LAUNCHER_PLAYER2_CHOICES &&
         mm3_launcher_player1_for(player1, player2) != player1; ++i)
        player2 = i;
    player1 = mm3_launcher_player1_for(player1, player2);
    combo_select(control(ui, ID_PLAYER1), player1);
    combo_select(control(ui, ID_PLAYER2), player2);
    if (player1 == 2 || player1 == 3 || player2 >= 2) set_checked(ui, ID_KEYBOARD, 1);
    if (player2 && combo_value(control(ui, ID_PAD_COUNT)) == 1) combo_select(control(ui, ID_PAD_COUNT), 2);
    keyboard_layout_follow(ui);
    help_show(ui, id);
}

/* Keyboard controls off: players on a keyboard go back to controllers. */
static void players_keyboard_off(Launcher *ui)
{
    int player1 = combo_value(control(ui, ID_PLAYER1)), player2 = combo_value(control(ui, ID_PLAYER2));
    if (player2 >= 2) combo_select(control(ui, ID_PLAYER2), player2 = 0);
    if (player1 == 2 || player1 == 3) combo_select(control(ui, ID_PLAYER1), mm3_launcher_player1_for(1, player2));
    keyboard_layout_follow(ui);
}

/* The GPU the game renders on. The renderer asks DXGI for the high-performance
 * adapter (nv2a_d3d11.c), so this asks the same; dxgi.dll is loaded here so
 * the launcher needs no import library for it. */
static void gpu_name(char *text, size_t capacity)
{
    static const GUID factory6 = {0xc1b6694f, 0xff09, 0x44a9, {0xb0, 0x3c, 0x77, 0x90, 0x0a, 0x0a, 0x1d, 0x17}};
    static const GUID adapter1 = {0x29038f61, 0x3839, 0x4626, {0x91, 0xfd, 0x08, 0x68, 0x79, 0x01, 0x1a, 0x05}};
    typedef HRESULT (WINAPI *CreateFactory)(REFIID, void **);
    HMODULE dxgi = LoadLibraryA("dxgi.dll");
    CreateFactory create = dxgi ? (CreateFactory)(void (*)(void))GetProcAddress(dxgi, "CreateDXGIFactory1") : NULL;
    IDXGIFactory6 *factory = NULL;
    IDXGIAdapter1 *adapter = NULL;
    DXGI_ADAPTER_DESC1 desc;
    char name[128];
    snprintf(text, capacity, "GPU: not found");
    if (create && SUCCEEDED(create(&factory6, (void **)&factory))) {
        if (SUCCEEDED(IDXGIFactory6_EnumAdapterByGpuPreference(factory, 0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                               &adapter1, (void **)&adapter))) {
            if (SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter, &desc)) &&
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof name, NULL, NULL)) {
                /* Shorter for the header: "NVIDIA RTX 2000 Ada Generation Laptop GPU" -> "... Ada Laptop GPU". */
                static const char *const noise[] = {"(TM)", "(R)", " Generation"};
                for (size_t i = 0; i < sizeof noise / sizeof noise[0]; ++i) {
                    char *at;
                    while ((at = strstr(name, noise[i])) != NULL)
                        memmove(at, at + strlen(noise[i]), strlen(at + strlen(noise[i])) + 1);
                }
                snprintf(text, capacity, "GPU: %s", name);
            }
            IDXGIAdapter1_Release(adapter);
        }
        IDXGIFactory6_Release(factory);
    }
    if (dxgi) FreeLibrary(dxgi);
}

/* ---- Folders and logs, support info ------------------------------------- */

static int tools_open(const wchar_t *path)
{ return (INT_PTR)ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL) > 32; }

static int clipboard_copy(HWND window, const wchar_t *text)
{
    size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void *at;
    int done = 0;
    if (!memory) return 0;
    at = GlobalLock(memory);
    if (at) { memcpy(at, text, bytes); GlobalUnlock(memory); }
    if (at && OpenClipboard(window)) {
        EmptyClipboard();
        if (SetClipboardData(CF_UNICODETEXT, memory)) { memory = NULL; done = 1; }
        CloseClipboard();
    }
    if (memory) GlobalFree(memory);
    return done;
}

/* The three folders someone helping with a problem asks for. The logs folder is made when it is not
 * there yet (Explorer would otherwise refuse to open it). */
static int tools_path(wchar_t *path, size_t count, int which)
{
    wchar_t *slash;
    if (which == ID_TOOL_SETTINGS) {
        char utf8[2 * MAX_PATH], error[256];
        if (!mm3_launcher_config_path(utf8, sizeof utf8, error, sizeof error)) return 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, path, (int)count)) return 0;
        slash = wcsrchr(path, L'\\');
        if (wcsrchr(path, L'/') > slash) slash = wcsrchr(path, L'/');   /* the path may use either */
        if (slash) *slash = 0;
        return 1;
    }
    if (!GetCurrentDirectoryW((DWORD)count, path) || wcslen(path) + 6 >= count) return 0;
    if (which == ID_TOOL_LOGS) {
        wcscat(path, L"\\logs");
        CreateDirectoryW(path, NULL);
    }
    return 1;
}

static int tools_choose(Launcher *ui)
{
    HMENU menu = CreatePopupMenu();
    RECT button;
    int command;
    if (!menu) return 0;
    AppendMenuA(menu, MF_STRING, ID_TOOL_GAME, "Open the game folder");
    AppendMenuA(menu, MF_STRING, ID_TOOL_LOGS, "Open the logs folder");
    AppendMenuA(menu, MF_STRING, ID_TOOL_SETTINGS, "Open the settings folder");
    AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, ID_TOOL_COPY, "Copy version and folder info for support");
    GetWindowRect(control(ui, ID_TOOLS), &button);
    command = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_BOTTOMALIGN,
                                  button.left, button.top, 0, ui->window, NULL);
    DestroyMenu(menu);
    return command;
}

/* The files the game cannot start without: the ones Setup also looks for (default.xbe and the main
 * data archive). Relative to the working directory, where main.c has already moved to the install. */
static int game_files_present(wchar_t *folder, size_t count, const wchar_t **missing)
{
    static const wchar_t *const required[] = {L"game_files\\default.xbe", L"game_files\\Data\\Data_hd.zip"};
    if (!GetCurrentDirectoryW((DWORD)count, folder)) folder[0] = 0;
    for (int i = 0; i < (int)(sizeof required / sizeof required[0]); ++i)
        if (GetFileAttributesW(required[i]) == INVALID_FILE_ATTRIBUTES) { *missing = required[i]; return 0; }
    *missing = NULL;
    return 1;
}

/* Plain words about what is wrong and what to do; also the line under the settings. */
static void game_files_message(const wchar_t *folder, const wchar_t *missing, wchar_t *text, size_t count)
{
    _snwprintf(text, count,
               L"%ls is missing from %ls, so the game cannot start.\n\nIf you installed with MM3-Setup.exe, run it "
               L"again and choose your game image: it puts back whatever is missing and keeps your saved games.",
               missing, folder);
    text[count - 1] = 0;
}

/* Play pressed: 1 when the game's files are there; otherwise say so, offer Setup's page, return 0. */
static int game_files_check(Launcher *ui)
{
    wchar_t folder[2 * MAX_PATH], text[2 * MAX_PATH + 600], ask[2 * MAX_PATH + 700];
    const wchar_t *missing = NULL;
    if (MM3_LAUNCHER_GAME_FILES(folder, sizeof folder / sizeof folder[0], &missing)) return 1;
    game_files_message(folder, missing, text, sizeof text / sizeof text[0]);
    _snwprintf(ask, sizeof ask / sizeof ask[0], L"%ls\n\nOpen the download page of Setup?", text);
    ask[sizeof ask / sizeof ask[0] - 1] = 0;
    if (MM3_GAME_MISSING_ASK(ui->window, ask)) (void)MM3_LAUNCHER_OPEN_PAGE(MM3_UPDATE_PAGE);
    SetWindowTextW(control(ui, ID_STATUS), text);
    return 0;
}

/* A line for a message to whoever helps: version, Windows, folders, the newest log. The user's own
 * profile folder reads %USERPROFILE%. */
static void hide_profile(wchar_t *text, size_t count)
{
    wchar_t home[MAX_PATH];
    DWORD length = GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    wchar_t *at;
    if (!length || length >= MAX_PATH) return;
    while ((at = wcsstr(text, home)) != NULL && wcslen(text) + 13 < count) {
        size_t tail = wcslen(at + length) + 1;
        memmove(at + 13, at + length, tail * sizeof(wchar_t));
        memcpy(at, L"%USERPROFILE%", 13 * sizeof(wchar_t));
    }
}

static int update_installed(void);
static void support_text(wchar_t *text, size_t count)
{
    wchar_t folder[2 * MAX_PATH], logs[2 * MAX_PATH], settings[2 * MAX_PATH], newest[MAX_PATH] = L"none yet";
    const wchar_t *missing = NULL;
    OSVERSIONINFOW os = {sizeof os};
    typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOW *);
    RtlGetVersionFn version = (RtlGetVersionFn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    WIN32_FIND_DATAW found;
    FILETIME latest = {0, 0};
    HANDLE search;
    int present = MM3_LAUNCHER_GAME_FILES(folder, sizeof folder / sizeof folder[0], &missing);
    if (version) version(&os);
    if (!tools_path(settings, sizeof settings / sizeof settings[0], ID_TOOL_SETTINGS)) wcscpy(settings, L"unknown");
    _snwprintf(logs, sizeof logs / sizeof logs[0], L"%ls\\logs\\*.log", folder);
    logs[sizeof logs / sizeof logs[0] - 1] = 0;
    search = FindFirstFileW(logs, &found);
    if (search != INVALID_HANDLE_VALUE) {
        do if (CompareFileTime(&found.ftLastWriteTime, &latest) > 0) {
            latest = found.ftLastWriteTime;
            _snwprintf(newest, MAX_PATH, L"logs\\%ls (%lu KB)", found.cFileName, (unsigned long)(found.nFileSizeLow >> 10));
            newest[MAX_PATH - 1] = 0;
        } while (FindNextFileW(search, &found));
        FindClose(search);
    }
    _snwprintf(text, count,
               L"Midtown Madness 3 PC Native %hs\r\nWindows %lu.%lu build %lu\r\nGame folder: %ls\r\n"
               L"Game files: %ls\r\nSettings folder: %ls\r\nNewest log: %ls\r\nMade by Setup: %ls\r\n",
               MM3_VERSION, os.dwMajorVersion, os.dwMinorVersion, os.dwBuildNumber, folder,
               present ? L"found" : missing, settings, newest, update_installed() ? L"yes" : L"no (developer or manual build)");
    text[count - 1] = 0;
    hide_profile(text, count);
}

/* The shape the game will render at, from the controls: the Aspect ratio box; on auto, the chosen
 * screen's in fullscreen and the window's otherwise, as the game itself picks it. */
static float launcher_aspect(Launcher *ui)
{
    char text[32];
    float aspect;
    int size;
    if (!checked(ui, ID_OPTION + MM3_LAUNCH_WIDESCREEN)) return 4.f / 3.f;   /* the game is forced to 4:3 */
    GetWindowTextA(control(ui, ID_ASPECT), text, sizeof text);
    aspect = mm3_aspect_value(text);
    if (aspect > 0.f) return aspect;
    if (combo_value(control(ui, ID_MODE)) == 1) {
        int at = checked(ui, ID_OPTION + MM3_LAUNCH_VULKAN) ? SCREEN_MAIN : combo_value(control(ui, ID_SCREEN));
        const LauncherScreen *screen = at >= 1 && at <= ui->screen_count ? &ui->screens[at - 1] : NULL;
        for (int i = 0; !screen && i < ui->screen_count; ++i)
            if (ui->screens[i].primary) screen = &ui->screens[i];
        if (screen && screen->width > 0 && screen->height > 0)
            return mm3_aspect_clamp((float)screen->width / (float)screen->height);
    }
    size = combo_value(control(ui, ID_RESOLUTION));
    if (size > 0 && size % 10000 > 0) return mm3_aspect_clamp((float)(size / 10000) / (float)(size % 10000));
    return 16.f / 9.f;
}

/* Every Internal resolution entry names the size it makes at that shape ("1440p (QHD) - 2560 x 1440");
 * called when the shape can have changed. The choice itself stays. */
static void scale_labels_refresh(Launcher *ui)
{
    HWND scale = control(ui, ID_SCALE);
    float aspect;
    int count, selected;
    char label[96];
    if (!scale) return;
    aspect = launcher_aspect(ui);
    count = (int)SendMessageA(scale, CB_GETCOUNT, 0, 0);
    selected = (int)SendMessageA(scale, CB_GETCURSEL, 0, 0);
    SendMessageA(scale, WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < count; ++i) {
        int value = (int)SendMessageA(scale, CB_GETITEMDATA, (WPARAM)i, 0);
        if (value <= 0) continue;               /* Automatic keeps its name */
        mm3_scale_label_aspect((float)value / 1000.f, aspect, mm3_scale_is_listed((float)value / 1000.f), label, sizeof label);
        SendMessageA(scale, CB_DELETESTRING, (WPARAM)i, 0);
        SendMessageA(scale, CB_INSERTSTRING, (WPARAM)i, (LPARAM)label);
        SendMessageA(scale, CB_SETITEMDATA, (WPARAM)i, (LPARAM)value);
    }
    SendMessageA(scale, CB_SETCURSEL, (WPARAM)selected, 0);
    SendMessageA(scale, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(scale, NULL, TRUE);
}

static void populate(Launcher *ui)
{
    char text[64];
    MM3DisplaySettings *s = &ui->display;
    int resolution = s->window_width * 10000 + s->window_height;
    combo_select(control(ui, ID_RESOLUTION), resolution);
    if (combo_value(control(ui, ID_RESOLUTION)) < 0) {
        snprintf(text, sizeof text, "%d x %d", s->window_width, s->window_height);
        combo_item_sorted(control(ui, ID_RESOLUTION), text, resolution);
        combo_select(control(ui, ID_RESOLUTION), resolution);
    }
    combo_select(control(ui, ID_MODE), s->fullscreen);
    { /* A saved screen that is not connected stays chosen, named as such. */
      HWND screen = control(ui, ID_SCREEN);
      int at = SCREEN_MAIN;
      for (int i = (int)SendMessageA(screen, CB_GETCOUNT, 0, 0) - 1; i >= 0; --i)
          if ((int)SendMessageA(screen, CB_GETITEMDATA, i, 0) == SCREEN_MISSING)
              SendMessageA(screen, CB_DELETESTRING, i, 0);
      for (int i = 0; i < ui->screen_count; ++i)
          if (!_stricmp(ui->screens[i].device, s->monitor)) at = i + 1;
      if (at == SCREEN_MAIN && strcmp(s->monitor, "primary")) {
          snprintf(text, sizeof text, "%s (not connected)", s->monitor + 4);
          combo_item(screen, text, SCREEN_MISSING);
          at = SCREEN_MISSING;
      }
      combo_select(screen, at); }
    snprintf(text, sizeof text, "%d", s->fps_limit); SetWindowTextA(control(ui, ID_FPS), text);
    set_checked(ui, ID_VSYNC, s->vsync); set_checked(ui, ID_SHOW_FPS, s->show_fps);
    set_checked(ui, ID_SKIP_LAUNCHER, ui->config.skip_launcher);
    combo_select(control(ui, ID_SCALE), (int)lroundf(s->render_scale * 1000.f));
    if (combo_value(control(ui, ID_SCALE)) < 0) {
        mm3_custom_scale_label(s->render_scale, text, sizeof text);
        combo_item_sorted(control(ui, ID_SCALE), text, (int)lroundf(s->render_scale * 1000.f));
        combo_select(control(ui, ID_SCALE), (int)lroundf(s->render_scale * 1000.f));
    }
    { HWND aspect = control(ui, ID_ASPECT);
      LRESULT at = SendMessageA(aspect, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)s->aspect);
      if (at == CB_ERR) at = SendMessageA(aspect, CB_ADDSTRING, 0, (LPARAM)s->aspect);
      SendMessageA(aspect, CB_SETCURSEL, (WPARAM)at, 0); }
    combo_select(control(ui, ID_MSAA), s->msaa); combo_select(control(ui, ID_ANISO), s->aniso);
    if (combo_value(control(ui, ID_ANISO)) < 0) {
        mm3_aniso_label(s->aniso, text, sizeof text);
        combo_item_sorted(control(ui, ID_ANISO), text, s->aniso);
        combo_select(control(ui, ID_ANISO), s->aniso);
    }
    combo_select(control(ui, ID_DRAW), (int)lroundf(s->draw_distance * 1000.f));
    combo_select(control(ui, ID_VIEW), (int)lroundf(s->view_distance * 1000.f));
    if (combo_value(control(ui, ID_DRAW)) < 0) {
        mm3_custom_label(s->draw_distance, text, sizeof text);
        combo_item_sorted(control(ui, ID_DRAW), text, (int)lroundf(s->draw_distance * 1000.f));
        combo_select(control(ui, ID_DRAW), (int)lroundf(s->draw_distance * 1000.f));
    }
    if (combo_value(control(ui, ID_VIEW)) < 0) {
        mm3_custom_label(s->view_distance, text, sizeof text);
        combo_item_sorted(control(ui, ID_VIEW), text, (int)lroundf(s->view_distance * 1000.f));
        combo_select(control(ui, ID_VIEW), (int)lroundf(s->view_distance * 1000.f));
    }
    combo_select(control(ui, ID_MINIMAP), s->minimap_improved);
    combo_select(control(ui, ID_NIGHT), s->night_light);
    if (combo_value(control(ui, ID_NIGHT)) != s->night_light) { /* a saved value not in the list stays chosen */
        snprintf(text, sizeof text, "%d%%", s->night_light);
        combo_item(control(ui, ID_NIGHT), text, s->night_light);
        combo_select(control(ui, ID_NIGHT), s->night_light);
    }
    set_checked(ui, ID_KEYBOARD, ui->config.option[MM3_LAUNCH_KEYBOARD]);
    set_checked(ui, ID_WHEEL_ENABLED, ui->config.wheel_enabled);
    snprintf(text, sizeof text, "%d", ui->config.wheel_ffb);
    SetWindowTextA(control(ui, ID_WHEEL_FFB), text);
    if (ui->config.wheel_rotation) snprintf(text, sizeof text, "%d", ui->config.wheel_rotation);
    else text[0] = 0;
    SetWindowTextA(control(ui, ID_WHEEL_ROTATION), text);
    SetWindowTextA(control(ui, ID_WHEEL_AXES), ui->config.wheel_axes);
    SetWindowTextA(control(ui, ID_WHEEL_DEVICE), ui->config.wheel_device);
    wheel_fields_enable(ui);
    combo_select(control(ui, ID_PAD_COUNT), ui->config.controller_count);
    combo_select(control(ui, ID_PLAYER1), mm3_launcher_player1_for(ui->config.player1, ui->config.player2));
    combo_select(control(ui, ID_PLAYER2), ui->config.player2);
    for (int i = 1; i < MM3_LAUNCH_OPTION_COUNT; ++i)
        set_checked(ui, ID_OPTION + i, option_inverted(i) ? !ui->config.option[i] : ui->config.option[i]);
    set_checked(ui, ID_ORIGINAL, !ui->config.option[MM3_LAUNCH_IMPROVED]);
    set_checked(ui, ID_XBOX_GAMEPLAY, !ui->config.option[MM3_LAUNCH_GAMEPLAY]);
    mods_enable(ui);
    snprintf(text, sizeof text, "%d", ui->config.fov_degrees); SetWindowTextA(control(ui, ID_FOV), text);
    combo_select(control(ui, ID_AI_LEVEL), ui->config.ai_level);
    combo_select(control(ui, ID_CAMERA_KEY), ui->config.free_camera_key);
    for (int i = 0; i < 2; ++i) { /* a saved value not in the list stays chosen */
        HWND percent = control(ui, i ? ID_OWN_DAMAGE : ID_DAMAGE);
        int value = i ? ui->config.own_damage_percent : ui->config.damage_percent;
        combo_select(percent, value);
        if (combo_value(percent) != value) {
            snprintf(text, sizeof text, "%d%%", value);
            combo_item(percent, text, value);
            combo_select(percent, value);
        }
    }
    snprintf(text, sizeof text, "%d", ui->config.network_port); SetWindowTextA(control(ui, ID_PORT), text);
    SetWindowTextA(control(ui, ID_PEERS), ui->config.peers);
    preset_show(ui);
    bindings_refresh(ui);
}

static int read_integer(Launcher *ui, int id, int low, int high, int *value)
{
    char text[64];
    int number;
    GetWindowTextA(control(ui, id), text, sizeof text);
    number = whole_number(text);        /* the same reading as the slider's, blanks allowed */
    if (number < low || number > high) return 0;
    *value = number;
    return 1;
}
static int read_controls(Launcher *ui, char *error, size_t capacity)
{
    int resolution = combo_value(control(ui, ID_RESOLUTION));
    MM3DisplaySettings *s = &ui->display;
    if (!read_integer(ui, ID_FPS, 1, MM3_FPS_LIMIT_MAX, &s->fps_limit)) {
        if (ui->page != 0) page_show(ui, 0);
        if (!ui->advanced) { ui->advanced = 1; advanced_show(ui); }   /* show the box that is wrong */
        snprintf(error, capacity, "Enter a maximum FPS between 1 and 120."); return 0;
    }
    if (!read_integer(ui, ID_FOV, 0, 110, &ui->config.fov_degrees) ||
        (ui->config.fov_degrees && ui->config.fov_degrees < 60)) {
        snprintf(error, capacity, "Field of view must be 0 (retail) or 60 to 110 degrees."); return 0;
    }
    if (!read_integer(ui, ID_PORT, 1, 65535, &ui->config.network_port)) {
        snprintf(error, capacity, "Enter a network port between 1 and 65535."); return 0;
    }
    ui->config.wheel_enabled = checked(ui, ID_WHEEL_ENABLED);
    if (ui->config.wheel_enabled) {
        char text[64];
        if (!read_integer(ui, ID_WHEEL_FFB, 0, 25, &ui->config.wheel_ffb)) {
            snprintf(error, capacity, "Enter a wheel feedback strength from 0 to 25 percent."); return 0;
        }
        GetWindowTextA(control(ui, ID_WHEEL_ROTATION), text, sizeof text);
        if (!text[strspn(text, " \t")]) ui->config.wheel_rotation = 0;     /* blank: the whole wheel steers */
        else if (!read_integer(ui, ID_WHEEL_ROTATION, 0, 3600, &ui->config.wheel_rotation)) {
            snprintf(error, capacity, "Enter the wheel's rotation from 0 to 3600 degrees, or leave it blank."); return 0;
        }
        GetWindowTextA(control(ui, ID_WHEEL_AXES), text, sizeof text);
        if (!mm3_launcher_config_assign(&ui->config, "MM3_WHEEL_AXES", text)) {
            snprintf(error, capacity, "Enter three different wheel axes from 1 to 255. Use a minus sign to reverse an axis."); return 0;
        }
        GetWindowTextA(control(ui, ID_WHEEL_DEVICE), text, sizeof text);
        if (!mm3_launcher_config_assign(&ui->config, "MM3_WHEEL_DEVICE", text)) {
            snprintf(error, capacity, "Enter a wheel USB ID as VID:PID, or leave it blank for automatic detection."); return 0;
        }
    }
    s->window_width = resolution / 10000; s->window_height = resolution % 10000;
    s->fullscreen = combo_value(control(ui, ID_MODE));
    { int at = combo_value(control(ui, ID_SCREEN));
      if (at >= 1 && at <= ui->screen_count)
          snprintf(s->monitor, sizeof s->monitor, "%s", ui->screens[at - 1].device);
      else if (at != SCREEN_MISSING) strcpy(s->monitor, "primary"); }
    s->vsync = checked(ui, ID_VSYNC); s->show_fps = checked(ui, ID_SHOW_FPS);
    ui->config.skip_launcher = checked(ui, ID_SKIP_LAUNCHER);
    s->render_scale = (float)combo_value(control(ui, ID_SCALE)) / 1000.f;
    GetWindowTextA(control(ui, ID_ASPECT), s->aspect, sizeof s->aspect);
    s->msaa = combo_value(control(ui, ID_MSAA)); s->aniso = combo_value(control(ui, ID_ANISO));
    s->draw_distance = (float)combo_value(control(ui, ID_DRAW)) / 1000.f;
    s->view_distance = (float)combo_value(control(ui, ID_VIEW)) / 1000.f;
    s->minimap_improved = combo_value(control(ui, ID_MINIMAP));
    s->night_light = combo_value(control(ui, ID_NIGHT));
    ui->config.option[MM3_LAUNCH_KEYBOARD] = checked(ui, ID_KEYBOARD);
    ui->config.controller_count = combo_value(control(ui, ID_PAD_COUNT));
    ui->config.player1 = combo_value(control(ui, ID_PLAYER1));
    ui->config.player2 = combo_value(control(ui, ID_PLAYER2));
    ui->config.damage_percent = combo_value(control(ui, ID_DAMAGE));
    ui->config.own_damage_percent = combo_value(control(ui, ID_OWN_DAMAGE));
    ui->config.ai_level = combo_value(control(ui, ID_AI_LEVEL));
    ui->config.free_camera_key = combo_value(control(ui, ID_CAMERA_KEY));
    for (int i = 1; i < MM3_LAUNCH_OPTION_COUNT; ++i)
        ui->config.option[i] = option_inverted(i) ? !checked(ui, ID_OPTION + i) : checked(ui, ID_OPTION + i);
    GetWindowTextA(control(ui, ID_PEERS), ui->config.peers, sizeof ui->config.peers);
    if (!mm3_launcher_config_valid(&ui->config)) {
        snprintf(error, capacity, "Check the controller bindings and peer addresses (host:port, comma separated; up to eight).");
        return 0;
    }
    return 1;
}

static int apply(Launcher *ui)
{
    char error[512];
    const char *failed;
    if (!read_controls(ui, error, sizeof error)) goto fail;
    if (!mm3_display_settings_save(&ui->display, error, sizeof error)) goto fail;
    if (!mm3_launcher_config_save(&ui->config, error, sizeof error)) {
        char detail[512];
        snprintf(detail, sizeof detail, "Display preferences were saved. Launcher preferences could not be saved. %.350s", error);
        snprintf(error, sizeof error, "%s", detail); goto fail;
    }
    failed = mm3_display_settings_apply_environment(&ui->display, 1);
    if (failed) { snprintf(error, sizeof error, "Cannot apply display setting %s.", failed); goto fail; }
    if (!mm3_launcher_config_apply(&ui->config, error, sizeof error)) goto fail;
    return 1;
fail:
    SetWindowTextA(control(ui, ID_STATUS), error);
    MessageBoxA(ui->window, error, "Preferences could not be applied", MB_OK | MB_ICONERROR);
    return 0;
}

static void settings_controls(Launcher *ui)
{
    HWND c;
    char name[64];
    c = combo(ui, 0, ID_RESOLUTION, "Window size", 42, 98, 150);
    for (int i = 0; i < MM3_CHOICE_COUNT(mm3_window_sizes); ++i) {
        mm3_window_label(mm3_window_sizes[i][0], mm3_window_sizes[i][1], name, sizeof name);
        combo_item(c, name, mm3_window_sizes[i][0] * 10000 + mm3_window_sizes[i][1]);
    }
    c = combo(ui, 0, ID_MODE, "Window mode", 212, 98, 150);
    for (int i = 0; i < 2; ++i) combo_item(c, mm3_mode_names[i], i);
    c = combo(ui, 0, ID_SCREEN, "Screen", 382, 98, 264);
    combo_item(c, "Windows main display", SCREEN_MAIN);
    screens_find(ui);
    for (int i = 0; i < ui->screen_count; ++i) {      /* a laptop's own 1366 x 768 must be there to pick */
        HWND sizes = control(ui, ID_RESOLUTION);
        int key = ui->screens[i].width * 10000 + ui->screens[i].height, listed = 0, items = (int)SendMessageA(sizes, CB_GETCOUNT, 0, 0);
        for (int j = 0; j < items; ++j)
            if ((int)SendMessageA(sizes, CB_GETITEMDATA, (WPARAM)j, 0) == key) listed = 1;
        if (!listed && ui->screens[i].width >= 640 && ui->screens[i].height >= 480) {
            snprintf(name, sizeof name, "%d x %d", ui->screens[i].width, ui->screens[i].height);
            combo_item_sorted(sizes, name, key);
        }
    }
    for (int i = 0; i < ui->screen_count; ++i) {
        snprintf(name, sizeof name, "Screen %d: %d x %d%s", ui->screens[i].number,
                 ui->screens[i].width, ui->screens[i].height, ui->screens[i].primary ? " (main)" : "");
        combo_item(c, name, i + 1);
    }
    c = combo(ui, 0, ID_ASPECT, "Aspect ratio", 666, 98, 150);
    for (int i = 0; i < (int)(sizeof mm3_aspect_choices / sizeof mm3_aspect_choices[0]); ++i)
        SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)mm3_aspect_choices[i]);
    /* Graphics quality: one slider of four levels; Advanced shows the values it sets. */
    add(ui, 0, "STATIC", "", 0, ID_PRESET_NAME, 42, 166, 506, 24);
    c = add(ui, 0, TRACKBAR_CLASSA, "", TBS_HORZ | TBS_AUTOTICKS | TBS_BOTTOM | WS_TABSTOP, ID_PRESET, 42, 190, 506, 32);
    SendMessageA(c, TBM_SETRANGE, TRUE, MAKELPARAM(0, PRESET_COUNT - 1));   /* four levels, then Custom */
    SendMessageA(c, TBM_SETPAGESIZE, 0, 1);
    for (int stop = 0; stop < PRESET_COUNT; ++stop)   /* under the stops: ends flush, the middle ones centred */
        add(ui, 0, "STATIC", preset_labels[(stop + 1) % PRESET_COUNT],
            stop == 0 ? SS_LEFT : stop == PRESET_COUNT - 1 ? SS_RIGHT : SS_CENTER, -1,
            stop == 0 ? 42 : stop == PRESET_COUNT - 1 ? 448 : 54 + stop * 482 / (PRESET_COUNT - 1) - 50, 222, 100, 22);
    push_button(ui, 0, "Advanced settings", ID_ADVANCED, 578, 190, 238, 32);
    ui->adding_advanced = 2;
    add(ui, 0, "STATIC", "", SS_NOPREFIX, ID_PRESET_SUMMARY, 42, 256, 774, 100);
    ui->adding_advanced = 1;
    label(ui, 0, "Maximum FPS (1-120, engine limit)", 42, 252, 260);
    c = add(ui, 0, "COMBOBOX", "", CBS_DROPDOWN | WS_TABSTOP, ID_FPS, 42, 276, 110, 160);
    for (int i = 0; i < MM3_CHOICE_COUNT(mm3_fps_choices); ++i) {
        mm3_fps_label(mm3_fps_choices[i], name, sizeof name);
        combo_item(c, name, mm3_fps_choices[i]);
    }
    c = combo(ui, 0, ID_SCALE, "Internal resolution", 310, 252, 238);
    for (int i = 0; i < MM3_CHOICE_COUNT(mm3_scale_choices); ++i) {
        mm3_scale_label(mm3_scale_choices[i], name, sizeof name);
        combo_item(c, name, (int)lroundf(mm3_scale_choices[i] * 1000.f));
    }
    c = combo(ui, 0, ID_MSAA, "Anti-aliasing", 578, 252, 238);
    for (int i = 0; i < MM3_CHOICE_COUNT(mm3_msaa_choices); ++i) {
        mm3_msaa_label(mm3_msaa_choices[i], name, sizeof name);
        combo_item(c, name, mm3_msaa_choices[i]);
    }
    c = combo(ui, 0, ID_ANISO, "Texture filtering", 42, 316, 238);
    for (int i = 0; i < MM3_CHOICE_COUNT(mm3_aniso_choices); ++i) {
        mm3_aniso_label(mm3_aniso_choices[i], name, sizeof name);
        combo_item(c, name, mm3_aniso_choices[i]);
    }
    for (int view = 0; view < 2; ++view) {
        c = combo(ui, 0, view ? ID_VIEW : ID_DRAW, view ? "Building view distance" : "Object detail distance",
                  view ? 578 : 310, 316, 238);
        for (int i = 0; i < MM3_CHOICE_COUNT(mm3_distance_choices); ++i) {
            mm3_distance_label(mm3_distance_choices[i], name, sizeof name);
            combo_item(c, name, (int)lroundf(mm3_distance_choices[i] * 1000.f));
        }
    }
    ui->adding_advanced = 0;
    c = combo(ui, 0, ID_MINIMAP, "Minimap style", 42, 380, 238);
    for (int i = 0; i < 2; ++i) combo_item(c, mm3_minimap_names[i], i);
    check(ui, 0, ID_VSYNC, "VSync", 310, 406, 238);
    check(ui, 0, ID_SHOW_FPS, "Show FPS in window title", 578, 406, 238);
    check(ui, 0, ID_OPTION + MM3_LAUNCH_DSP, mm3_launcher_options[MM3_LAUNCH_DSP].label, 42, 446, 390);
    EnableWindow(control(ui, ID_OPTION + MM3_LAUNCH_DSP), MM3_LAUNCHER_AUDIO);
    check(ui, 0, ID_OPTION + MM3_LAUNCH_HRTF, mm3_launcher_options[MM3_LAUNCH_HRTF].label, 440, 446, 376);
    check(ui, 0, ID_OPTION + MM3_LAUNCH_NETWORK, "Enable System Link", 42, 486, 230);
    EnableWindow(control(ui, ID_OPTION + MM3_LAUNCH_NETWORK), MM3_LAUNCHER_NETWORK);
    label(ui, 0, "Local UDP port", 310, 486, 145);
    add(ui, 0, "EDIT", "3075", WS_BORDER | ES_NUMBER | WS_TABSTOP, ID_PORT, 455, 483, 100, 25);
    label(ui, 0, "Peers (host:port, comma separated)", 42, 520, 774);
    add(ui, 0, "EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, ID_PEERS, 42, 544, 774, 26);
    SendMessageA(control(ui, ID_PEERS), EM_SETLIMITTEXT, 511, 0);
    EnableWindow(control(ui, ID_PORT), MM3_LAUNCHER_NETWORK);
    EnableWindow(control(ui, ID_PEERS), MM3_LAUNCHER_NETWORK);
    label(ui, 0, MM3_LAUNCHER_NETWORK ? "Copies on one PC need separate ports and saves. Xbox Live sign-in is separate." : "System Link controls will be enabled when networking is installed.", 42, 576, 774);
}

static void controls_controls(Launcher *ui)
{
    HWND c;
    check(ui, 1, ID_KEYBOARD, "Enable keyboard controls", 42, 94, 774);
    c = combo(ui, 1, ID_PLAYER1, "Player 1 plays with", 42, 130, 345);
    for (int i = 0; i < MM3_LAUNCHER_PLAYER1_CHOICES; ++i) combo_item(c, mm3_launcher_player_names[0][i], i);
    c = combo(ui, 1, ID_PLAYER2, "Player 2 plays with", 42, 186, 165);
    for (int i = 0; i < MM3_LAUNCHER_PLAYER2_CHOICES; ++i) combo_item(c, mm3_launcher_player_names[1][i], i);
    c = combo(ui, 1, ID_PAD_COUNT, "Controllers in game", 222, 186, 165);
    combo_item(c, "Automatic", 0);
    for (int i = 1; i <= 4; ++i) { char text[16]; snprintf(text, sizeof text, "%d", i); combo_item(c, text, i); }
    add(ui, 1, "STATIC", "Detecting controllers...", 0, ID_PAD_STATUS, 417, 130, 399, 92);
    add(ui, 1, "STATIC", "", 0, ID_PAD_HINT, 42, 242, 345, 48);
    c = combo(ui, 1, ID_GROUP, "Bindings", 42, 296, 345);
    combo_item(c, "Controller buttons (all four players)", 0);
    combo_item(c, "Keyboard Xbox buttons", 1); combo_item(c, "Keyboard driving shortcuts", 2);
    combo_item(c, "Keyboard 2 Xbox buttons (left half)", 3);
    combo_item(c, "Keyboard 2 driving shortcuts (left half)", 4);
    combo_item(c, "Racing wheel buttons (player 1)", GROUP_WHEEL);
    combo_select(c, 0);
    add(ui, 1, "LISTBOX", "", LBS_NOTIFY | WS_BORDER | WS_VSCROLL | WS_TABSTOP,
         ID_BINDINGS, 42, 356, 345, 202);
    add(ui, 1, "STATIC", "", 0, ID_BIND_LABEL, 417, 229, 399, 48);
    c = combo(ui, 1, ID_SOURCE, "Controller source", 417, 285, 399);
    for (int i = 0; i < MM3_LAUNCHER_PAD_SOURCES; ++i) combo_item(c, mm3_launcher_pad_sources[i], i);
    c = combo(ui, 1, ID_PAD_PORT, "Controller to use for capture", 417, 350, 399);
    for (int i = 0; i < 4; ++i) { char text[32]; snprintf(text, sizeof text, "Controller %d", i + 1); combo_item(c, text, i); }
    combo_select(c, 0);
    push_button(ui, 1, "Capture controller button", ID_CAPTURE, 417, 414, 399, 32);
    push_button(ui, 1, "Clear selected binding", ID_UNBIND, 417, 458, 399, 30);
    add(ui, 1, "STATIC", "Select an action to bind. Escape cancels capture.", 0, -1, 42, 568, 345, 40);
    check(ui, 1, ID_WHEEL_ENABLED, "Enable racing wheel for player 1", 417, 510, 399);
    label(ui, 1, "Feedback %", 417, 543, 84);
    label(ui, 1, "Rotation", 509, 543, 84);
    label(ui, 1, "Wheel axes", 601, 543, 100);
    label(ui, 1, "USB ID", 709, 543, 107);
    c = add(ui, 1, "EDIT", "", ES_AUTOHSCROLL | ES_NUMBER | WS_TABSTOP, ID_WHEEL_FFB, 417, 568, 84, 28);
    SendMessageA(c, EM_SETLIMITTEXT, 8, 0);
    c = add(ui, 1, "EDIT", "", ES_AUTOHSCROLL | ES_NUMBER | WS_TABSTOP, ID_WHEEL_ROTATION, 509, 568, 84, 28);
    SendMessageA(c, EM_SETLIMITTEXT, 8, 0);
    SendMessageW(c, EM_SETCUEBANNER, 0, (LPARAM)L"Full");
    c = add(ui, 1, "EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, ID_WHEEL_AXES, 601, 568, 100, 28);
    SendMessageA(c, EM_SETLIMITTEXT, 48, 0);
    c = add(ui, 1, "EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, ID_WHEEL_DEVICE, 709, 568, 107, 28);
    SendMessageA(c, EM_SETLIMITTEXT, 48, 0);
    SendMessageW(c, EM_SETCUEBANNER, 0, (LPARAM)L"Automatic");
}
typedef struct OptionColumn { int x, width; const char *title, *subtitle; int options[11]; } OptionColumn;
/* A mods tab's columns of options (0 ends a column, -1 starts its subtitle). */
static void option_columns(Launcher *ui, int page, const OptionColumn *columns, int count)
{
    for (int c = 0; c < count; ++c) {
        int y = 164;
        HWND title = add(ui, page, "STATIC", columns[c].title, 0, -1, columns[c].x, y, columns[c].width, 26);
        SendMessageA(title, WM_SETFONT, (WPARAM)ui->section, TRUE);
        for (int i = 0; i < 11 && columns[c].options[i]; ++i, y += 34) {
            int option = columns[c].options[i];
            if (option < 0) {
                title = add(ui, page, "STATIC", columns[c].subtitle, 0, -1, columns[c].x, y + 40, columns[c].width, 26);
                SendMessageA(title, WM_SETFONT, (WPARAM)ui->section, TRUE);
                y += 6;
                continue;
            }
            check(ui, page, ID_OPTION + option, option_caption(option), columns[c].x, y + 32, columns[c].width);
        }
    }
}

/* The Visual + audio mods tab: the Original or the Improved look first, then
 * three columns. The first keeps the player's choices in both looks; the
 * others are greyed out in the Original look (and as on the Xbox in game,
 * mm3_launcher_config_apply). Nothing on this tab changes the gameplay. */
static void look_controls(Launcher *ui)
{
    static const OptionColumn columns[] = {
        {42, 240, "Graphics and audio", NULL, {MM3_LAUNCH_WIDESCREEN, MM3_LAUNCH_SKY, MM3_LAUNCH_NATIVE_FOG, MM3_LAUNCH_PAINT_SOFT,
            MM3_LAUNCH_VULKAN, MM3_LAUNCH_NO_GPU_WAIT, MM3_LAUNCH_PRELOAD_SHADERS, MM3_LAUNCH_STUTTER_LOG, 0}},
        {300, 250, "Improved visuals", NULL, {MM3_LAUNCH_DISTANCE, MM3_LAUNCH_CAR_LIGHT, MM3_LAUNCH_LAMP_LIGHT,
            MM3_LAUNCH_WORLD_LIGHT, MM3_LAUNCH_EXHAUST, 0}},
        {560, 260, "Menus and HUD", NULL, {MM3_LAUNCH_LOADING, MM3_LAUNCH_GRAPHICS_MENU, MM3_LAUNCH_QUIT,
            MM3_LAUNCH_SKIP_INTRO, MM3_LAUNCH_DLC_INFO, MM3_LAUNCH_NORTH_MARKER, MM3_LAUNCH_DIGITAL, 0}}
    };
    static const int nights[] = {10, 15, 20, MM3_NIGHT_LIGHT_DEFAULT, 35, 50, 75, 100};
    HWND c;
    check(ui, 2, ID_ORIGINAL, "Original look", 42, 92, 240);
    check(ui, 2, ID_OPTION + MM3_LAUNCH_IMPROVED, mm3_launcher_options[MM3_LAUNCH_IMPROVED].label, 300, 92, 250);
    label(ui, 2, "Both looks keep the PC's graphics and audio upgrades. Nothing here changes gameplay.", 42, 122, 774);
    option_columns(ui, 2, columns, (int)(sizeof columns / sizeof columns[0]));
    c = combo(ui, 2, ID_NIGHT, "Night brightness", 300, 404, 250);
    for (int i = 0; i < (int)(sizeof nights / sizeof nights[0]); ++i) {
        char name[32];
        snprintf(name, sizeof name, "%d%%%s", nights[i], nights[i] == MM3_NIGHT_LIGHT_DEFAULT ? " (default)" :
                 nights[i] == 100 ? " (Xbox night)" : "");
        combo_item(c, name, nights[i]);
    }
    label(ui, 2, "Field of view: 0 = retail, or 60-110", 42, 546, 240);
    add(ui, 2, "EDIT", "0", ES_NUMBER | WS_TABSTOP, ID_FOV, 42, 570, 77, 26);
    label(ui, 2, "Preferences apply when Play starts the game. F10 opens display settings in game.", 145, 573, 680);
}

/* The Gameplay mods tab: Xbox or Modded gameplay first, then every option
 * that changes how the game plays, greyed out with Xbox gameplay (and as on
 * the Xbox in game, mm3_launcher_config_apply). */
static void gameplay_controls(Launcher *ui)
{
    static const OptionColumn columns[] = {
        {42, 240, "Driving", "Developer tools", {MM3_LAUNCH_DRAFTING, MM3_LAUNCH_ROLL_GUARD, MM3_LAUNCH_TREES, -1,
            MM3_LAUNCH_DEV_TOOLS, MM3_LAUNCH_DEV_HUD, MM3_LAUNCH_DEBUG_MENU, MM3_LAUNCH_CAMERAS, MM3_LAUNCH_E3, 0}},
        {300, 250, "Races and cars", NULL, {MM3_LAUNCH_CIRCUITS, MM3_LAUNCH_EXTRA_CARS, MM3_LAUNCH_AI_ALL_CARS,
            MM3_LAUNCH_SAME_CAR, MM3_LAUNCH_AI_DETAIL, MM3_LAUNCH_UNLOCK, MM3_LAUNCH_PAINTS, MM3_LAUNCH_RACES, 0}},
        {560, 260, "Navigation", NULL, {MM3_LAUNCH_ROUTE_NAVIGATION, MM3_LAUNCH_RACE_ARROW, 0}}
    };
    static const int damage[] = {0, 25, 50, 75, 100, 150, 200, 300};
    HWND fixed, c;
    check(ui, 3, ID_XBOX_GAMEPLAY, "Xbox gameplay", 42, 92, 240);
    check(ui, 3, ID_OPTION + MM3_LAUNCH_GAMEPLAY, mm3_launcher_options[MM3_LAUNCH_GAMEPLAY].label, 300, 92, 250);
    label(ui, 3, "Xbox gameplay plays as the Xbox game did. Modded gameplay uses the mods ticked below.", 42, 122, 774);
    option_columns(ui, 3, columns, (int)(sizeof columns / sizeof columns[0]));
    fixed = add(ui, 3, "STATIC", "Camera", 0, -1, 300, 466, 250, 26);
    SendMessageA(fixed, WM_SETFONT, (WPARAM)ui->section, TRUE);
    check(ui, 3, ID_OPTION + MM3_LAUNCH_FREE_CAMERA, option_caption(MM3_LAUNCH_FREE_CAMERA), 300, 494, 250);
    /* Camera sits below the eight Races and cars rows; Photo mode has its own group under Difficulty. */
    c = combo(ui, 3, ID_CAMERA_KEY, "Free camera key", 300, 520, 250);
    for (int i = 0; i < MM3_LAUNCHER_CAMERA_KEYS; ++i) {
        char name[32];
        snprintf(name, sizeof name, "%s%s", mm3_launcher_camera_key_names[i],
                 mm3_launcher_camera_keys[i] == 0x77 ? " (default)" : "");
        combo_item(c, name, mm3_launcher_camera_keys[i]);
    }
    fixed = add(ui, 3, "STATIC", "Photos", 0, -1, 560, 474, 260, 26); SendMessageA(fixed, WM_SETFONT, (WPARAM)ui->section, TRUE);
    check(ui, 3, ID_OPTION + MM3_LAUNCH_PHOTO_MODE, option_caption(MM3_LAUNCH_PHOTO_MODE), 560, 502, 260);
    label(ui, 3, "F2 pause, F8 fly, F3 photo, F4 HUD", 560, 530, 260);
    fixed = add(ui, 3, "STATIC", "Difficulty", 0, -1, 560, 270, 260, 26);
    SendMessageA(fixed, WM_SETFONT, (WPARAM)ui->section, TRUE);
    c = combo(ui, 3, ID_DAMAGE, "Damage Dealt", 560, 300, 260);
    for (int i = 0; i < (int)(sizeof damage / sizeof damage[0]); ++i) {
        char name[32];
        if (damage[i]) snprintf(name, sizeof name, "%d%%%s", damage[i], damage[i] == 100 ? " (Xbox)" : "");
        else snprintf(name, sizeof name, "No damage");
        combo_item(c, name, damage[i]);
    }
    c = combo(ui, 3, ID_OWN_DAMAGE, "Damage Received", 560, 356, 260);
    for (int i = 0; i < (int)(sizeof damage / sizeof damage[0]); ++i) {
        char name[32];
        if (damage[i]) snprintf(name, sizeof name, "%d%%%s", damage[i], damage[i] == 100 ? " (Xbox)" : "");
        else snprintf(name, sizeof name, "Invulnerable");
        combo_item(c, name, damage[i]);
    }
    c = combo(ui, 3, ID_AI_LEVEL, "Opponents' difficulty", 560, 412, 260);
    for (int i = 0; i <= 9; ++i) {
        char name[32];
        snprintf(name, sizeof name, "%d%s", i, i == 0 ? " (easiest)" : i == 5 ? " (Xbox)" : i == 9 ? " (hardest)" : "");
        combo_item(c, name, i);
    }
    fixed = check(ui, 3, ID_REQUIRED, "Collision repair (always on)", 42, 532, 240);
    SendMessageA(fixed, BM_SETCHECK, BST_CHECKED, 0); EnableWindow(fixed, FALSE);
    label(ui, 3, "The port's fixes that restore Xbox behaviour, such as car damage at 60 fps, are always on.", 42, 573, 774);
}

/* Grey out each mod while its tab's Xbox choice is selected (Original look,
 * Xbox gameplay), and the Settings that choice fixes at the Xbox's:
 * distances with the Original look, the minimap (a new look that also shows
 * more of the map at speed) with either. */
static void mods_enable(Launcher *ui)
{
    int improved = checked(ui, ID_OPTION + MM3_LAUNCH_IMPROVED);
    int modded = checked(ui, ID_OPTION + MM3_LAUNCH_GAMEPLAY);
    for (int i = 1; i < MM3_LAUNCH_OPTION_COUNT; ++i) {
        int master = mm3_launcher_option_master(i);
        if (master >= 0) EnableWindow(control(ui, ID_OPTION + i), checked(ui, ID_OPTION + master));
    }
    EnableWindow(control(ui, ID_DRAW), improved);
    EnableWindow(control(ui, ID_VIEW), improved);
    /* The Vulkan window opens on the main display whatever Screen says (RECOMP_MONITOR is read by the Win32
     * window only), so the box is greyed with it. */
    EnableWindow(control(ui, ID_SCREEN), !checked(ui, ID_OPTION + MM3_LAUNCH_VULKAN));
    EnableWindow(control(ui, ID_MINIMAP), improved && modded);
    EnableWindow(control(ui, ID_NIGHT), improved && checked(ui, ID_OPTION + MM3_LAUNCH_WORLD_LIGHT));
    EnableWindow(control(ui, ID_DAMAGE), modded);
    EnableWindow(control(ui, ID_OWN_DAMAGE), modded);
    EnableWindow(control(ui, ID_AI_LEVEL), modded);
    EnableWindow(control(ui, ID_CAMERA_KEY), modded && checked(ui, ID_OPTION + MM3_LAUNCH_FREE_CAMERA));
}

static int pad_source(const XINPUT_GAMEPAD *pad)
{
    static const WORD bits[14] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X,
        XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
        XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_LEFT_THUMB,
        XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN,
        XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT};
    for (int i = 0; i < 14; ++i) if (pad->wButtons & bits[i]) return i;
    if (pad->bLeftTrigger > 85) return 14;
    if (pad->bRightTrigger > 85) return 15;
    return -1;
}
static void pad_navigation(Launcher *ui, WORD pressed)
{
    HWND focus = GetFocus();
    char kind[32] = "";
    GetClassNameA(focus, kind, sizeof kind);
    if (!_stricmp(kind, "EDIT") && GetParent(focus)) {       /* the typing part of the FPS box: the box is meant */
        char parent_kind[32] = "";
        GetClassNameA(GetParent(focus), parent_kind, sizeof parent_kind);
        if (!_stricmp(parent_kind, "COMBOBOX")) { focus = GetParent(focus); strcpy(kind, "COMBOBOX"); }
    }
    if (pressed & XINPUT_GAMEPAD_START) { SendMessageA(ui->window, WM_COMMAND, IDOK, 0); return; }
    if (pressed & XINPUT_GAMEPAD_B) { SendMessageA(ui->window, WM_COMMAND, IDCANCEL, 0); return; }
    if (pressed & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER)) {
        int direction = pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER ? 1 : -1;
        page_show(ui, (ui->page + direction + LAUNCHER_PAGES) % LAUNCHER_PAGES); SetFocus(ui->tabs); return;
    }
    if (pressed & (XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT)) {
        if (!_stricmp(kind, "COMBOBOX")) {
            int count = (int)SendMessageA(focus, CB_GETCOUNT, 0, 0);
            int at = (int)SendMessageA(focus, CB_GETCURSEL, 0, 0);
            at += pressed & XINPUT_GAMEPAD_DPAD_RIGHT ? 1 : -1;
            if (count > 0) SendMessageA(focus, CB_SETCURSEL, (at + count) % count, 0);
            SendMessageA(ui->window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(focus), CBN_SELCHANGE), (LPARAM)focus);
        } else if (!_stricmp(kind, "msctls_trackbar32")) {       /* the graphics-quality slider */
            int at = (int)SendMessageA(focus, TBM_GETPOS, 0, 0) + (pressed & XINPUT_GAMEPAD_DPAD_RIGHT ? 1 : -1);
            if (at >= (int)SendMessageA(focus, TBM_GETRANGEMIN, 0, 0) && at <= (int)SendMessageA(focus, TBM_GETRANGEMAX, 0, 0)) {
                SendMessageA(focus, TBM_SETPOS, TRUE, at);
                SendMessageA(ui->window, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, at), (LPARAM)focus);
            }
        }
    }
    if (pressed & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN)) {
        int previous = (pressed & XINPUT_GAMEPAD_DPAD_UP) != 0;
        if (!_stricmp(kind, "LISTBOX")) {
            int count = (int)SendMessageA(focus, LB_GETCOUNT, 0, 0);
            int at = (int)SendMessageA(focus, LB_GETCURSEL, 0, 0) + (previous ? -1 : 1);
            if (at >= 0 && at < count) {
                SendMessageA(focus, LB_SETCURSEL, at, 0); binding_detail(ui); help_show(ui, ID_BINDINGS);
            } else SetFocus(GetNextDlgTabItem(ui->window, focus, previous));
        } else SetFocus(GetNextDlgTabItem(ui->window, focus, previous));
    }
    if (pressed & XINPUT_GAMEPAD_A) {
        if (!_stricmp(kind, "BUTTON")) SendMessageA(focus, BM_CLICK, 0, 0);
        else if (!_stricmp(kind, "COMBOBOX")) SendMessageA(focus, CB_SHOWDROPDOWN, !SendMessageA(focus, CB_GETDROPPEDSTATE, 0, 0), 0);
    }
}
static void pad_activity(const XINPUT_GAMEPAD *pad, char *text, size_t capacity)
{
    const char *parts[5];
    int count = 0, source = pad_source(pad);
    size_t at = 0;
    if (source >= 0 && source < 14) parts[count++] = mm3_launcher_pad_sources[source];
    if (pad->bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) parts[count++] = "LT";
    if (pad->bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) parts[count++] = "RT";
    if (abs((int)pad->sThumbLX) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE ||
        abs((int)pad->sThumbLY) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)
        parts[count++] = "Left stick";
    if (abs((int)pad->sThumbRX) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE ||
        abs((int)pad->sThumbRY) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE)
        parts[count++] = "Right stick";
    text[0] = 0;
    for (int i = 0; i < count; ++i)
        at += (size_t)snprintf(text + at, capacity - at, "%s%s%s",
            i ? ", " : " (", parts[i], i == count - 1 ? ")" : "");
}

static void status_text(HWND window, const char *text)
{
    char previous[512];
    GetWindowTextA(window, previous, sizeof previous);
    if (strcmp(previous, text)) SetWindowTextA(window, text);
}

/* Windows lets a window come to the front only for the foreground process
 * or the one that had the last keyboard or mouse input. Play pressed with a
 * controller leaves no such input, and the launcher's window closes before
 * the game opens its own, so the game window could open without the focus -
 * and Steam Input keeps a controller on its desktop setup until the game
 * window has it. While the launcher is still in front, a thread waits for the
 * game window and brings it forward. */
static BOOL CALLBACK game_window_found(HWND window, LPARAM param)
{
    DWORD pid;
    char name[80];
    GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId() && GetClassNameA(window, name, sizeof name) &&
        !strcmp(name, "XboxRecompFramebuffer") && IsWindowVisible(window)) {
        *(HWND *)param = window;
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI game_window_forward(LPVOID unused)
{
    HWND game = NULL;
    (void)unused;
    for (int wait = 0; !game && wait < 1200; ++wait) {   /* up to two minutes */
        EnumWindows(game_window_found, (LPARAM)&game);
        if (!game) Sleep(100);
    }
    for (int attempt = 0; game && attempt < 20 && GetForegroundWindow() != game; ++attempt) {
        HWND front = GetForegroundWindow();
        DWORD front_thread = front ? GetWindowThreadProcessId(front, NULL) : 0;
        DWORD self = GetCurrentThreadId();
        BOOL attached = front_thread && front_thread != self && AttachThreadInput(self, front_thread, TRUE);
        if (IsIconic(game)) ShowWindow(game, SW_RESTORE);
        BringWindowToTop(game);
        SetForegroundWindow(game);
        if (attached) AttachThreadInput(self, front_thread, FALSE);
        if (GetForegroundWindow() != game) Sleep(100);
        else fprintf(stderr, "[MM3_LAUNCHER] game window brought to the front (attempt %d)\n", attempt + 1);
    }
    if (game && GetForegroundWindow() != game)
        fprintf(stderr, "[MM3_LAUNCHER] could not bring the game window to the front\n");
    return 0;
}

static void game_window_follow(void)
{
    HANDLE thread;
    AllowSetForegroundWindow(GetCurrentProcessId());
    thread = CreateThread(NULL, 0, game_window_forward, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
}

/* Wheel buttons through WinMM, which numbers a DirectInput wheel's buttons as
 * the game's SDL does (its log names each press: [WHEEL] Button N pressed).
 * A button counts when it goes down after capture started, so a switch that is
 * always held does not block capture.
 * shortcut: listens to every joystick, not only the wheel the game will pick;
 * filter by the USB ID field if a second joystick's presses get in the way. */
static int wheel_buttons_poll(Launcher *ui, int bind)
{
    UINT devices = joyGetNumDevs();
    int pressed = 0;
    for (UINT id = 0; id < devices && id < 16; ++id) {
        JOYINFOEX info;
        DWORD down;
        memset(&info, 0, sizeof info);
        info.dwSize = sizeof info;
        info.dwFlags = JOY_RETURNBUTTONS;
        down = joyGetPosEx(id, &info) == JOYERR_NOERROR ? info.dwButtons : 0;
        for (int button = 0; bind && !pressed && button < 32; ++button)
            if ((down & ~ui->wheel_previous[id]) & (1u << button)) pressed = button + 1;
        ui->wheel_previous[id] = down;
    }
    if (pressed) binding_set(ui, pressed);
    return pressed;
}

static void poll_pads(Launcher *ui)
{
    char text[512] = "", summary[128], hint[160];
    size_t at = 0;
    int count = 0, highest_port = 0;
    int capture_port = combo_value(control(ui, ID_PAD_PORT));
    ULONGLONG now = GetTickCount64();
    if (ui->capture && ui->group == GROUP_WHEEL && GetForegroundWindow() == ui->window)
        wheel_buttons_poll(ui, 1);
    if (!ui->device_poll_time || now - ui->device_poll_time >= 1000) {
        ui->dualsense_count = mm3_dualsense_connected();
        ui->device_poll_time = now;
    }
    for (int i = 0; i < 4; ++i) {
        XINPUT_STATE state;
        int connected = XInputGetState((DWORD)i, &state) == ERROR_SUCCESS;
        char buttons[96] = "";
        WORD pressed = connected && ui->pad_seen[i] ? state.Gamepad.wButtons & (WORD)~ui->previous_pad[i] : 0;
        if (connected) {
            int source = pad_source(&state.Gamepad);
            ++count; highest_port = i + 1;
            pad_activity(&state.Gamepad, buttons, sizeof buttons);
            if (ui->capture && ui->group == 0 && i == capture_port && GetForegroundWindow() == ui->window) {
                if (source < 0) ui->capture_armed = 1;
                else if (ui->capture_armed) binding_set(ui, source);
            } else if (!ui->capture && GetForegroundWindow() == ui->window)
                pad_navigation(ui, pressed);
        }
        ui->previous_pad[i] = connected ? state.Gamepad.wButtons : 0;
        ui->pad_seen[i] = connected;
        at += (size_t)snprintf(text + at, sizeof text - at, "P%d: %s%s%s", i + 1,
            connected ? "connected" : "not connected", buttons, i == 3 ? "" : "\r\n");
    }
    if (!count) {
        if (ui->dualsense_count) {
            snprintf(summary, sizeof summary, "DualSense connected. XInput needed for play (see Controls).");
            snprintf(hint, sizeof hint, "DualSense found. Enable Steam Input\r\nfor this game (see Play_game.txt).");
        } else if (checked(ui, ID_WHEEL_ENABLED)) {
            /* DirectInput wheels are not XInput: only the game looks for them (#53). */
            snprintf(summary, sizeof summary, "No XInput controller. The game looks for the racing wheel at start.");
            snprintf(hint, sizeof hint, "No XInput pad. Wheels are not listed here:\r\nthe game finds the wheel when it starts.");
        } else {
            snprintf(summary, sizeof summary, "No controller detected (XInput). Check Controls.");
            snprintf(hint, sizeof hint, "No XInput controller detected.\r\nConnect/pair it or use XInput mode.");
        }
    } else {
        snprintf(summary, sizeof summary, "%s detected: %d connected. Test sticks/triggers in Controls.",
            count == 1 ? "Controller" : "Controllers", count);
        if (combo_value(control(ui, ID_PAD_COUNT)) && highest_port > combo_value(control(ui, ID_PAD_COUNT)))
            snprintf(hint, sizeof hint, "P%d detected outside enabled game ports.\r\nSet Controllers in game to %d to use it.", highest_port, highest_port);
        else snprintf(hint, sizeof hint, "%d connected. Move a stick or squeeze a trigger to test.", count);
    }
    status_text(control(ui, ID_PAD_STATUS), text);
    status_text(control(ui, ID_PAD_SUMMARY), summary);
    status_text(control(ui, ID_PAD_HINT), hint);
}

/* ---- Look: header band, buttons, tick boxes ----------------------------- */

static int scaled(const Launcher *ui, int value) { return (int)lroundf((float)value * ui->scale); }

/* The header band as one bitmap: a solid dark blue (so the text on it needs no background of
 * its own), the game's logo scaled to fit (averaging source pixels, premultiplied alpha), and a
 * gold line along its foot. Without a logo (MM3_LOGO_WIDTH 0) the band is just the colour. */
static void banner_make(Launcher *ui)
{
    int width = scaled(ui, LAUNCHER_WIDTH), band = scaled(ui, 80), line = scaled(ui, 3);
    int rows, y;
    BITMAPINFO info;
    unsigned char *pixels = NULL;
    if (line < 2) line = 2;
    rows = band + line;
    memset(&info, 0, sizeof info);
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -rows;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    ui->band_brush = CreateSolidBrush(COLOR_BAND);
    ui->card_brush = CreateSolidBrush(COLOR_CARD);
    ui->band_height = rows;
    ui->banner = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    if (!ui->banner || !pixels) { ui->banner = NULL; return; }
    for (y = 0; y < rows; ++y) {
        COLORREF colour = y < band ? COLOR_BAND : COLOR_GOLD;
        unsigned char *row = pixels + (size_t)y * width * 4;
        for (int x = 0; x < width; ++x, row += 4) {
            row[0] = GetBValue(colour); row[1] = GetGValue(colour); row[2] = GetRValue(colour); row[3] = 255;
        }
    }
    const int logo_wide = MM3_LOGO_WIDTH, logo_high = MM3_LOGO_HEIGHT;   /* 0 x 0 without the game's logo */
    if (logo_wide > 0 && logo_high > 0) {
        int high = scaled(ui, 60), wide = high * logo_wide / logo_high;
        int left = scaled(ui, 22), top = (band - high) / 2;
        for (int dy = 0; dy < high; ++dy) {
            int sy0 = dy * MM3_LOGO_HEIGHT / high, sy1 = (dy + 1) * MM3_LOGO_HEIGHT / high;
            if (sy1 <= sy0) sy1 = sy0 + 1;
            for (int dx = 0; dx < wide; ++dx) {
                int sx0 = dx * MM3_LOGO_WIDTH / wide, sx1 = (dx + 1) * MM3_LOGO_WIDTH / wide;
                unsigned sum[4] = {0, 0, 0, 0}, count;
                unsigned char *out;
                if (sx1 <= sx0) sx1 = sx0 + 1;
                for (int sy = sy0; sy < sy1 && sy < MM3_LOGO_HEIGHT; ++sy)
                    for (int sx = sx0; sx < sx1 && sx < MM3_LOGO_WIDTH; ++sx) {
                        const unsigned char *source = mm3_logo_bgra + ((size_t)sy * MM3_LOGO_WIDTH + sx) * 4;
                        for (int k = 0; k < 4; ++k) sum[k] += source[k];
                    }
                count = (unsigned)((sy1 - sy0) * (sx1 - sx0));
                out = pixels + ((size_t)(top + dy) * width + left + dx) * 4;
                for (int k = 0; k < 3; ++k) {   /* premultiplied logo over the band colour */
                    unsigned alpha = sum[3] / count, over = (unsigned)out[k] * (255 - alpha) / 255;
                    out[k] = (unsigned char)(sum[k] / count + over);
                }
            }
        }
        ui->logo_right = left + wide;
    }
}

static int is_push_button(int id)
{
    return id == ID_DEFAULTS || id == ID_UPDATE || id == ID_OLDER || id == ID_TOOLS || id == IDOK || id == IDCANCEL ||
           id == ID_CAPTURE || id == ID_UNBIND || id == ID_ADVANCED;
}

/* Owner-drawn push buttons track the pointer themselves: bit 0 of the user data means "pointer over". */
static LRESULT CALLBACK push_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                                  UINT_PTR subclass, DWORD_PTR reference)
{
    (void)subclass; (void)reference;
    if (message == WM_MOUSEMOVE && !(GetWindowLongPtrA(window, GWLP_USERDATA) & 1)) {
        TRACKMOUSEEVENT track = {sizeof track, TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        SetWindowLongPtrA(window, GWLP_USERDATA, 1);
        InvalidateRect(window, NULL, FALSE);
    } else if (message == WM_MOUSELEAVE) {
        SetWindowLongPtrA(window, GWLP_USERDATA, 0);
        InvalidateRect(window, NULL, FALSE);
    }
    return DefSubclassProc(window, message, wparam, lparam);
}

static HWND push_button(Launcher *ui, int page, const char *text, int id, int x, int y, int width, int height)
{
    HWND button = add(ui, page, "BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id, x, y, width, height);
    if (button) SetWindowSubclass(button, push_proc, 3, 0);
    return button;
}

static void draw_push(Launcher *ui, const DRAWITEMSTRUCT *draw)
{
    RECT box = draw->rcItem, text = draw->rcItem;
    char caption[128];
    int primary = draw->CtlID == IDOK, down = (draw->itemState & ODS_SELECTED) != 0;
    int disabled = (draw->itemState & ODS_DISABLED) != 0;
    int hot = (GetWindowLongPtrA(draw->hwndItem, GWLP_USERDATA) & 1) != 0;
    COLORREF fill, edge, ink;
    HPEN pen, old_pen;
    HBRUSH brush, old_brush;
    HFONT old_font;
    int radius = scaled(ui, 8);
    if (primary) {
        fill = disabled ? RGB(168, 196, 224) : down ? RGB(0, 64, 128) : hot ? RGB(0, 84, 160) : COLOR_ACCENT;
        edge = fill; ink = RGB(255, 255, 255);
    } else {
        fill = disabled ? RGB(238, 240, 244) : down ? RGB(190, 199, 214) : hot ? RGB(213, 220, 232) : RGB(228, 232, 240);
        edge = disabled ? RGB(220, 225, 233) : RGB(176, 186, 203);
        ink = disabled ? RGB(150, 158, 172) : COLOR_INK;
    }
    FillRect(draw->hDC, &box, (HBRUSH)(COLOR_BTNFACE + 1));
    pen = CreatePen(PS_SOLID, 1, edge); brush = CreateSolidBrush(fill);
    old_pen = SelectObject(draw->hDC, pen); old_brush = SelectObject(draw->hDC, brush);
    RoundRect(draw->hDC, box.left, box.top, box.right - 1, box.bottom - 1, radius, radius);
    SelectObject(draw->hDC, old_pen); SelectObject(draw->hDC, old_brush);
    DeleteObject(pen); DeleteObject(brush);
    if (down) OffsetRect(&text, 0, 1);
    GetWindowTextA(draw->hwndItem, caption, sizeof caption);
    SetBkMode(draw->hDC, TRANSPARENT);
    SetTextColor(draw->hDC, ink);
    old_font = SelectObject(draw->hDC, primary ? ui->section : ui->font);
    DrawTextA(draw->hDC, caption, -1, &text, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(draw->hDC, old_font);
    if ((draw->itemState & ODS_FOCUS) && !(draw->itemState & ODS_NOFOCUSRECT)) {
        InflateRect(&box, -scaled(ui, 4), -scaled(ui, 4));
        DrawFocusRect(draw->hDC, &box);
    }
}

/* A tick box or round choice: white with a grey edge, blue and ticked (or dotted) when on. */
static void draw_box(Launcher *ui, HDC dc, const RECT *box, int round, int on, int enabled)
{
    COLORREF edge = !enabled ? RGB(190, 197, 210) : on ? COLOR_ACCENT : RGB(122, 132, 151);
    COLORREF fill = round || !on ? RGB(255, 255, 255) : (enabled ? COLOR_ACCENT : RGB(190, 197, 210));
    HPEN pen = CreatePen(PS_SOLID, 1, edge), old_pen = SelectObject(dc, pen);
    HBRUSH brush = CreateSolidBrush(enabled ? fill : (on && !round ? fill : RGB(244, 246, 249)));
    HBRUSH old_brush = SelectObject(dc, brush);
    int size = box->right - box->left;
    if (round) Ellipse(dc, box->left, box->top, box->right, box->bottom);
    else RoundRect(dc, box->left, box->top, box->right, box->bottom, scaled(ui, 5), scaled(ui, 5));
    SelectObject(dc, old_pen); SelectObject(dc, old_brush);
    DeleteObject(pen); DeleteObject(brush);
    if (!on) return;
    if (round) {
        int inset = size / 3;
        brush = CreateSolidBrush(enabled ? COLOR_ACCENT : RGB(190, 197, 210));
        pen = CreatePen(PS_SOLID, 1, enabled ? COLOR_ACCENT : RGB(190, 197, 210));
        old_brush = SelectObject(dc, brush); old_pen = SelectObject(dc, pen);
        Ellipse(dc, box->left + inset, box->top + inset, box->right - inset, box->bottom - inset);
        SelectObject(dc, old_pen); SelectObject(dc, old_brush);
        DeleteObject(pen); DeleteObject(brush);
    } else {
        int thick = size / 8 < 2 ? 2 : size / 8;
        pen = CreatePen(PS_SOLID, thick, RGB(255, 255, 255)); old_pen = SelectObject(dc, pen);
        MoveToEx(dc, box->left + size * 22 / 100, box->top + size * 52 / 100, NULL);
        LineTo(dc, box->left + size * 43 / 100, box->top + size * 72 / 100);
        LineTo(dc, box->left + size * 79 / 100, box->top + size * 29 / 100);
        SelectObject(dc, old_pen); DeleteObject(pen);
    }
}

/* ---- Check for updates ------------------------------------------------- */

static int update_progress(void *context, unsigned long long done, unsigned long long total)
{
    UpdateJob *job = (UpdateJob *)context;
    if (job->cancel) return 0;
    if (done - job->reported >= (256u << 10) || (total && done >= total)) {
        job->reported = done;
        PostMessageA(job->window, WM_UPDATE_PROGRESS, (WPARAM)(done >> 10), (LPARAM)(total >> 10));
    }
    return 1;
}

static DWORD WINAPI update_thread(LPVOID parameter)
{
    UpdateJob *job = (UpdateJob *)parameter;
    job->message[0] = 0;
    if (job->list)
        job->result = mm3_update_list(MM3_UPDATE_LIST_API_URL, MM3_VERSION, MM3_UPDATE_TRUSTED, job->versions,
                                      LAUNCHER_OLDER_MAX, job->message, sizeof job->message);
    else if (job->download)
        job->result = mm3_update_download(&job->update, job->target, update_progress, job,
                                          job->message, sizeof job->message);
    else
        job->result = mm3_update_check(MM3_UPDATE_API_URL, MM3_VERSION, MM3_UPDATE_TRUSTED, &job->update,
                                       job->message, sizeof job->message);
    if (!PostMessageA(job->window, WM_UPDATE_DONE, 0, (LPARAM)job)) free(job);   /* the window is gone */
    return 0;
}

/* Where the downloaded Setup goes (updates\ beside the game) and the folder it
 * should install into: the one this game runs from. */
static int update_paths(wchar_t *setup, size_t setup_size, wchar_t *folder, size_t folder_size)
{
    wchar_t *slash;
    DWORD length = GetModuleFileNameW(NULL, folder, (DWORD)folder_size);
    if (!length || length >= folder_size) return 0;
    slash = wcsrchr(folder, L'\\');
    if (!slash) return 0;
    *slash = 0;
    return _snwprintf(setup, setup_size, L"%ls\\updates\\MM3-Setup.exe", folder) > 0;
}

/* Only an install made by Setup gets updates through Setup. The developer's own build (run from
 * the build folder, or a special exe copied over an install) has no say in it: Setup writes
 * setup-options.json beside the game, and without that file the button only reports. */
static int update_installed(void)
{
    wchar_t setup[2 * MAX_PATH], folder[2 * MAX_PATH], options[2 * MAX_PATH + 24];
    if (!update_paths(setup, sizeof setup / sizeof setup[0], folder, sizeof folder / sizeof folder[0])) return 0;
    _snwprintf(options, sizeof options / sizeof options[0], L"%ls\\setup-options.json", folder);
    options[sizeof options / sizeof options[0] - 1] = 0;
    return GetFileAttributesW(options) != INVALID_FILE_ATTRIBUTES;
}

static int update_open_setup(const wchar_t *setup, const wchar_t *folder)
{
    wchar_t arguments[2 * MAX_PATH + 16];
    _snwprintf(arguments, sizeof arguments / sizeof arguments[0], L"--dest \"%ls\"", folder);
    arguments[sizeof arguments / sizeof arguments[0] - 1] = 0;
    return (INT_PTR)ShellExecuteW(NULL, L"open", setup, arguments, folder, SW_SHOWNORMAL) > 32;
}

static void update_status(Launcher *ui, const char *text)
{ SetWindowTextA(control(ui, ID_STATUS), text); }

static void update_buttons(Launcher *ui, BOOL enabled)
{
    EnableWindow(control(ui, ID_UPDATE), enabled);
    EnableWindow(control(ui, ID_OLDER), enabled);
}

/* The menu of older versions under the button: the chosen entry's index, or -1. */
static int update_pick(Launcher *ui, const MM3Update *versions, int count)
{
    HMENU menu = CreatePopupMenu();
    RECT box;
    int i, choice;
    if (!menu) return -1;
    for (i = 0; i < count; ++i) {
        char label[64];
        snprintf(label, sizeof label, "Version %s%s", versions[i].version, versions[i].prerelease ? " (beta)" : "");
        AppendMenuA(menu, MF_STRING, (UINT_PTR)(1000 + i), label);
    }
    GetWindowRect(control(ui, ID_OLDER), &box);
    choice = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_BOTTOMALIGN, box.left, box.top, 0, ui->window, NULL);
    DestroyMenu(menu);
    return choice >= 1000 ? choice - 1000 : -1;
}

/* mode: 0 check for a newer version, 1 download ui->update_found's Setup, 2 list the older versions. */
static void update_start(Launcher *ui, int mode)
{
    UpdateJob *job = (UpdateJob *)calloc(1, sizeof *job);
    wchar_t folder[2 * MAX_PATH];
    int download = mode == 1;
    if (!job) { update_status(ui, "Not enough memory to check for updates."); return; }
    job->window = ui->window;
    job->download = download;
    job->list = mode == 2;
    if (download) {
        job->update = ui->update_found;
        if (!update_paths(job->target, sizeof job->target / sizeof job->target[0], folder, sizeof folder / sizeof folder[0])) {
            free(job);
            update_status(ui, "Cannot tell where the game is installed, so the update cannot be saved.");
            return;
        }
    }
    ui->update_job = job;
    update_buttons(ui, FALSE);
    update_status(ui, download ? "Downloading Setup..." : mode == 2 ? "Looking for older versions..." : "Checking for updates...");
    {
        HANDLE thread = CreateThread(NULL, 0, update_thread, job, 0, NULL);
        if (!thread) {
            ui->update_job = NULL; free(job);
            update_buttons(ui, TRUE);
            update_status(ui, "Could not start the update check.");
            return;
        }
        CloseHandle(thread);
    }
}

/* The step finished (or was stopped): the check's answer, or the downloaded Setup. */
static void update_done(Launcher *ui, UpdateJob *job)
{
    char text[640];
    wchar_t setup[2 * MAX_PATH], folder[2 * MAX_PATH];
    if (ui->update_job == job) ui->update_job = NULL;
    update_buttons(ui, TRUE);
    if (ui->close_after_update) { free(job); DestroyWindow(ui->window); return; }
    if (job->list) {
        if (job->result < 0) update_status(ui, job->message);
        else if (job->result == 0)
            update_status(ui, "No older version with a Setup is published on GitHub.");
        else {
            int pick = MM3_UPDATE_PICK(ui, job->versions, job->result);
            if (pick < 0 || pick >= job->result) {
                update_status(ui, "No version chosen. Press Install an older version to pick one.");
            } else {
                snprintf(text, sizeof text,
                         "Install version %s over this one (%s)?\n\nIts Setup is downloaded now. When it is ready, "
                         "this window closes and Setup opens: press Update this install there. Your saved games "
                         "and DLC stay. To go forward again, use Check for updates.",
                         job->versions[pick].version, MM3_VERSION);
                if (MM3_UPDATE_ASK(ui->window, text)) {
                    ui->update_found = job->versions[pick];
                    update_start(ui, 1);
                } else update_status(ui, "Nothing was changed.");
            }
        }
    } else if (job->download) {
        if (job->result != 1) update_status(ui, job->message);
        else if (!update_paths(setup, sizeof setup / sizeof setup[0], folder, sizeof folder / sizeof folder[0]) ||
                 !MM3_UPDATE_OPEN(setup, folder))
            update_status(ui, "Setup was downloaded to the updates folder beside the game, but could not be opened. "
                              "Open MM3-Setup.exe there yourself.");
        else {
            /* Setup replaces this game's files, so the game must not start or stay open. */
            ui->result = 0;
            DestroyWindow(ui->window);
        }
    } else if (job->result < 0) {
        update_status(ui, job->message);
    } else if (job->result == 0) {
        snprintf(text, sizeof text, "You have the latest version (%s).", MM3_VERSION);
        update_status(ui, text);
    } else if (!update_installed()) {
        snprintf(text, sizeof text, "Version %s is available. This is a developer build, not an install made by "
                 "Setup, so it is not updated from here. Players update with Setup.", job->update.version);
        update_status(ui, text);
    } else {
        ui->update_found = job->update;
        snprintf(text, sizeof text,
                 "Version %s is available (this is %s).\n\nDownload its Setup now? When it is ready, this window "
                 "closes and Setup opens: press Update this install there (your game image is only needed "
                 "if Setup finds game files missing). Your saved games and DLC stay.", job->update.version, MM3_VERSION);
        if (MM3_UPDATE_ASK(ui->window, text)) update_start(ui, 1);
        else {
            snprintf(text, sizeof text, "Version %s is available. Press Check for updates to download it.",
                     job->update.version);
            update_status(ui, text);
        }
    }
    free(job);
}

/* Cancel and Close while an update step runs: ask it to stop, close when it has. */
static int update_defer_close(Launcher *ui)
{
    if (!ui->update_job) return 0;
    InterlockedExchange(&ui->update_job->cancel, 1);
    ui->close_after_update = 1;
    update_status(ui, "Stopping the update...");
    return 1;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    Launcher *ui = (Launcher *)GetWindowLongPtrA(window, GWLP_USERDATA);
    if (message == WM_NCCREATE) {
        ui = (Launcher *)((CREATESTRUCTA *)lparam)->lpCreateParams;
        ui->window = window; SetWindowLongPtrA(window, GWLP_USERDATA, (LONG_PTR)ui);
    }
    if (!ui) return DefWindowProcA(window, message, wparam, lparam);
    switch (message) {
    case WM_CREATE: {
        TCITEMA tab = {0};
        ui->font = CreateFontA(-(int)lroundf(16.f * ui->scale), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        ui->heading = CreateFontA(-(int)lroundf(23.f * ui->scale), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        ui->section = CreateFontA(-(int)lroundf(17.f * ui->scale), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Segoe UI");
        /* The header band (logo, title, subtitle, controller summary) is dark blue; its texts
         * take that colour as their background (WM_CTLCOLORSTATIC) and the band is painted
         * by WM_ERASEBKGND. With the game's logo the title is just the product line. */
        banner_make(ui);
        {
            int text_x = ui->logo_right ? (int)lroundf((float)ui->logo_right / ui->scale) + 20 : 25;
            HWND title = add(ui, -1, "STATIC", ui->logo_right ? "PC Native  " MM3_VERSION : "Midtown Madness 3  " MM3_VERSION,
                             0, ID_TITLE, text_x, 14, 560, 35);
            SendMessageA(title, WM_SETFONT, (WPARAM)ui->heading, TRUE);
            add(ui, -1, "STATIC", "Detecting controllers...", SS_RIGHT, ID_PAD_SUMMARY, 620, 23, 570, 24);
            add(ui, -1, "STATIC", "Choose your settings. The guide explains each value as you select or change it.",
                0, ID_SUBTITLE, text_x, 50, 820 - text_x, 24);
            {
                char gpu[160];
                gpu_name(gpu, sizeof gpu);
                add(ui, -1, "STATIC", gpu, SS_RIGHT | SS_ENDELLIPSIS, ID_GPU, 830, 50, 360, 24);
            }
        }
        /* The classic tab control barely marks the open tab, so WM_DRAWITEM
         * draws the headers: the open one solid blue with white bold text,
         * the others grey, and a blue line joins it to its page. */
        ui->accent = CreateSolidBrush(RGB(0, 103, 192));
        ui->tab_idle = CreateSolidBrush(RGB(222, 225, 230));
        ui->tabs = add(ui, -1, WC_TABCONTROLA, "", WS_TABSTOP | WS_CLIPSIBLINGS | TCS_OWNERDRAWFIXED | TCS_FIXEDWIDTH,
                       ID_TABS, 22, 85, 820, 550);
        TabCtrl_SetItemSize(ui->tabs, lroundf(196.f * ui->scale), lroundf(32.f * ui->scale));
        tab.mask = TCIF_TEXT;
        tab.pszText = "Settings"; TabCtrl_InsertItem(ui->tabs, 0, &tab);
        tab.pszText = "Controls"; TabCtrl_InsertItem(ui->tabs, 1, &tab);
        tab.pszText = "Visual + audio mods"; TabCtrl_InsertItem(ui->tabs, 2, &tab);
        tab.pszText = "Gameplay mods"; TabCtrl_InsertItem(ui->tabs, 3, &tab);
        /* The tab is a sibling; put it behind its page controls. */
        SetWindowPos(ui->tabs, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        {
            RECT header, pane;
            HWND bar = add(ui, -1, "STATIC", "", 0, ID_TAB_BAR, 22, 85, 820, 3);
            int thickness = lroundf(3.f * ui->scale) < 2 ? 2 : (int)lroundf(3.f * ui->scale);
            TabCtrl_GetItemRect(ui->tabs, 1, &header);
            GetWindowRect(ui->tabs, &pane);
            MapWindowPoints(NULL, window, (POINT *)&pane, 2);
            if (bar) MoveWindow(bar, pane.left, pane.top + header.bottom, pane.right - pane.left, thickness, FALSE);
            /* Page content starts below the bar. The mods tabs' first row
             * (y 92) began on it, and those controls, drawn over it, broke
             * the line under the open tab (user, 10-29). */
            ui->page_shift = pane.top + header.bottom + thickness - (int)lroundf(119.f * ui->scale);
            if (ui->page_shift < 0) ui->page_shift = 0;
        }
        settings_controls(ui); controls_controls(ui); look_controls(ui); gameplay_controls(ui);
        add(ui, -1, "STATIC", "SETTING GUIDE", 0, ID_GUIDE_HEAD1, 880, 103, 295, 24);
        HWND help_title = add(ui, -1, "STATIC", "", SS_NOPREFIX, ID_HELP_TITLE, 880, 139, 295, 76);
        SendMessageA(help_title, WM_SETFONT, (WPARAM)ui->heading, TRUE);
        add(ui, -1, "STATIC", "", SS_NOPREFIX, ID_HELP_VALUE, 880, 219, 295, 52);
        add(ui, -1, "STATIC", "", SS_NOPREFIX, ID_HELP_BODY, 880, 285, 295, 190);
        add(ui, -1, "STATIC", "WHAT TO EXPECT", 0, ID_GUIDE_HEAD2, 880, 489, 295, 24);
        add(ui, -1, "STATIC", "", SS_NOPREFIX, ID_HELP_EFFECT, 880, 521, 295, 100);
        add(ui, -1, "STATIC", "In game, press F10 to open Settings: graphics, night brightness and Freeze opponents. Launcher: Tab moves, Enter activates; controller: D-pad moves, A selects, LB/RB changes tab, Start plays.",
            0, ID_STATUS, 25, 644, 1165, 45);
        push_button(ui, -1, "Restore defaults", ID_DEFAULTS, 25, 699, 135, 34);
        push_button(ui, -1, "Check for updates", ID_UPDATE, 170, 699, 150, 34);
        push_button(ui, -1, "Install an older version", ID_OLDER, 330, 699, 185, 34);
        push_button(ui, -1, "Folders and logs", ID_TOOLS, 525, 699, 140, 34);
        check(ui, -1, ID_SKIP_LAUNCHER, "Skip the settings window next time", 677, 704, 240);
        push_button(ui, -1, "Play", IDOK, 933, 699, 122, 34);
        push_button(ui, -1, "Cancel", IDCANCEL, 1068, 699, 122, 34);
        populate(ui); scale_labels_refresh(ui); page_show(ui, 0);
        {   /* Say it before Play is pressed, not after a start that cannot work. */
            wchar_t folder[2 * MAX_PATH], text[2 * MAX_PATH + 100];
            const wchar_t *missing = NULL;
            if (!MM3_LAUNCHER_GAME_FILES(folder, sizeof folder / sizeof folder[0], &missing)) {
                _snwprintf(text, sizeof text / sizeof text[0], L"Game files not found: %ls is missing from %ls. "
                           L"Play will explain how to repair the install.", missing, folder);
                text[sizeof text / sizeof text[0] - 1] = 0;
                SetWindowTextW(control(ui, ID_STATUS), text);
            }
        }
        poll_pads(ui);
        SetTimer(window, 1, 70, NULL);
        if (ui->smoke) SetTimer(window, 2, 150, NULL);
        return 0;
    }
    case WM_NOTIFY:
        if (((NMHDR *)lparam)->idFrom == ID_TABS && ((NMHDR *)lparam)->code == TCN_SELCHANGE)
            page_show(ui, TabCtrl_GetCurSel(ui->tabs));
        return 0;
    case WM_COMMAND:
        if (HIWORD(wparam) == BN_CLICKED && radio_choice(LOWORD(wparam))) {
            int look = LOWORD(wparam) == ID_ORIGINAL || LOWORD(wparam) == ID_OPTION + MM3_LAUNCH_IMPROVED;
            int option = look ? MM3_LAUNCH_IMPROVED : MM3_LAUNCH_GAMEPLAY;
            int on = LOWORD(wparam) == ID_OPTION + option;
            set_checked(ui, ID_OPTION + option, on);
            set_checked(ui, look ? ID_ORIGINAL : ID_XBOX_GAMEPLAY, !on);
            mods_enable(ui);
            help_show(ui, LOWORD(wparam));
            return 0;
        }
        if ((HIWORD(wparam) == BN_CLICKED || HIWORD(wparam) == BN_DOUBLECLICKED) && (LOWORD(wparam) == ID_KEYBOARD ||
            LOWORD(wparam) == ID_VSYNC || LOWORD(wparam) == ID_SHOW_FPS || LOWORD(wparam) == ID_SKIP_LAUNCHER ||
            LOWORD(wparam) == ID_WHEEL_ENABLED ||
            (LOWORD(wparam) >= ID_OPTION && LOWORD(wparam) < ID_OPTION + MM3_LAUNCH_OPTION_COUNT))) {
            int id = LOWORD(wparam);
            set_checked(ui, id, !checked(ui, id));
            if (id == ID_KEYBOARD) { if (checked(ui, id)) keyboard_layout_follow(ui); else players_keyboard_off(ui); }
            if (id == ID_WHEEL_ENABLED) wheel_fields_enable(ui);
            if (id == ID_OPTION + MM3_LAUNCH_WORLD_LIGHT || id == ID_OPTION + MM3_LAUNCH_FREE_CAMERA ||
                id == ID_OPTION + MM3_LAUNCH_VULKAN)
                mods_enable(ui);   /* Night brightness, the free camera key, the Screen box */
            if (id == ID_OPTION + MM3_LAUNCH_WIDESCREEN || id == ID_OPTION + MM3_LAUNCH_VULKAN)
                scale_labels_refresh(ui);   /* the shape (4:3 without widescreen, the main display with Vulkan) */
            if (id == ID_OPTION + MM3_LAUNCH_DSP || id == ID_OPTION + MM3_LAUNCH_HRTF)
                preset_show(ui);   /* the graphics levels set these too */
            help_show(ui, id);
            return 0;
        }
        if (HIWORD(wparam) == BN_CLICKED && LOWORD(wparam) == ID_ADVANCED) {
            ui->advanced = !ui->advanced;
            advanced_show(ui);
            help_show(ui, ID_ADVANCED);
            return 0;
        }
        if (HIWORD(wparam) == CBN_SELCHANGE || HIWORD(wparam) == CBN_EDITCHANGE ||
            HIWORD(wparam) == EN_CHANGE || HIWORD(wparam) == LBN_SELCHANGE) {
            int id = LOWORD(wparam);
            if (id == ID_FPS && HIWORD(wparam) == CBN_SELCHANGE) {
                char pick[32];      /* a pick from the list: the edit box still shows the old text */
                int at = (int)SendMessageA(control(ui, ID_FPS), CB_GETCURSEL, 0, 0);
                if (at >= 0 && SendMessageA(control(ui, ID_FPS), CB_GETLBTEXTLEN, (WPARAM)at, 0) < (LRESULT)sizeof pick) {
                    SendMessageA(control(ui, ID_FPS), CB_GETLBTEXT, (WPARAM)at, (LPARAM)pick);
                    SetWindowTextA(control(ui, ID_FPS), pick);
                }
            }
            if (id == ID_SCALE || id == ID_MSAA || id == ID_ANISO || id == ID_DRAW || id == ID_VIEW || id == ID_FPS)
                preset_show(ui);    /* the box follows what the controls now spell out */
            if (id == ID_ASPECT || id == ID_RESOLUTION || id == ID_MODE || id == ID_SCREEN)
                scale_labels_refresh(ui);   /* the sizes the resolutions make follow the shape */
            help_show(ui, id);
        }
        switch (LOWORD(wparam)) {
        case IDOK:
            if (ui->update_job) { update_status(ui, "Wait for the update to finish, or press Cancel."); return 0; }
            if (!ui->capture && game_files_check(ui) && apply(ui)) { ui->result = 1; game_window_follow(); DestroyWindow(window); }
            return 0;
        case ID_TOOLS: {
            int command = MM3_LAUNCHER_MENU(ui);
            wchar_t path[2 * MAX_PATH + 16];
            if (command == ID_TOOL_COPY) {
                wchar_t text[3 * MAX_PATH + 1024];
                support_text(text, sizeof text / sizeof text[0]);
                update_status(ui, MM3_LAUNCHER_COPY(window, text) ? "Copied. Paste it into your message." :
                                  "Could not copy to the clipboard.");
            } else if (command >= ID_TOOL_GAME && command <= ID_TOOL_SETTINGS) {
                if (!tools_path(path, sizeof path / sizeof path[0], command) || !MM3_LAUNCHER_OPEN(path))
                    update_status(ui, "Could not open that folder.");
            }
            return 0;
        }
        case IDCANCEL:
            if (ui->capture) { ui->capture = 0; SetWindowTextA(control(ui, ID_STATUS), "Capture cancelled."); help_show(ui, ID_CAPTURE); }
            else if (!update_defer_close(ui)) DestroyWindow(window);
            return 0;
        case ID_UPDATE:
            if (!ui->update_job) update_start(ui, 0);
            return 0;
        case ID_OLDER:
            if (ui->update_job) return 0;
            if (!update_installed())
                update_status(ui, "Older versions are installed with Setup. This is a developer build, not an "
                                  "install made by Setup, so it is not changed from here.");
            else update_start(ui, 2);
            return 0;
        case ID_DEFAULTS:
            mm3_launcher_config_defaults(&ui->config);
            mm3_display_settings_defaults(&ui->display, getenv("MM3_PERFORMANCE_PROFILE"));
            populate(ui); scale_labels_refresh(ui);
            SetWindowTextA(control(ui, ID_STATUS), "Defaults restored in this window. Play saves them; Cancel discards them.");
            help_show(ui, ID_DEFAULTS);
            return 0;
        case ID_PLAYER1: case ID_PLAYER2:
            if (HIWORD(wparam) == CBN_SELCHANGE) players_changed(ui, LOWORD(wparam));
            return 0;
        case ID_GROUP:
            if (HIWORD(wparam) == CBN_SELCHANGE) { ui->capture = 0; ui->group = combo_value(control(ui, ID_GROUP)); bindings_refresh(ui); help_show(ui, ID_GROUP); }
            return 0;
        case ID_BINDINGS:
            if (HIWORD(wparam) == LBN_SELCHANGE) { ui->capture = 0; binding_detail(ui); help_show(ui, ID_BINDINGS); }
            return 0;
        case ID_SOURCE:
            if (HIWORD(wparam) == CBN_SELCHANGE && ui->group == 0) binding_set(ui, combo_value(control(ui, ID_SOURCE)));
            return 0;
        case ID_CAPTURE:
            ui->capture = 1; ui->capture_armed = 0;
            if (ui->group == GROUP_WHEEL) wheel_buttons_poll(ui, 0);   /* what is already held does not count */
            SetWindowTextA(control(ui, ID_STATUS), ui->group == 0 ?
                "Release the controller buttons, then press the desired button or trigger. Escape cancels." :
                ui->group == GROUP_WHEEL ? "Press the wheel button now. Escape cancels; Clear selected binding unbinds it." :
                "Press a key or mouse button now. Escape cancels; Clear selected binding unbinds it.");
            help_show(ui, ID_CAPTURE);
            return 0;
        case ID_UNBIND: binding_set(ui, ui->group == 0 ? 16 : 0); return 0;   /* 0: no key, no wheel button */
        }
        break;
    case WM_MOUSEMOVE: {
        /* Disabled controls cannot receive focus or mouse messages. Let their
         * parent provide explanations too, including the required repair. */
        POINT point = {(short)LOWORD(lparam), (short)HIWORD(lparam)};
        HWND child = ChildWindowFromPointEx(window, point, CWP_SKIPINVISIBLE);
        if (child && child != window && ui->help_id != GetDlgCtrlID(child))
            help_show(ui, GetDlgCtrlID(child));
        break;
    }
    case WM_ERASEBKGND: {
        HDC dc = (HDC)wparam;
        RECT client, card = {scaled(ui, 862), scaled(ui, 85), scaled(ui, 1192), scaled(ui, 635)};
        HBRUSH edge = CreateSolidBrush(COLOR_CARD_EDGE);
        GetClientRect(window, &client);
        FillRect(dc, &client, (HBRUSH)(COLOR_BTNFACE + 1));
        if (ui->banner) {
            HDC memory = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(memory, ui->banner);
            BITMAP bitmap;
            RECT band = {0, 0, client.right, ui->band_height};
            GetObjectA(ui->banner, sizeof bitmap, &bitmap);
            FillRect(dc, &band, ui->band_brush);
            BitBlt(dc, 0, 0, bitmap.bmWidth < client.right ? bitmap.bmWidth : client.right, ui->band_height, memory, 0, 0, SRCCOPY);
            SelectObject(memory, old); DeleteDC(memory);
        }
        if (ui->card_brush) {   /* the setting guide's white card */
            FillRect(dc, &card, ui->card_brush);
            FrameRect(dc, &card, edge);
        }
        DeleteObject(edge);
        return 1;
    }
    case WM_HSCROLL:
        if ((HWND)lparam == control(ui, ID_PRESET)) {
            int stop = (int)SendMessageA((HWND)lparam, TBM_GETPOS, 0, 0);
            int pick = stop >= PRESET_COUNT - 1 ? 0 : stop + 1;   /* the last stop is Custom: no level */
            if (!pick && LOWORD(wparam) == TB_THUMBTRACK) return 0;   /* dragging over it: nothing to fill in */
            if (pick && pick != preset_current(ui)) preset_apply(ui, pick);
            preset_show(ui);   /* released on Custom: the thumb goes back to what the controls spell out */
            help_show(ui, ID_PRESET);
            return 0;
        }
        break;
    case WM_CTLCOLORSTATIC: {
        int id = GetDlgCtrlID((HWND)lparam);
        HDC dc = (HDC)wparam;
        if ((HWND)lparam == control(ui, ID_TAB_BAR) && ui->accent) return (LRESULT)ui->accent;
        if (ui->band_brush && (id == ID_TITLE || id == ID_SUBTITLE || id == ID_PAD_SUMMARY || id == ID_GPU)) {
            SetTextColor(dc, id == ID_TITLE ? RGB(255, 255, 255) : COLOR_BAND_TEXT);
            SetBkColor(dc, COLOR_BAND);
            return (LRESULT)ui->band_brush;
        }
        if (ui->card_brush && (id == ID_HELP_TITLE || id == ID_HELP_VALUE || id == ID_HELP_BODY ||
                               id == ID_HELP_EFFECT || id == ID_GUIDE_HEAD1 || id == ID_GUIDE_HEAD2)) {
            SetTextColor(dc, id == ID_HELP_VALUE ? COLOR_ACCENT : id == ID_GUIDE_HEAD1 || id == ID_GUIDE_HEAD2 ? COLOR_MUTED : COLOR_INK);
            SetBkColor(dc, COLOR_CARD);
            return (LRESULT)ui->card_brush;
        }
        if ((HWND)lparam == control(ui, ID_HELP_VALUE)) {
            SetTextColor(dc, RGB(0, 90, 150));
            SetBkColor(dc, GetSysColor(COLOR_BTNFACE));
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
    }
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *draw = (DRAWITEMSTRUCT *)lparam;
        char caption[256];
        RECT box = draw->rcItem, text = draw->rcItem;
        int size = (int)lroundf(16.f * ui->scale);
        UINT flags = radio_choice((int)draw->CtlID) ? DFCS_BUTTONRADIO : DFCS_BUTTONCHECK;
        if (draw->CtlType == ODT_TAB) {
            int open = (int)draw->itemID == TabCtrl_GetCurSel(draw->hwndItem);
            TCITEMA item = {0};
            HFONT previous;
            item.mask = TCIF_TEXT; item.pszText = caption; item.cchTextMax = sizeof caption;
            caption[0] = 0;
            TabCtrl_GetItem(draw->hwndItem, (int)draw->itemID, &item);
            FillRect(draw->hDC, &draw->rcItem, open ? ui->accent : ui->tab_idle);
            SetBkMode(draw->hDC, TRANSPARENT);
            SetTextColor(draw->hDC, open ? RGB(255, 255, 255) : RGB(70, 70, 70));
            previous = SelectObject(draw->hDC, open ? ui->section : ui->font);
            DrawTextA(draw->hDC, caption, -1, &text, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            SelectObject(draw->hDC, previous);
            if (open && GetFocus() == draw->hwndItem && !(draw->itemState & ODS_NOFOCUSRECT)) {
                InflateRect(&text, -(int)lroundf(4.f * ui->scale), -(int)lroundf(4.f * ui->scale));
                DrawFocusRect(draw->hDC, &text);
            }
            return TRUE;
        }
        if (draw->CtlType != ODT_BUTTON) break;
        if (is_push_button((int)draw->CtlID)) { draw_push(ui, draw); return TRUE; }
        FillRect(draw->hDC, &draw->rcItem, (HBRUSH)(COLOR_BTNFACE + 1));
        box.left += 2; box.right = box.left + size;
        box.top += ((box.bottom - box.top) - size) / 2; box.bottom = box.top + size;
        (void)flags;
        draw_box(ui, draw->hDC, &box, radio_choice((int)draw->CtlID),
                 SendMessageA(draw->hwndItem, BM_GETCHECK, 0, 0) == BST_CHECKED, IsWindowEnabled(draw->hwndItem));
        text.left = box.right + (int)lroundf(8.f * ui->scale);
        SetBkMode(draw->hDC, TRANSPARENT);
        SetTextColor(draw->hDC, IsWindowEnabled(draw->hwndItem) ? COLOR_INK : GetSysColor(COLOR_GRAYTEXT));
        HFONT old = SelectObject(draw->hDC, ui->font);
        GetWindowTextA(draw->hwndItem, caption, sizeof caption);
        DrawTextA(draw->hDC, caption, -1, &text, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(draw->hDC, old);
        if ((draw->itemState & ODS_FOCUS) && !(draw->itemState & ODS_NOFOCUSRECT)) DrawFocusRect(draw->hDC, &text);
        return TRUE;
    }
    case WM_TIMER:
        if (wparam == 1) { poll_pads(ui); return 0; }
        if (wparam == 2) {
            static const int important[] = {ID_MODE, ID_FPS, ID_MINIMAP, ID_KEYBOARD, ID_PLAYER1, ID_PLAYER2,
                ID_GROUP, ID_BINDINGS, ID_SOURCE, ID_CAPTURE, ID_PAD_COUNT, ID_PAD_STATUS,
                ID_PAD_SUMMARY, ID_PAD_HINT, ID_FOV, ID_SKIP_LAUNCHER, IDOK, IDCANCEL};
            int valid = 1;
            for (int i = 0; i < (int)(sizeof important / sizeof important[0]); ++i)
                if (!control(ui, important[i])) valid = 0;
            page_show(ui, 1); ui->group = 1; combo_select(control(ui, ID_GROUP), 1); bindings_refresh(ui);
            valid = valid && SendMessageA(control(ui, ID_BINDINGS), LB_GETCOUNT, 0, 0) == MM3_LAUNCHER_KEYS;
            page_show(ui, 2); valid = valid && IsWindowVisible(control(ui, ID_FOV));
            page_show(ui, 3); valid = valid && IsWindowVisible(control(ui, ID_XBOX_GAMEPLAY)) &&
                                    IsWindowVisible(control(ui, ID_OPTION + MM3_LAUNCH_DRAFTING));
            page_show(ui, 0);
            fprintf(stderr, "[MM3_LAUNCHER_SMOKE] controls=%d tabs=4 keyboard_bindings=24 pad_ports=4 dualsense=%d xinput_connected=%d result=%s\n",
                ui->control_count, ui->dualsense_count,
                ui->pad_seen[0] + ui->pad_seen[1] + ui->pad_seen[2] + ui->pad_seen[3], valid ? "PASS" : "FAIL");
            if (!valid) ui->smoke = -1;
            DestroyWindow(window); return 0;
        }
        break;
    case WM_DEVICECHANGE:
        ui->device_poll_time = 0;
        poll_pads(ui);
        return 0;
    case WM_UPDATE_PROGRESS:
        if (ui->update_job && ui->update_job->download && !ui->close_after_update) {
            char text[160];
            snprintf(text, sizeof text, "Downloading Setup %s... %u%s", ui->update_found.version,
                     (unsigned)((wparam + 512) >> 10), lparam ? "" : " MB");
            if (lparam) snprintf(text + strlen(text), sizeof text - strlen(text), " / %u MB", (unsigned)((lparam + 512) >> 10));
            update_status(ui, text);
        }
        return 0;
    case WM_UPDATE_DONE:
        update_done(ui, (UpdateJob *)lparam);
        return 0;
    case WM_CLOSE:
        if (!update_defer_close(ui)) DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        KillTimer(window, 1); KillTimer(window, 2);
        ui->done = 1;
        /* A synchronous cross-thread Close can be dispatched from inside
         * GetMessage; wake that wait without leaving WM_QUIT for the game. */
        PostThreadMessageA(GetCurrentThreadId(), WM_NULL, 0, 0);
        return 0;
    }
    return DefWindowProcA(window, message, wparam, lparam);
}

static int bootstrap(char *error, size_t capacity)
{
    static const char *const defaults[][2] = {
        {"RECOMP_PB_EXEC", "1"}, {"RECOMP_FB_WINDOW", "1"}, {"RECOMP_USB", "1"},
        {"RECOMP_APU_DSP_ACK", "0x80458810"}, {"RECOMP_KEYBOARD_LAYOUT", "mm3"}
    };
    for (int i = 0; i < (int)(sizeof defaults / sizeof defaults[0]); ++i) {
        const char *current = getenv(defaults[i][0]);
        if ((!current || !*current) && _putenv_s(defaults[i][0], defaults[i][1])) {
            snprintf(error, capacity, "Cannot initialize %s.", defaults[i][0]); return 0;
        }
    }
    return 1;
}

static float layout_scale(const RECT *work, float desired)
{
    RECT frame = {0};
    AdjustWindowRectEx(&frame, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                      FALSE, WS_EX_CONTROLPARENT);
    float width = (float)(work->right - work->left - (frame.right - frame.left) - 20) / (float)LAUNCHER_WIDTH;
    float height = (float)(work->bottom - work->top - (frame.bottom - frame.top) - 20) / (float)LAUNCHER_HEIGHT;
    if (desired > width) desired = width;
    if (desired > height) desired = height;
    return desired < 0.4f ? 0.4f : desired;
}

static int show_settings(int skip_launcher, int argc, char *const argv[])
{
    const char *handoff = getenv("MM3_RENDERER_HANDOFF");
    const char *mode = getenv("MM3_LAUNCHER");
    int show = !skip_launcher && ((mode && !strcmp(mode, "auto")) || !getenv("RECOMP_PB_EXEC"));
    if (handoff && *handoff) return 0;
    if (mode && !strcmp(mode, "1")) show = 1;
    if (mode && !strcmp(mode, "0")) show = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--settings")) show = 1;
        if (!strcmp(argv[i], "--play")) show = 0;
    }
    return show;
}

int mm3_launcher_run(int argc, char *const argv[])
{
    Launcher ui;
    char warning[512] = "", display_warning[512] = "";
    const char *smoke = getenv("MM3_LAUNCHER_SMOKE");
    memset(&ui, 0, sizeof ui);
    ui.smoke = smoke && !strcmp(smoke, "1");
    if (!mm3_launcher_config_startup(&ui.config, warning, sizeof warning) || *warning)
        fprintf(stderr, "[MM3_LAUNCHER] %s\n", warning);
    if (!mm3_display_settings_startup(&ui.display, display_warning, sizeof display_warning) || *display_warning)
        fprintf(stderr, "[MM3_LAUNCHER] %s\n", display_warning);
    if (show_settings(ui.config.skip_launcher, argc, argv) || ui.smoke) {
        INITCOMMONCONTROLSEX common = {sizeof common, ICC_TAB_CLASSES | ICC_BAR_CLASSES};
        WNDCLASSA wc = {0};
        RECT bounds, work;
        MSG message;
        SetProcessDPIAware();
        InitCommonControlsEx(&common);
        wc.lpfnWndProc = window_proc; wc.hInstance = GetModuleHandleA(NULL);
        wc.hIcon = LoadIconA(wc.hInstance, MAKEINTRESOURCEA(1));
        wc.hCursor = LoadCursorA(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "MM3NativeLauncher";
        if (!RegisterClassA(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 0;
        SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
        HDC screen = GetDC(NULL);
        ui.scale = layout_scale(&work, screen ? (float)GetDeviceCaps(screen, LOGPIXELSY) / 96.f : 1.f);
        if (screen) ReleaseDC(NULL, screen);
        bounds.left = bounds.top = 0;
        bounds.right = (LONG)lroundf((float)LAUNCHER_WIDTH * ui.scale); bounds.bottom = (LONG)lroundf((float)LAUNCHER_HEIGHT * ui.scale);
        AdjustWindowRectEx(&bounds, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, WS_EX_CONTROLPARENT);
        HWND window = CreateWindowExA(WS_EX_CONTROLPARENT, wc.lpszClassName, "Midtown Madness 3 " MM3_VERSION " - Play",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            work.left + ((work.right - work.left) - (bounds.right - bounds.left)) / 2,
            work.top + ((work.bottom - work.top) - (bounds.bottom - bounds.top)) / 2,
            bounds.right - bounds.left, bounds.bottom - bounds.top,
            NULL, NULL, wc.hInstance, &ui);
        if (!window) return 0;
        ShowWindow(window, SW_SHOWNORMAL); UpdateWindow(window);
        if (*warning || *display_warning) SetWindowTextA(control(&ui, ID_STATUS), *warning ? warning : display_warning);
        SetFocus(control(&ui, IDOK));
        while (!ui.done && GetMessageA(&message, NULL, 0, 0) > 0) {
            if (ui.capture && keyboard_group(&ui)) {
                int vk = 0;
                if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) {
                    if (message.wParam == VK_ESCAPE) {
                        ui.capture = 0; SetWindowTextA(control(&ui, ID_STATUS), "Capture cancelled."); help_show(&ui, ID_CAPTURE); continue;
                    }
                    vk = (int)message.wParam;
                }
                if (message.message == WM_LBUTTONDOWN) vk = VK_LBUTTON;
                if (message.message == WM_RBUTTONDOWN) vk = VK_RBUTTON;
                if (message.message == WM_MBUTTONDOWN) vk = VK_MBUTTON;
                if (message.message == WM_XBUTTONDOWN) vk = HIWORD(message.wParam) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
                if (vk > 0 && vk <= 255) { binding_set(&ui, vk); continue; }
            } else if (ui.capture && message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
                ui.capture = 0; SetWindowTextA(control(&ui, ID_STATUS), "Capture cancelled."); help_show(&ui, ID_CAPTURE); continue;
            }
            if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN && !ui.capture && IsChild(window, message.hwnd)) {
                /* The push buttons are owner-drawn, so the dialog manager no longer finds a default
                 * one: Enter presses the focused button, or Play from any other control (but a
                 * dropped-down list keeps its Enter to choose an item). */
                HWND focus = GetFocus();
                char kind[32] = "";
                if (focus) GetClassNameA(focus, kind, sizeof kind);
                if (focus && !_stricmp(kind, "Button") && is_push_button(GetDlgCtrlID(focus))) {
                    SendMessageA(focus, BM_CLICK, 0, 0); continue;
                }
                if (focus && !(!_stricmp(kind, "ComboBox") && SendMessageA(focus, CB_GETDROPPEDSTATE, 0, 0)) &&
                    _stricmp(kind, "Edit") != 0 && _stricmp(kind, "ListBox") != 0) {
                    SendMessageA(window, WM_COMMAND, IDOK, 0); continue;
                }
            }
            if (!IsDialogMessageA(window, &message)) { TranslateMessage(&message); DispatchMessageA(&message); }
        }
        if (ui.font) DeleteObject(ui.font); if (ui.heading) DeleteObject(ui.heading); if (ui.section) DeleteObject(ui.section);
        if (ui.accent) DeleteObject(ui.accent); if (ui.tab_idle) DeleteObject(ui.tab_idle);
        if (ui.banner) DeleteObject(ui.banner); if (ui.band_brush) DeleteObject(ui.band_brush);
        if (ui.card_brush) DeleteObject(ui.card_brush);
        if (ui.smoke || !ui.result) return 0;
    } else if (!mm3_launcher_config_apply(&ui.config, warning, sizeof warning)) {
        fprintf(stderr, "[MM3_LAUNCHER] %s\n", warning); return 0;
    }
    if (!bootstrap(warning, sizeof warning)) { fprintf(stderr, "[MM3_LAUNCHER] %s\n", warning); return 0; }
    return 1;
}

#endif /* _WIN32 */
