#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <wchar.h>
#include "mm3_display_config.h"
#include "mm3_launcher_config.h"
#include "mm3_performance_profile.h"
#include "../tools/xboxrecomp/src/input/input_bindings.h"

const MM3LauncherOptionInfo mm3_launcher_options[MM3_LAUNCH_OPTION_COUNT] = {
    {"RECOMP_KEYBOARD", "Enable keyboard controls (player 1)", 1},
    {"MM3_MOD_WIDESCREEN", "Widescreen view and HUD", 1},
    {"MM3_MOD_DRAW_DISTANCE", "Longer view distance", 1},
    {"MM3_MOD_SKY", "Smooth skyline", 1},
    {"MM3_MOD_CAR_LIGHTING", "Improved car lights", 1},
    {"MM3_MOD_LAMP_LIGHTING", "Improved street lamps", 1},
    {"MM3_MOD_WORLD_LIGHTING", "Improved world lighting", 1},
    {"MM3_UNLOCK_ALL_CARS", "Unlock all vehicles", 0},
    {"MM3_MOD_DEV_TOOLS", "Retail developer tools", 0},
    {"MM3_DEV_HUD", "Developer HUD", 0},
    {"MM3_DEBUG_MENU", "Developer menu", 0},
    {"MM3_EXTENDED_CAMERAS", "Extended camera modes", 0},
    {"MM3_E3_PRESET", "E3 demonstration preset", 0},
    {"RECOMP_LOADING_SPINNER", "Loading animation", 1},
    {"MM3_NATIVE_FOG", "Native depth fog", 1},
    {"RECOMP_APU_DSP", "Accurate sound processor", 1},
    {"RECOMP_NET", "System Link networking", 0},
    {"MM3_HUD_NORTH_MARKER", "Compass pins on minimap", 0},
    {"MM3_HUD_RACE_ARROW", "Race direction arrow", 0},
    {"MM3_ROUTE_NAVIGATION", "Route line on the map", 1},
    {"MM3_DRAFTING", "Slipstream drafting", 0},
    {"MM3_ROLL_GUARD", "Rollover assist", 0},
    {"MM3_AI_ALL_CARS", "Circuit AI uses all cars", 1},
    {"MM3_IMPROVED", "Improved look", 1},
    {"MM3_GRAPHICS_MENU", "In-game Graphics menu", 1},
    {"MM3_EXTRA_CIRCUITS", "Extra circuit races", 1},
    {"MM3_EXTRA_CARS", "Extra installed cars", 1},
    {"MM3_DLC_RACE_INFO", "DLC race names and pictures", 1},
    {"MM3_FALLING_TREES", "Trees fall over when hit", 1},
    {"MM3_EXHAUST_TRIANGLES", "Exhaust smoke", 0},
    {"MM3_GAMEPLAY_MODS", "Modded gameplay", 0},
    {"MM3_MENU_QUIT", "Quit in the main menu", 1},
    {"MM3_SAME_CAR", "Opponents match your car", 0},
    {"MM3_FREE_CAMERA", "Free camera", 1},
    {"MM3_PHOTO_MODE", "Photo mode", 1},
    {"MM3_MOD_SKIP_INTRO", "Skip intro movies", 1},
    {"MM3_SOFT_CAR_REFLECTIONS", "Softer car paint reflections", 1},
    {"MM3_RENDERER_VULKAN", "Vulkan renderer (instead of DirectX 11)", 0},
    {"MM3_NO_GPU_WAIT", "Don't wait for the GPU (slow GPUs)", 0},
    {"MM3_PRELOAD_SHADERS", "Load all shaders before playing (Vulkan)", 1},
    {"RECOMP_APU_HRTF", "3D headphone sound (HRTF)", 1},
    {"MM3_UNLOCK_ALL_PAINTS", "Unlock all paint jobs", 0},
    {"MM3_DIGITAL_SPEEDO", "Digital speedometer (as in split screen)", 0},
    {"MM3_UNLOCK_ALL_RACES", "Unlock all races and jobs", 0},
    {"MM3_STUTTER_LOG", "Detailed log (for bug reports)", 0},
    {"MM3_AI_FULL_DETAIL", "Opponents use full-detail cars", 0}
};

typedef struct { int option; const char *value; } MM3ForcedOption;
/* The Original look (MM3_IMPROVED=0): the Xbox's own visuals, menus and HUD;
 * the graphics and audio upgrades (widescreen, skyline, native fog, sound
 * processor) stay as chosen. Nothing here changes the gameplay. */
static const MM3ForcedOption original_look[] = {
    {MM3_LAUNCH_DISTANCE, "0"}, {MM3_LAUNCH_CAR_LIGHT, "0"}, {MM3_LAUNCH_LAMP_LIGHT, "0"},
    {MM3_LAUNCH_WORLD_LIGHT, "0"}, {MM3_LAUNCH_LOADING, "0"},
    {MM3_LAUNCH_NORTH_MARKER, "1"}, {MM3_LAUNCH_GRAPHICS_MENU, "0"}, {MM3_LAUNCH_DLC_INFO, "0"},
    {MM3_LAUNCH_EXHAUST, "0"}, {MM3_LAUNCH_QUIT, "0"}, {MM3_LAUNCH_DIGITAL, "0"}
};
/* Xbox gameplay (MM3_GAMEPLAY_MODS=0): driving, races, cars, progression and
 * navigation as on the Xbox. No driving assists, falling trees, circuits,
 * extra cars, unlocks or developer commands; the game's own race arrow and no
 * route line (the retail minimap too: mm3_minimap_improved). */
static const MM3ForcedOption xbox_gameplay[] = {
    {MM3_LAUNCH_DRAFTING, "0"}, {MM3_LAUNCH_ROLL_GUARD, "0"}, {MM3_LAUNCH_TREES, "0"},
    {MM3_LAUNCH_CIRCUITS, "0"}, {MM3_LAUNCH_EXTRA_CARS, "0"}, {MM3_LAUNCH_AI_ALL_CARS, "0"},
    {MM3_LAUNCH_UNLOCK, "0"}, {MM3_LAUNCH_ROUTE_NAVIGATION, "0"}, {MM3_LAUNCH_RACE_ARROW, "1"},
    {MM3_LAUNCH_DEV_TOOLS, "0"}, {MM3_LAUNCH_DEV_HUD, "0"}, {MM3_LAUNCH_DEBUG_MENU, "0"},
    {MM3_LAUNCH_CAMERAS, "0"}, {MM3_LAUNCH_E3, "0"}, {MM3_LAUNCH_SAME_CAR, "0"},
    {MM3_LAUNCH_FREE_CAMERA, "0"}, {MM3_LAUNCH_PAINTS, "0"}, {MM3_LAUNCH_RACES, "0"},
    {MM3_LAUNCH_AI_DETAIL, "0"}
};

