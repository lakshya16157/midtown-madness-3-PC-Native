#ifndef MM3_LAUNCHER_CONFIG_H
#define MM3_LAUNCHER_CONFIG_H

#include <stddef.h>

enum { MM3_LAUNCHER_KEYS = 24, MM3_LAUNCHER_DRIVE_KEYS = 8,
       MM3_LAUNCHER_PAD_INPUTS = 16, MM3_LAUNCHER_PAD_SOURCES = 17,
       /* Xbox buttons a wheel button can press: mm3_launcher_pad_names' first ten. */
       MM3_LAUNCHER_WHEEL_BUTTONS = 10, MM3_LAUNCHER_WHEEL_BUTTON_MAX = 128 };
/* Who plays player 1 and player 2 (RECOMP_INPUT_P1/P2), mm3_launcher_player_names. */
enum { MM3_LAUNCHER_PLAYER1_CHOICES = 5, MM3_LAUNCHER_PLAYER2_CHOICES = 4 };
enum MM3LauncherOption {
    MM3_LAUNCH_KEYBOARD, MM3_LAUNCH_WIDESCREEN, MM3_LAUNCH_DISTANCE,
    MM3_LAUNCH_SKY, MM3_LAUNCH_CAR_LIGHT, MM3_LAUNCH_LAMP_LIGHT,
    MM3_LAUNCH_WORLD_LIGHT, MM3_LAUNCH_UNLOCK,
    MM3_LAUNCH_DEV_TOOLS, MM3_LAUNCH_DEV_HUD, MM3_LAUNCH_DEBUG_MENU,
    MM3_LAUNCH_CAMERAS, MM3_LAUNCH_E3, MM3_LAUNCH_LOADING, MM3_LAUNCH_NATIVE_FOG,
    MM3_LAUNCH_DSP, MM3_LAUNCH_NETWORK,
    MM3_LAUNCH_NORTH_MARKER, MM3_LAUNCH_RACE_ARROW, MM3_LAUNCH_ROUTE_NAVIGATION,
    MM3_LAUNCH_DRAFTING, MM3_LAUNCH_ROLL_GUARD, MM3_LAUNCH_AI_ALL_CARS,
    /* 0 = the Original look: the Xbox visuals, menus and HUD at the PC's
     * resolution with the graphics and audio upgrades (mm3_launcher_config_apply). */
    MM3_LAUNCH_IMPROVED,
    MM3_LAUNCH_GRAPHICS_MENU, MM3_LAUNCH_CIRCUITS, MM3_LAUNCH_EXTRA_CARS, MM3_LAUNCH_DLC_INFO,
    MM3_LAUNCH_TREES, MM3_LAUNCH_EXHAUST,
    /* 0 = Xbox gameplay: every gameplay mod off, the game's own race arrow
     * and minimap (mm3_launcher_config_apply). */
    MM3_LAUNCH_GAMEPLAY,
    MM3_LAUNCH_QUIT,             /* the main menu's Sign In row becomes Quit */
    MM3_LAUNCH_SAME_CAR,         /* race opponents drive the player's car */
    MM3_LAUNCH_FREE_CAMERA,      /* a key in a race flies the view away from the car */
    MM3_LAUNCH_PHOTO_MODE,       /* F2 holds the race and flies the camera, F3 saves a picture (not a gameplay mod) */
    MM3_LAUNCH_SKIP_INTRO,       /* the logo and intro movies at start-up are skipped (MM3_MOD_SKIP_INTRO) */
    MM3_LAUNCH_PAINT_SOFT,       /* car paint mirrors the scene slightly blurred (off: sharp, as the Xbox) */
    MM3_LAUNCH_VULKAN,           /* Windows: Play starts mm3_recomp_vulkan.exe (the Linux renderer on Vulkan) */
    /* MM3_NO_GPU_WAIT sets RECOMP_READBACK_HOLD=0: the title no longer waits until its
     * read-back pictures (lamp glow visibility, flare mask) are in guest memory. Faster on
     * a slow GPU (Steam Deck), but lamp glows can flash on windows. Default off. */
    MM3_LAUNCH_NO_GPU_WAIT,
    /* MM3_PRELOAD_SHADERS sets RECOMP_SDLGPU_PRELOAD=1: the Vulkan renderer builds every saved
     * pipeline before the first frame (no first-use stutter). Default on; no effect on DirectX 11. */
    MM3_LAUNCH_PRELOAD_SHADERS,
    /* RECOMP_APU_HRTF: the voice processor's 3D headphone filter for positioned
     * sounds. Off (the Lowest preset) pans them in plain stereo, for less CPU. */
    MM3_LAUNCH_HRTF,
    /* MM3_UNLOCK_ALL_PAINTS: every car offers all its paint jobs, as if each
     * hideout had been found (a gameplay mod; off with Xbox gameplay). */
    MM3_LAUNCH_PAINTS,
    /* MM3_DIGITAL_SPEEDO: the speed number layout the game uses in split screen, in normal play too (also on added cars). */
    MM3_LAUNCH_DIGITAL,
    /* MM3_UNLOCK_ALL_RACES: every installed Checkpoint race and Undercover job is open in the
     * menus (the save is not changed; a gameplay mod, off with Xbox gameplay). */
    MM3_LAUNCH_RACES,
    /* MM3_STUTTER_LOG: a detailed performance log for bug reports: the renderer's spike reports with the
     * game thread sampled (RECOMP_SPIKE_CAPTURE, report only) and the game's gaps with the file reads in
     * them (RECOMP_PRODUCER_TRACE). Off by default; the sampling costs a little speed while on. */
    MM3_LAUNCH_STUTTER_LOG,
    /* MM3_AI_FULL_DETAIL: computer-driven cars load the full-detail model and its own collision,
     * as the player's car does, not the Xbox's simpler "_lod1" pair (a gameplay mod, off with Xbox gameplay). */
    MM3_LAUNCH_AI_DETAIL,
    MM3_LAUNCH_OPTION_COUNT
};