/* The launcher saves every option, so a changed default would never reach a
 * saved file. Files from before this revision get these options back at
 * their new default once. Revision 2: drafting and the rollover assist change
 * how cars drive, so they start off, as on the Xbox. */
#define SETTINGS_REVISION 2
static const int revision_defaults[] = {MM3_LAUNCH_DRAFTING, MM3_LAUNCH_ROLL_GUARD};

int mm3_launcher_option_master(int option)
{
    for (size_t i = 0; i < sizeof original_look / sizeof original_look[0]; ++i)
        if (original_look[i].option == option) return MM3_LAUNCH_IMPROVED;
    for (size_t i = 0; i < sizeof xbox_gameplay / sizeof xbox_gameplay[0]; ++i)
        if (xbox_gameplay[i].option == option) return MM3_LAUNCH_GAMEPLAY;
    return -1;
}
const int mm3_launcher_camera_keys[MM3_LAUNCHER_CAMERA_KEYS] = {
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x2D, 0x2E, 0x24, 0x23, 0x21, 0x22
};
const char *const mm3_launcher_camera_key_names[MM3_LAUNCHER_CAMERA_KEYS] = {
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "Insert", "Delete", "Home", "End", "Page Up", "Page Down"
};
static int camera_key_valid(int vk)
{
    for (int i = 0; i < MM3_LAUNCHER_CAMERA_KEYS; ++i) if (mm3_launcher_camera_keys[i] == vk) return 1;
    return 0;
}
const char *const mm3_launcher_key_names[MM3_LAUNCHER_KEYS] = {
    "A", "B", "X", "Y", "WHITE", "BLACK", "LT", "RT", "START", "BACK",
    "UP", "DOWN", "LEFT", "RIGHT", "LS", "RS", "LX-", "LX+", "LY-", "LY+",
    "RX-", "RX+", "RY-", "RY+"
};
const char *const mm3_launcher_drive_names[MM3_LAUNCHER_DRIVE_KEYS] = {
    "THROTTLE", "BRAKE", "LEFT", "RIGHT", "HANDBRAKE", "GEAR_UP", "GEAR_DOWN", "CAMERA"
};
const char *const mm3_launcher_pad_names[MM3_LAUNCHER_PAD_INPUTS] = {
    "A", "B", "X", "Y", "BLACK", "WHITE", "START", "BACK", "LS", "RS",
    "UP", "DOWN", "LEFT", "RIGHT", "LT", "RT"
};
const char *const mm3_launcher_pad_sources[MM3_LAUNCHER_PAD_SOURCES] = {
    "A", "B", "X", "Y", "LB", "RB", "START", "BACK", "LS", "RS",
    "UP", "DOWN", "LEFT", "RIGHT", "LT", "RT", "NONE"
};

static void error_set(char *error, size_t capacity, const char *message)
{
    if (error && capacity) snprintf(error, capacity, "%s", message);
}
static char *trim(char *text)
{
    char *end;
    while (isspace((unsigned char)*text)) ++text;
    end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) --end;
    *end = 0;
    return text;
}
static int integer(const char *text, long minimum, long maximum, int *result)
{
    char *end;
    long value;
    errno = 0;
    value = strtol(text, &end, 10);
    if (text == end || errno || *end || value < minimum || value > maximum) return 0;
    *result = (int)value;
    return 1;
}

static int wheel_device_valid(const char *device)
{
    if (!*device) return 1;
    if (strlen(device) != 9 || device[4] != ':' ||
        !strncmp(device, "0000", 4) || !strcmp(device + 5, "0000")) return 0;
    for (int i = 0; i < 9; ++i)
        if (i != 4 && !isxdigit((unsigned char)device[i])) return 0;
    return 1;
}

static int wheel_axes_format(const char *text, char *axes_text, size_t capacity)
{
    int axes[3];
    if (text[strspn(text, "0123456789+-, \t")]) return 0;
    for (int i = 0; i < 3; ++i) {
        char *end;
        text += strspn(text, " \t");
        const char *digits = text + (*text == '-' || *text == '+');
        size_t count = strspn(digits, "0123456789");
        if (count < 1 || count > 3) return 0;
        errno = 0;
        long value = strtol(text, &end, 10);
        end += strspn(end, " \t");
        if (end == text || errno || !value || value < -255 || value > 255 ||
            *end != (i < 2 ? ',' : '\0')) return 0;
        axes[i] = (int)value;
        text = end + 1;
    }
    if (abs(axes[0]) == abs(axes[1]) || abs(axes[0]) == abs(axes[2]) || abs(axes[1]) == abs(axes[2])) return 0;
    int length = snprintf(axes_text, capacity, "%d,%d,%d", axes[0], axes[1], axes[2]);
    return length >= 0 && (size_t)length < capacity;
}

/* "A:3,B:1,...": Xbox button, then the wheel's button number (0 none), as
 * wheel_input.h reads RECOMP_WHEEL_BUTTONS. Names left out keep their value. */
static int wheel_buttons_parse(const char *text, int *buttons)
{
    int parsed[MM3_LAUNCHER_WHEEL_BUTTONS];
    memcpy(parsed, buttons, sizeof parsed);
    while (*text) {
        size_t length = strcspn(text, ":");
        int target = -1, number;
        char digits[8];
        for (int i = 0; i < MM3_LAUNCHER_WHEEL_BUTTONS; ++i)
            if (length == strlen(mm3_launcher_pad_names[i]) && !_strnicmp(text, mm3_launcher_pad_names[i], length))
                target = i;
        if (target < 0 || text[length] != ':') return 0;
        text += length + 1;
        length = strcspn(text, ",");
        if (!length || length >= sizeof digits) return 0;
        memcpy(digits, text, length);
        digits[length] = 0;
        if (!integer(digits, 0, MM3_LAUNCHER_WHEEL_BUTTON_MAX, &number)) return 0;
        parsed[target] = number;
        text += length + (text[length] == ',');
    }
    memcpy(buttons, parsed, sizeof parsed);
    return 1;
}
static void wheel_buttons_format(char *text, size_t capacity, const int *buttons)
{
    size_t at = 0;
    text[0] = 0;
    for (int i = 0; i < MM3_LAUNCHER_WHEEL_BUTTONS && at < capacity; ++i)
        at += (size_t)snprintf(text + at, capacity - at, "%s%s:%d", i ? "," : "", mm3_launcher_pad_names[i], buttons[i]);
}

static int peers_valid(const char *value)
{
    const char *at = value;
    int count = 0;
    if (strlen(value) >= 512) return 0;
    while (*at) {
        const char *colon, *comma;
        char port[8];
        size_t size;
        int number;
        if (++count > 8) return 0;
        comma = strchr(at, ',');
        if (!comma) comma = at + strlen(at);
        colon = memchr(at, ':', (size_t)(comma - at));
        if (!colon || colon == at || colon - at > 253) return 0;
        for (const char *p = at; p < colon; ++p)
            if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-' && *p != '_') return 0;
        size = (size_t)(comma - colon - 1);
        if (!size || size >= sizeof port) return 0;
        for (const char *p = colon + 1; p < comma; ++p)
            if (*p < '0' || *p > '9') return 0;
        memcpy(port, colon + 1, size); port[size] = 0;
        if (!integer(port, 1, 65535, &number)) return 0;
        at = *comma ? comma + 1 : comma;
        if (*comma && !*at) return 0;
    }
    return 1;
}

const char *const mm3_launcher_player_names[2][MM3_LAUNCHER_PLAYER1_CHOICES] = {
    {"Controller 1 + keyboard", "Controller 1", "Keyboard (arrows)", "Keyboard 2 (WASD)", "Controller 2"},
    {"Controller 2", "Controller 1", "Keyboard (arrows)", "Keyboard 2 (WASD)", NULL}
};
/* Each choice's controller (-1 none) and keyboard set (0 none, 1, 2), and the
 * RECOMP_INPUT_Pn text the toolkit reads (src/input/input_bindings.h). */
static const struct { int pad, keys; const char *text; } player_sources[2][MM3_LAUNCHER_PLAYER1_CHOICES] = {
    {{0, 1, "PAD1+KEYS1"}, {0, 0, "PAD1"}, {-1, 1, "KEYS1"}, {-1, 2, "KEYS2"}, {1, 0, "PAD2"}},
    {{1, 0, "PAD2"}, {0, 0, "PAD1"}, {-1, 1, "KEYS1"}, {-1, 2, "KEYS2"}, {-1, 0, NULL}}
};

static int players_clash(int player1, int player2)
{
    int pad = player_sources[0][player1].pad, keys = player_sources[0][player1].keys;
    return (pad >= 0 && pad == player_sources[1][player2].pad) ||
           (player1 != 0 && keys && keys == player_sources[1][player2].keys);
}

int mm3_launcher_player1_for(int player1, int player2)
{
    if (player1 < 0 || player1 >= MM3_LAUNCHER_PLAYER1_CHOICES || player2 < 0 ||
        player2 >= MM3_LAUNCHER_PLAYER2_CHOICES) return 0;
    for (int i = 0; i < MM3_LAUNCHER_PLAYER1_CHOICES && players_clash(player1, player2); ++i)
        player1 = i;
    return player1;
}

int mm3_launcher_players_share_keyboard(int player1, int player2, int keyboard)
{
    int first, second;
    player1 = mm3_launcher_player1_for(player1, player2);
    if (player2 < 0 || player2 >= MM3_LAUNCHER_PLAYER2_CHOICES) return 0;
    first = (player_sources[0][player1].keys == 1 && (player1 || keyboard)) || player_sources[1][player2].keys == 1;
    second = player_sources[0][player1].keys == 2 || player_sources[1][player2].keys == 2;
    return first && second;
}

static void keyboard1_defaults(XbInputBindings *map, int right)
{
    if (right) xb_bindings_defaults_right(map);
    else xb_bindings_defaults(map);
}

int mm3_launcher_keyboard1_is(const MM3LauncherConfig *config, int right)
{
    XbInputBindings map;
    keyboard1_defaults(&map, right);
    for (int i = 0; i < MM3_LAUNCHER_KEYS; ++i) if (config->keys[i] != map.keys[i]) return 0;
    for (int i = 0; i < MM3_LAUNCHER_DRIVE_KEYS; ++i) if (config->drive_keys[i] != map.drive[i]) return 0;
    return 1;
}

void mm3_launcher_keyboard1_set(MM3LauncherConfig *config, int right)
{
    XbInputBindings map;
    keyboard1_defaults(&map, right);
    for (int i = 0; i < MM3_LAUNCHER_KEYS; ++i) config->keys[i] = map.keys[i];
    for (int i = 0; i < MM3_LAUNCHER_DRIVE_KEYS; ++i) config->drive_keys[i] = map.drive[i];
}

void mm3_launcher_config_defaults(MM3LauncherConfig *config)
{
    XbInputBindings bindings, second;
    xb_bindings_defaults(&bindings);
    xb_bindings_defaults_keys2(&second);
    memset(config, 0, sizeof *config);
    for (int i = 0; i < MM3_LAUNCH_OPTION_COUNT; ++i)
        config->option[i] = mm3_launcher_options[i].default_value;
    {
        /* The sound switches follow the performance profile in force (Lowest on a
         * 2-core PC turns both off); a saved launcher.ini still decides. */
        const MM3PerformanceProfile *profile = mm3_performance_profile(getenv("MM3_PERFORMANCE_PROFILE"));
        config->option[MM3_LAUNCH_DSP] = atoi(profile->apu_dsp) != 0;
        config->option[MM3_LAUNCH_HRTF] = atoi(profile->apu_hrtf) != 0;
#ifndef _WIN32
        /* Linux (and the Steam Deck): on, as in 2.6.3, where waiting for the GPU every frame was the slowdown. */
        config->option[MM3_LAUNCH_NO_GPU_WAIT] = 1;
#else
        /* Windows: the Lowest profile (a slow integrated GPU) does not wait either. */
        config->option[MM3_LAUNCH_NO_GPU_WAIT] = profile->no_gpu_wait;
#endif
    }
    for (int i = 0; i < MM3_LAUNCHER_KEYS; ++i) config->keys[i] = bindings.keys[i];
    for (int i = 0; i < MM3_LAUNCHER_DRIVE_KEYS; ++i) config->drive_keys[i] = bindings.drive[i];
    for (int i = 0; i < MM3_LAUNCHER_PAD_INPUTS; ++i) config->pad[i] = bindings.pad[i];
    for (int i = 0; i < MM3_LAUNCHER_KEYS; ++i) config->keys2[i] = second.keys[i];
    for (int i = 0; i < MM3_LAUNCHER_DRIVE_KEYS; ++i) config->drive_keys2[i] = second.drive[i];
    config->controller_count = 0;   /* automatic: one per connected controller */
    strcpy(config->wheel_axes, "1,-2,-3");
    for (int i = 0; i < MM3_LAUNCHER_WHEEL_BUTTONS; ++i) config->wheel_buttons[i] = i + 1;
    config->network_port = 3075;
    config->damage_percent = config->own_damage_percent = 100;
    config->ai_level = 5;
    config->free_camera_key = 0x77;   /* F8 */
}