typedef struct MM3LauncherConfig {
    int option[MM3_LAUNCH_OPTION_COUNT];
    int skip_launcher; /* Automatic launches go directly to the game. */
    int wheel_enabled;
    int wheel_ffb; /* Steering feedback strength in percent, 0..25. */
    int wheel_rotation; /* The wheel's lock-to-lock degrees, 0..3600; 0 = the whole wheel steers. */
    char wheel_device[10]; /* Empty for automatic, or a USB VID:PID. */
    char wheel_axes[32]; /* Signed one-based steering, accelerator and brake axes. */
    /* The wheel's one-based button that presses each Xbox button (A, B, X, Y, Black,
     * White, Start, Back, LS, RS), 0 none: RECOMP_WHEEL_BUTTONS. */
    int wheel_buttons[MM3_LAUNCHER_WHEEL_BUTTONS];
    int controller_count; /* 1..4 USB controllers exposed to the game; 0 one per connected controller. */
    int fov_degrees; /* 0 = retail, otherwise 60..110 horizontal degrees. */
    /* Gameplay mods, percent of the Xbox's (100); Xbox gameplay uses 100. */
    int damage_percent; /* crash damage to every car, 0..400 */
    int own_damage_percent; /* and again to the player's own car, 0..400 */
    int ai_level;       /* race opponents' difficulty, 0..9 (5 = the Xbox) */
    int free_camera_key; /* Win32 VK of the free camera key, one of mm3_launcher_camera_keys */
    int network_port;
    char peers[512];
    int keys[MM3_LAUNCHER_KEYS]; /* Win32 VK, zero = unbound. */
    int drive_keys[MM3_LAUNCHER_DRIVE_KEYS];
    /* The second keyboard set, for a second player on the same keyboard. */
    int keys2[MM3_LAUNCHER_KEYS];
    int drive_keys2[MM3_LAUNCHER_DRIVE_KEYS];
    int player1, player2; /* indices into mm3_launcher_player_names[0] and [1]; 0 = as before */
    int pad[MM3_LAUNCHER_PAD_INPUTS]; /* index into mm3_launcher_pad_sources. */
} MM3LauncherConfig;

typedef struct MM3LauncherOptionInfo {
    const char *key;
    const char *label;
    int default_value;
} MM3LauncherOptionInfo;

extern const MM3LauncherOptionInfo mm3_launcher_options[MM3_LAUNCH_OPTION_COUNT];
extern const char *const mm3_launcher_key_names[MM3_LAUNCHER_KEYS];
extern const char *const mm3_launcher_drive_names[MM3_LAUNCHER_DRIVE_KEYS];
extern const char *const mm3_launcher_pad_names[MM3_LAUNCHER_PAD_INPUTS];
extern const char *const mm3_launcher_pad_sources[MM3_LAUNCHER_PAD_SOURCES];
extern const char *const mm3_launcher_player_names[2][MM3_LAUNCHER_PLAYER1_CHOICES];
/* Player 1's choice once player 2 has theirs: unchanged unless both would use
 * the same controller or keyboard set, then player 1's first choice that does
 * not (player 1's "controller 1 + keyboard" gives the keyboard up quietly). */
int mm3_launcher_player1_for(int player1, int player2);
/* 1 when both keyboard sets play (player 1's "controller 1 + keyboard"
 * counts with keyboard controls on): the first set then belongs on the right
 * half of the keyboard, beside the second set's left half. */
int mm3_launcher_players_share_keyboard(int player1, int player2, int keyboard);
/* The first keyboard set's own keys (right = 0) or its right half (right = 1):
 * is it exactly that layout, and set it to it. */
int mm3_launcher_keyboard1_is(const MM3LauncherConfig *config, int right);
void mm3_launcher_keyboard1_set(MM3LauncherConfig *config, int right);

void mm3_launcher_config_defaults(MM3LauncherConfig *config);
int mm3_launcher_config_valid(const MM3LauncherConfig *config);
/* Defaults < saved valid fields < valid explicitly supplied environment. */
int mm3_launcher_config_startup(MM3LauncherConfig *config, char *error, size_t capacity);
int mm3_launcher_config_path(char *path, size_t capacity, char *error, size_t error_capacity);
int mm3_launcher_config_load(MM3LauncherConfig *config, char *error, size_t capacity);
int mm3_launcher_config_save(const MM3LauncherConfig *config, char *error, size_t capacity);
/* Set one complete field. Invalid values leave the snapshot unchanged. */
int mm3_launcher_config_assign(MM3LauncherConfig *config, const char *key, const char *value);
int mm3_launcher_config_apply(const MM3LauncherConfig *config, char *error, size_t capacity);
/* The switch an option depends on: MM3_LAUNCH_IMPROVED for the visual and
 * audio mods (the Original look sets them as on the Xbox), MM3_LAUNCH_GAMEPLAY
 * for the gameplay mods (Xbox gameplay sets them as on the Xbox), or -1 for
 * an option that is always the player's choice. */
int mm3_launcher_option_master(int option);
/* The keys the free camera can use: F1-F8 and the editing block. */
enum { MM3_LAUNCHER_CAMERA_KEYS = 14 };
extern const int mm3_launcher_camera_keys[MM3_LAUNCHER_CAMERA_KEYS];
extern const char *const mm3_launcher_camera_key_names[MM3_LAUNCHER_CAMERA_KEYS];

#endif