static int key_valid(int vk) { return vk >= 0 && vk <= 255 && vk != VK_F10 && vk != VK_F11; }

int mm3_launcher_config_valid(const MM3LauncherConfig *config)
{
    char axes[sizeof config->wheel_axes];
    if (!config || config->skip_launcher < 0 || config->skip_launcher > 1 ||
        config->wheel_enabled < 0 || config->wheel_enabled > 1 ||
        config->wheel_ffb < 0 || config->wheel_ffb > 25 ||
        config->wheel_rotation < 0 || config->wheel_rotation > 3600 ||
        !memchr(config->wheel_device, 0, sizeof config->wheel_device) || !wheel_device_valid(config->wheel_device) ||
        !memchr(config->wheel_axes, 0, sizeof config->wheel_axes) ||
        !wheel_axes_format(config->wheel_axes, axes, sizeof axes) || strcmp(config->wheel_axes, axes) ||
        config->controller_count < 0 || config->controller_count > 4 ||
        (config->fov_degrees != 0 &&
        (config->fov_degrees < 60 || config->fov_degrees > 110)) ||
        config->damage_percent < 0 || config->damage_percent > 400 ||
        config->own_damage_percent < 0 || config->own_damage_percent > 400 ||
        config->ai_level < 0 || config->ai_level > 9 || !camera_key_valid(config->free_camera_key) ||
        config->network_port < 1 || config->network_port > 65535 ||
        !memchr(config->peers, 0, sizeof config->peers) || !peers_valid(config->peers)) return 0;
    for (int i = 0; i < MM3_LAUNCH_OPTION_COUNT; ++i)
        if (config->option[i] < 0 || config->option[i] > 1) return 0;
    for (int i = 0; i < MM3_LAUNCHER_KEYS; ++i)
        if (!key_valid(config->keys[i]) || !key_valid(config->keys2[i])) return 0;
    for (int i = 0; i < MM3_LAUNCHER_DRIVE_KEYS; ++i)
        if (!key_valid(config->drive_keys[i]) || !key_valid(config->drive_keys2[i])) return 0;
    if (config->player1 < 0 || config->player1 >= MM3_LAUNCHER_PLAYER1_CHOICES ||
        config->player2 < 0 || config->player2 >= MM3_LAUNCHER_PLAYER2_CHOICES) return 0;
    for (int i = 0; i < MM3_LAUNCHER_PAD_INPUTS; ++i)
        if (config->pad[i] < 0 || config->pad[i] >= MM3_LAUNCHER_PAD_SOURCES) return 0;
    for (int i = 0; i < MM3_LAUNCHER_WHEEL_BUTTONS; ++i)
        if (config->wheel_buttons[i] < 0 || config->wheel_buttons[i] > MM3_LAUNCHER_WHEEL_BUTTON_MAX) return 0;
    return 1;
}

static int parse_map(const char *value, int *map, int count,
                     const char *const *names, int pad)
{
    uint16_t copy[MM3_LAUNCHER_KEYS];
    for (int i = 0; i < count; ++i) copy[i] = (uint16_t)(pad && map[i] == 16 ? XB_PAD_NONE : map[i]);
    if (!xb_bindings_parse(value, names, (unsigned)count, copy, pad)) return 0;
    for (int i = 0; i < count; ++i)
        if (!pad && (copy[i] == VK_F10 || copy[i] == VK_F11)) return 0;
    for (int i = 0; i < count; ++i) map[i] = pad && copy[i] == XB_PAD_NONE ? 16 : copy[i];
    return 1;
}

int mm3_launcher_config_assign(MM3LauncherConfig *config, const char *key, const char *value)
{
    int number;
    if (!config || !key || !value) return 0;
    for (int i = 0; i < MM3_LAUNCH_OPTION_COUNT; ++i) {
        if (strcmp(key, mm3_launcher_options[i].key)) continue;
        if (i == MM3_LAUNCH_NETWORK && (!*value || !_stricmp(value, "off"))) number = 0;
        else if (i == MM3_LAUNCH_NETWORK && !_stricmp(value, "nat")) number = 1;
        else if (!integer(value, 0, 1, &number)) return 0;
        config->option[i] = number;
        return 1;
    }
    if (!strcmp(key, "MM3_SKIP_LAUNCHER"))
        return integer(value, 0, 1, &config->skip_launcher);
    if (!strcmp(key, "MM3_WHEEL_ENABLED"))
        return integer(value, 0, 1, &config->wheel_enabled);
    if (!strcmp(key, "MM3_WHEEL_FFB"))
        return integer(value, 0, 25, &config->wheel_ffb);
    if (!strcmp(key, "MM3_WHEEL_ROTATION"))
        return integer(value, 0, 3600, &config->wheel_rotation);
    if (!strcmp(key, "MM3_WHEEL_DEVICE")) {
        char device[sizeof config->wheel_device] = {0};
        value += strspn(value, " \t");
        size_t length = strcspn(value, " \t");
        if (length >= sizeof device || value[length + strspn(value + length, " \t")]) return 0;
        for (size_t i = 0; i < length; ++i) device[i] = (char)tolower((unsigned char)value[i]);
        if (!wheel_device_valid(device)) return 0;
        memcpy(config->wheel_device, device, sizeof device);
        return 1;
    }
    if (!strcmp(key, "MM3_WHEEL_AXES")) {
        char axes[sizeof config->wheel_axes] = {0};
        if (!wheel_axes_format(value, axes, sizeof axes)) return 0;
        memcpy(config->wheel_axes, axes, sizeof axes);
        return 1;
    }
    if (!strcmp(key, "MM3_WHEEL_BUTTONS"))
        return wheel_buttons_parse(value, config->wheel_buttons);
    if (!strcmp(key, "MM3_FOV_DEGREES")) {
        if (!*value) number = 0;
        else if (!integer(value, 0, 110, &number) || (number && number < 60)) return 0;
        config->fov_degrees = number; return 1;
    }
    if (!strcmp(key, "MM3_DAMAGE_PERCENT")) {
        if (!integer(value, 0, 400, &number)) return 0;
        config->damage_percent = number; return 1;
    }
    if (!strcmp(key, "MM3_OWN_DAMAGE_PERCENT")) {
        if (!integer(value, 0, 400, &number)) return 0;
        config->own_damage_percent = number; return 1;
    }
    if (!strcmp(key, "MM3_AI_LEVEL")) {
        if (!integer(value, 0, 9, &number)) return 0;
        config->ai_level = number; return 1;
    }
    if (!strcmp(key, "MM3_FREE_CAMERA_KEY")) {
        if (!integer(value, 1, 255, &number) || !camera_key_valid(number)) return 0;
        config->free_camera_key = number; return 1;
    }
    if (!strcmp(key, "RECOMP_USB_PADS")) {
        if (!strncmp(value, "auto", 4)) { config->controller_count = 0; return 1; }
        if (!integer(value, 0, 4, &number)) return 0;
        config->controller_count = number; return 1;
    }
    if (!strcmp(key, "RECOMP_NET_PORT")) {
        if (!integer(value, 1, 65535, &number)) return 0;
        config->network_port = number; return 1;
    }
    if (!strcmp(key, "RECOMP_NET_PEERS")) {
        if (!peers_valid(value)) return 0;
        strcpy(config->peers, value); return 1;
    }
    if (!strcmp(key, "RECOMP_KEYMAP"))
        return parse_map(value, config->keys, MM3_LAUNCHER_KEYS, mm3_launcher_key_names, 0);
    if (!strcmp(key, "MM3_DRIVE_KEYMAP"))
        return parse_map(value, config->drive_keys, MM3_LAUNCHER_DRIVE_KEYS, mm3_launcher_drive_names, 0);
    if (!strcmp(key, "RECOMP_PADMAP"))
        return parse_map(value, config->pad, MM3_LAUNCHER_PAD_INPUTS, mm3_launcher_pad_names, 1);
    if (!strcmp(key, "RECOMP_KEYMAP2"))
        return parse_map(value, config->keys2, MM3_LAUNCHER_KEYS, mm3_launcher_key_names, 0);
    if (!strcmp(key, "MM3_DRIVE_KEYMAP2"))
        return parse_map(value, config->drive_keys2, MM3_LAUNCHER_DRIVE_KEYS, mm3_launcher_drive_names, 0);
    if (!strcmp(key, "MM3_PLAYER1_INPUT")) {
        if (!integer(value, 0, MM3_LAUNCHER_PLAYER1_CHOICES - 1, &number)) return 0;
        config->player1 = number; return 1;
    }
    if (!strcmp(key, "MM3_PLAYER2_INPUT")) {
        if (!integer(value, 0, MM3_LAUNCHER_PLAYER2_CHOICES - 1, &number)) return 0;
        config->player2 = number; return 1;
    }
    return 0;
}

int mm3_launcher_config_path(char *path, size_t capacity, char *error, size_t error_capacity)
{
    char display[32768], *separator;
    int length;
    error_set(error, error_capacity, "");
#ifdef _WIN32
    const wchar_t *override = _wgetenv(L"MM3_LAUNCHER_CONFIG");
    if (override && *override) {
        if (capacity <= INT_MAX && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
            override, -1, path, (int)capacity, NULL, NULL)) return 1;
        error_set(error, error_capacity, "Launcher settings path is too long or invalid."); return 0;
    }
#else
    const char *override = getenv("MM3_LAUNCHER_CONFIG");
    if (override && *override) {
        if (strlen(override) < capacity) { strcpy(path, override); return 1; }
        error_set(error, error_capacity, "Launcher settings path is too long."); return 0;
    }
#endif
    if (!mm3_display_settings_path(display, sizeof display, error, error_capacity)) return 0;
    separator = strrchr(display, '\\');
    { char *other = strrchr(display, '/'); if (other && (!separator || other > separator)) separator = other; }
    if (separator) separator[1] = 0; else display[0] = 0;
    length = snprintf(path, capacity, "%slauncher.ini", display);
    if (length >= 0 && (size_t)length < capacity) return 1;
    error_set(error, error_capacity, "Launcher settings path is too long."); return 0;
}

/* The first Keyboard 2 layout (G = A, H = B, T, Y, 6, V, 4, 5, Tab, 2, W/A/S/D, B, N) shared
 * keys with the first keyboard; a saved copy of it exactly becomes today's left half. */
static void keys2_first_layout_update(MM3LauncherConfig *config)
{
    static const int keys[MM3_LAUNCHER_KEYS] = {'G', 'H', 'T', 'Y', '6', 'V', '4', '5', 0x09, '2',
                                                'W', 'S', 'A', 'D', 'B', 'N', 0, 0, 0, 0, 0, 0, 0, 0};
    static const int drive[MM3_LAUNCHER_DRIVE_KEYS] = {'W', 'S', 'A', 'D', 0, 0, 0, 0};
    XbInputBindings second;
    if (memcmp(config->keys2, keys, sizeof keys) || memcmp(config->drive_keys2, drive, sizeof drive)) return;
    xb_bindings_defaults_keys2(&second);
    for (int i = 0; i < MM3_LAUNCHER_KEYS; ++i) config->keys2[i] = second.keys[i];
    for (int i = 0; i < MM3_LAUNCHER_DRIVE_KEYS; ++i) config->drive_keys2[i] = second.drive[i];
}

int mm3_launcher_config_load(MM3LauncherConfig *config, char *error, size_t capacity)
{
    char path[32768], line[2048];
    FILE *file;
    int failed, revision = 1;
    error_set(error, capacity, "");
    if (!mm3_launcher_config_path(path, sizeof path, error, capacity)) return 0;
#ifdef _WIN32
    wchar_t wide[32768];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 32768)) return 0;
    file = _wfopen(wide, L"rb");
#else
    file = fopen(path, "rb");
#endif
    if (!file) {
        if (errno == ENOENT) return 1;
        error_set(error, capacity, "Cannot read launcher settings."); return 0;
    }
    while (fgets(line, sizeof line, file)) {
        char *key, *value, *equals;
        if (!strchr(line, '\n') && !feof(file)) {
            int ch; do { ch = fgetc(file); } while (ch != '\n' && ch != EOF);
            continue;
        }
        key = trim(line);
        if (!*key || *key == '#' || *key == ';' || *key == '[') continue;
        equals = strchr(key, '=');
        if (!equals) continue;
        *equals = 0; key = trim(key); value = trim(equals + 1);
        /* Settings this launcher no longer has (the typed cheat codes) are
         * dropped quietly; the next save leaves them out. MM3_AI_STOP_FINISH
         * (Opponents stop before the finish) became F10's Freeze opponents;
         * MM3_MOD_FLARE_DEPTH (Flares hide behind objects) cut the road's lamp
         * reflections once the game's own flare visibility worked (issue #25);
         * MM3_TIME_PERCENT (Time limits) became F10's Stop the time limit. */
        if (!strcmp(key, "MM3_CHEAT_CODES") || !strcmp(key, "MM3_AI_STOP_FINISH") ||
            !strcmp(key, "MM3_MOD_FLARE_DEPTH") || !strcmp(key, "MM3_TIME_PERCENT")) continue;
        if (!strcmp(key, "MM3_SETTINGS_REVISION")) {
            if (!integer(value, 1, INT_MAX, &revision))
                error_set(error, capacity, "Some unknown or invalid launcher settings were ignored.");
            continue;
        }
        if (!mm3_launcher_config_assign(config, key, value))
            error_set(error, capacity, "Some unknown or invalid launcher settings were ignored.");
    }
    failed = ferror(file);
    if (fclose(file)) failed = 1;
    if (failed) error_set(error, capacity, "Cannot finish reading launcher settings.");
    else keys2_first_layout_update(config);
    if (!failed && revision < SETTINGS_REVISION)
        for (size_t i = 0; i < sizeof revision_defaults / sizeof revision_defaults[0]; ++i)
            config->option[revision_defaults[i]] = mm3_launcher_options[revision_defaults[i]].default_value;
    return !failed;
}

static int format_map(char *text, size_t capacity, const int *map, int count,
                       const char *const *names, int pad)
{
    size_t at = 0;
    for (int i = 0; i < count; ++i) {
        int written;
        if (pad) written = snprintf(text + at, capacity - at, "%s%s:%s", i ? "," : "", names[i],
                                     mm3_launcher_pad_sources[map[i]]);
        else written = snprintf(text + at, capacity - at, "%s%s:%02X", i ? "," : "", names[i], map[i]);
        if (written < 0 || (size_t)written >= capacity - at) return 0;
        at += (size_t)written;
    }
    return 1;
}

int mm3_launcher_config_save(const MM3LauncherConfig *config, char *error, size_t capacity)
{
    char path[32768], keys[1024], drive[512], pad[512], keys2[1024], drive2[512], wheel_buttons[160];
#ifdef _WIN32
    wchar_t wide[32768], temporary[32768], parent[32768], *slash;
    static volatile LONG sequence;
    HANDLE handle;
    FILE *file;
    int descriptor, failed = 0;
    error_set(error, capacity, "");
    if (!mm3_launcher_config_valid(config)) {
        error_set(error, capacity, "Invalid launcher settings; preferences were not saved."); return 0;
    }
    if (!mm3_launcher_config_path(path, sizeof path, error, capacity) ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 32768)) return 0;
    wcscpy(parent, wide); slash = wcsrchr(parent, L'\\');
    if (!slash) slash = wcsrchr(parent, L'/');
    if (slash) { *slash = 0; CreateDirectoryW(parent, NULL); }
    if (swprintf(temporary, 32768, L"%ls.%lu.%lu.tmp", wide, GetCurrentProcessId(),
                 (unsigned long)InterlockedIncrement(&sequence)) < 0) {
        error_set(error, capacity, "Launcher settings path is too long."); return 0;
    }
    handle = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        error_set(error, capacity, "Cannot create temporary launcher settings."); return 0;
    }
    descriptor = _open_osfhandle((intptr_t)handle, _O_WRONLY | _O_BINARY);
    file = descriptor >= 0 ? _fdopen(descriptor, "wb") : NULL;
    if (!file) {
        if (descriptor >= 0) _close(descriptor); else CloseHandle(handle);
        DeleteFileW(temporary); error_set(error, capacity, "Cannot write launcher settings."); return 0;
    }
#else
    static volatile LONG sequence;
    FILE *file;
    int failed = 0;
    char temporary[32800], parent[32768], *slash;
    error_set(error, capacity, "");
    if (!mm3_launcher_config_valid(config)) {
        error_set(error, capacity, "Invalid launcher settings; preferences were not saved."); return 0;
    }
    if (!mm3_launcher_config_path(path, sizeof path, error, capacity)) return 0;
    strcpy(parent, path); slash = strrchr(parent, '/');
    if (slash) { *slash = 0; mkdir(parent, 0755); }
    if (snprintf(temporary, sizeof temporary, "%s.%lu.%lu.tmp", path, (unsigned long)getpid(),
                 (unsigned long)InterlockedIncrement(&sequence)) >= (int)sizeof temporary) {
        error_set(error, capacity, "Launcher settings path is too long."); return 0;
    }
    file = fopen(temporary, "wbx");
    if (!file) { error_set(error, capacity, "Cannot create temporary launcher settings."); return 0; }
#endif
    format_map(keys, sizeof keys, config->keys, MM3_LAUNCHER_KEYS, mm3_launcher_key_names, 0);
    format_map(drive, sizeof drive, config->drive_keys, MM3_LAUNCHER_DRIVE_KEYS, mm3_launcher_drive_names, 0);
    format_map(pad, sizeof pad, config->pad, MM3_LAUNCHER_PAD_INPUTS, mm3_launcher_pad_names, 1);
    format_map(keys2, sizeof keys2, config->keys2, MM3_LAUNCHER_KEYS, mm3_launcher_key_names, 0);
    format_map(drive2, sizeof drive2, config->drive_keys2, MM3_LAUNCHER_DRIVE_KEYS, mm3_launcher_drive_names, 0);
    if (fprintf(file, "# Midtown Madness 3 launcher preferences\n[launcher]\nMM3_SETTINGS_REVISION=%d\n",
                SETTINGS_REVISION) < 0) failed = 1;
    if (fprintf(file, "MM3_SKIP_LAUNCHER=%d\n", config->skip_launcher) < 0) failed = 1;
    wheel_buttons_format(wheel_buttons, sizeof wheel_buttons, config->wheel_buttons);
    if (fprintf(file, "MM3_WHEEL_ENABLED=%d\nMM3_WHEEL_FFB=%d\nMM3_WHEEL_ROTATION=%d\nMM3_WHEEL_DEVICE=%s\nMM3_WHEEL_AXES=%s\nMM3_WHEEL_BUTTONS=%s\n",
                config->wheel_enabled, config->wheel_ffb, config->wheel_rotation, config->wheel_device, config->wheel_axes,
                wheel_buttons) < 0) failed = 1;
    for (int i = 0; i < MM3_LAUNCH_OPTION_COUNT; ++i)
        if (fprintf(file, "%s=%d\n", mm3_launcher_options[i].key, config->option[i]) < 0) failed = 1;
    if (fprintf(file, "MM3_DAMAGE_PERCENT=%d\nMM3_OWN_DAMAGE_PERCENT=%d\n",
                config->damage_percent, config->own_damage_percent) < 0)
        failed = 1;
    if (fprintf(file, "MM3_AI_LEVEL=%d\nMM3_FREE_CAMERA_KEY=%d\n", config->ai_level, config->free_camera_key) < 0)
        failed = 1;
    if (fprintf(file, "RECOMP_USB_PADS=%d\nMM3_FOV_DEGREES=%d\nRECOMP_NET_PORT=%d\nRECOMP_NET_PEERS=%s\n"
                "RECOMP_KEYMAP=%s\nMM3_DRIVE_KEYMAP=%s\nRECOMP_PADMAP=%s\n",
                config->controller_count, config->fov_degrees, config->network_port, config->peers, keys, drive, pad) < 0) failed = 1;
    if (fprintf(file, "MM3_PLAYER1_INPUT=%d\nMM3_PLAYER2_INPUT=%d\nRECOMP_KEYMAP2=%s\nMM3_DRIVE_KEYMAP2=%s\n",
                config->player1, config->player2, keys2, drive2) < 0) failed = 1;
#ifdef _WIN32
    if (fflush(file) || _commit(_fileno(file))) failed = 1;
    if (fclose(file)) failed = 1;
    if (!failed && !MoveFileExW(temporary, wide, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) failed = 1;
    if (failed) {
        DeleteFileW(temporary);
#else
    if (fflush(file) || fsync(fileno(file))) failed = 1;
    if (fclose(file)) failed = 1;
    if (!failed && rename(temporary, path)) failed = 1;
    if (failed) {
        remove(temporary);
#endif
        error_set(error, capacity, "Cannot replace launcher settings; the previous file was preserved.");
    }
    return !failed;
}

int mm3_launcher_config_startup(MM3LauncherConfig *config, char *error, size_t capacity)
{
    static const char *const extra[] = {"RECOMP_USB_PADS", "MM3_FOV_DEGREES", "RECOMP_NET_PORT", "RECOMP_NET_PEERS",
                                       "RECOMP_KEYMAP", "MM3_DRIVE_KEYMAP", "RECOMP_PADMAP",
                                       "MM3_DAMAGE_PERCENT", "MM3_OWN_DAMAGE_PERCENT",
                                       "MM3_AI_LEVEL", "MM3_FREE_CAMERA_KEY", "RECOMP_KEYMAP2", "MM3_DRIVE_KEYMAP2",
                                       "MM3_PLAYER1_INPUT", "MM3_PLAYER2_INPUT", "MM3_WHEEL_ENABLED",
                                       "MM3_WHEEL_FFB", "MM3_WHEEL_DEVICE", "MM3_WHEEL_AXES", "MM3_WHEEL_BUTTONS",
                                       "MM3_WHEEL_ROTATION"};
    int loaded;
    mm3_launcher_config_defaults(config);
    loaded = mm3_launcher_config_load(config, error, capacity);
    for (int i = 0; i < MM3_LAUNCH_OPTION_COUNT; ++i) {
        const char *key = mm3_launcher_options[i].key, *value = getenv(key);
        if (value && !mm3_launcher_config_assign(config, key, value))
            error_set(error, capacity, "Invalid explicit launcher environment setting ignored.");
    }
    for (int i = 0; i < (int)(sizeof extra / sizeof extra[0]); ++i) {
        const char *value = getenv(extra[i]);
        if (value && !mm3_launcher_config_assign(config, extra[i], value))
            error_set(error, capacity, "Invalid explicit launcher environment setting ignored.");
    }
    /* Preserve scripts written before developer tools had a master switch.
     * A saved child flag alone does not override an explicitly disabled master. */
    if (!getenv("MM3_MOD_DEV_TOOLS")) {
        static const char *const legacy[] = {"MM3_DEV_HUD", "MM3_DEBUG_MENU", "MM3_EXTENDED_CAMERAS", "MM3_E3_PRESET"};
        for (int i = 0; i < (int)(sizeof legacy / sizeof legacy[0]); ++i) {
            const char *value = getenv(legacy[i]);
            if (value && !strcmp(value, "1")) config->option[MM3_LAUNCH_DEV_TOOLS] = 1;
        }
    }
    return loaded;
}

int mm3_launcher_config_apply(const MM3LauncherConfig *config, char *error, size_t capacity)
{
    char keys[1024], drive[512], pad[512], number[32];
    error_set(error, capacity, "");
    if (!mm3_launcher_config_valid(config)) {
        error_set(error, capacity, "Cannot apply invalid launcher settings."); return 0;
    }
#define SET(key, value) do { if (_putenv_s((key), (value))) { \
    error_set(error, capacity, "Cannot apply launcher environment settings."); return 0; } } while (0)
    {
        const char *wheel = getenv("RECOMP_WHEEL");
        int enabled = wheel ? *wheel && strcmp(wheel, "0") : config->wheel_enabled;
        if (!wheel && enabled)
            SET("RECOMP_WHEEL", *config->wheel_device ? config->wheel_device : "1");
        if (enabled && !getenv("RECOMP_WHEEL_AXES")) SET("RECOMP_WHEEL_AXES", config->wheel_axes);
        if (enabled && !getenv("RECOMP_WHEEL_BUTTONS")) {
            char buttons[160];
            wheel_buttons_format(buttons, sizeof buttons, config->wheel_buttons);
            SET("RECOMP_WHEEL_BUTTONS", buttons);
        }
        if (enabled && !getenv("RECOMP_WHEEL_FFB")) {
            snprintf(number, sizeof number, "%d", config->wheel_ffb);
            SET("RECOMP_WHEEL_FFB", number);
        }
        if (enabled && !getenv("RECOMP_WHEEL_ROTATION")) {
            snprintf(number, sizeof number, "%d", config->wheel_rotation);
            SET("RECOMP_WHEEL_ROTATION", number);
        }
    }
    for (int i = 0; i < MM3_LAUNCH_OPTION_COUNT; ++i) {
        const char *value = config->option[i] ? "1" : "0";
        if (i == MM3_LAUNCH_NETWORK) value = config->option[i] ? "nat" : "0";
        SET(mm3_launcher_options[i].key, value);
    }
    /* The read-back hold is what MM3_NO_GPU_WAIT turns off (mm3_launcher_config.h);
     * an explicit RECOMP_READBACK_HOLD (tests, benchmarks) is kept unless it is ticked. */
    if (config->option[MM3_LAUNCH_NO_GPU_WAIT] || !getenv("RECOMP_READBACK_HOLD"))
        SET("RECOMP_READBACK_HOLD", config->option[MM3_LAUNCH_NO_GPU_WAIT] ? "0" : "1");
    /* The Vulkan renderer builds every saved pipeline at start-up (nv2a_sdlgpu.c, RECOMP_SDLGPU_PRELOAD).
     * An explicit value (tests, benchmarks) is kept unless the box is ticked. */
    if (config->option[MM3_LAUNCH_PRELOAD_SHADERS] || !getenv("RECOMP_SDLGPU_PRELOAD"))
        SET("RECOMP_SDLGPU_PRELOAD", config->option[MM3_LAUNCH_PRELOAD_SHADERS] ? "1" : "0");
    /* The detailed stutter log: the renderer reports every frame gap over 50 ms with the game thread's
     * functions sampled (report only: no 4K pictures; F9 saves the frames), and the game's own gaps with the
     * file reads in them. 50 ms: a hitch you feel at 30-60 FPS (3+ refreshes on a 60 Hz panel), above a
     * normal 30 FPS frame. Explicit values (tests, benchmarks) are kept; unticked leaves them all unset. */
    if (config->option[MM3_LAUNCH_STUTTER_LOG]) {
        if (!getenv("RECOMP_SPIKE_CAPTURE")) SET("RECOMP_SPIKE_CAPTURE", "logs\\spike,50");
        if (!getenv("RECOMP_SPIKE_BMP")) SET("RECOMP_SPIKE_BMP", "0");
        if (!getenv("RECOMP_PRODUCER_TRACE")) SET("RECOMP_PRODUCER_TRACE", "1");
        /* The common reports besides stutter: a missing file (every one listed, not a summary), input that
         * does not arrive or arrives twice (pad and key state once a second), camera cuts that hide a
         * frame, and the kernel's call summary. Low volume. */
        if (!getenv("RECOMP_MISSING_FILES")) SET("RECOMP_MISSING_FILES", "all");
        if (!getenv("RECOMP_FILE_DIAGNOSTICS")) SET("RECOMP_FILE_DIAGNOSTICS", "1");
        if (!getenv("RECOMP_INPUT_DIAG")) SET("RECOMP_INPUT_DIAG", "1");
        if (!getenv("MM3_CAMERA_CUT_LOG")) SET("MM3_CAMERA_CUT_LOG", "1");
        if (!getenv("RECOMP_KERNEL_SUMMARY")) SET("RECOMP_KERNEL_SUMMARY", "1");
    }
    /* OHCI automatically exposes at least this many root-hub ports. Keep an
     * explicitly supplied RECOMP_USB_NDP (and the default two-port hub). */
    if (config->controller_count) snprintf(number, sizeof number, "%d", config->controller_count);
    else snprintf(number, sizeof number, "auto");
    SET("RECOMP_USB_PADS", number);
    snprintf(number, sizeof number, "%d", config->fov_degrees); SET("MM3_FOV_DEGREES", number);
    snprintf(number, sizeof number, "%d", config->option[MM3_LAUNCH_GAMEPLAY] ? config->damage_percent : 100);
    SET("MM3_DAMAGE_PERCENT", number);
    snprintf(number, sizeof number, "%d", config->option[MM3_LAUNCH_GAMEPLAY] ? config->own_damage_percent : 100);
    SET("MM3_OWN_DAMAGE_PERCENT", number);
    snprintf(number, sizeof number, "%d", config->option[MM3_LAUNCH_GAMEPLAY] ? config->ai_level : 5);
    SET("MM3_AI_LEVEL", number);
    snprintf(number, sizeof number, "%d", config->free_camera_key); SET("MM3_FREE_CAMERA_KEY", number);
    snprintf(number, sizeof number, "%d", config->network_port); SET("RECOMP_NET_PORT", number);
    SET("RECOMP_NET_PEERS", config->peers);
    format_map(keys, sizeof keys, config->keys, MM3_LAUNCHER_KEYS, mm3_launcher_key_names, 0);
    format_map(drive, sizeof drive, config->drive_keys, MM3_LAUNCHER_DRIVE_KEYS, mm3_launcher_drive_names, 0);
    format_map(pad, sizeof pad, config->pad, MM3_LAUNCHER_PAD_INPUTS, mm3_launcher_pad_names, 1);
    SET("RECOMP_KEYMAP", keys); SET("MM3_DRIVE_KEYMAP", drive); SET("RECOMP_PADMAP", pad);
    format_map(keys, sizeof keys, config->keys2, MM3_LAUNCHER_KEYS, mm3_launcher_key_names, 0);
    format_map(drive, sizeof drive, config->drive_keys2, MM3_LAUNCHER_DRIVE_KEYS, mm3_launcher_drive_names, 0);
    SET("RECOMP_KEYMAP2", keys); SET("MM3_DRIVE_KEYMAP2", drive);
    {
        /* Players: unset (as before) while both keep their first choice. A player
         * on a keyboard turns keyboard controls on; a second player's own choice
         * gives the game a second controller port. */
        int player1 = mm3_launcher_player1_for(config->player1, config->player2), player2 = config->player2;
        const char *first = player_sources[0][player1].text;
        if (player1 == 0 && (!config->option[MM3_LAUNCH_KEYBOARD] || player_sources[1][player2].keys == 1))
            first = "PAD1";
        SET("RECOMP_INPUT_P1", player1 || player2 ? first : "");
        SET("RECOMP_INPUT_P2", player1 || player2 ? player_sources[1][player2].text : "");
        if ((player1 && player_sources[0][player1].keys) || player_sources[1][player2].keys)
            SET(mm3_launcher_options[MM3_LAUNCH_KEYBOARD].key, "1");
        if (player2 && config->controller_count == 0) SET("RECOMP_USB_PADS", "auto:2");
        else if (player2 && config->controller_count < 2) SET("RECOMP_USB_PADS", "2");
    }
    if (!config->option[MM3_LAUNCH_IMPROVED]) {
        for (size_t i = 0; i < sizeof original_look / sizeof original_look[0]; ++i)
            SET(mm3_launcher_options[original_look[i].option].key, original_look[i].value);
        SET("MM3_GLOW_LIFT", "0");         /* lamp glows at their retail positions */
        SET("MM3_NIGHT_GLASS", "0");       /* night glass keeps the daylight screen copy */
        SET("MM3_PAINT_SOFTNESS", "0");    /* car paint mirrors it sharply */
    }
    if (!config->option[MM3_LAUNCH_PAINT_SOFT]) SET("MM3_PAINT_SOFTNESS", "0");   /* sharp car paint reflections in either look */
    if (!config->option[MM3_LAUNCH_GAMEPLAY])
        for (size_t i = 0; i < sizeof xbox_gameplay / sizeof xbox_gameplay[0]; ++i)
            SET(mm3_launcher_options[xbox_gameplay[i].option].key, xbox_gameplay[i].value);
    if (!config->option[MM3_LAUNCH_WIDESCREEN]) SET("RECOMP_ASPECT", "4:3");
    if (!config->option[MM3_LAUNCH_DISTANCE] || !config->option[MM3_LAUNCH_IMPROVED]) {
        SET("RECOMP_DRAW_DISTANCE", "1"); SET("RECOMP_VIEW_DISTANCE", "1");
    }
#undef SET
    return 1;
}
