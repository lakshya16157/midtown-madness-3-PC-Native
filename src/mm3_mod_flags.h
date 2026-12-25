#ifndef MM3_MOD_FLAGS_H
#define MM3_MOD_FLAGS_H
#ifdef RECOMP_GUEST_SLOT
#define RECOMP_FLAG_TLS          /* every thread finds the same answer */
#else
#define RECOMP_FLAG_TLS RECOMP_TLS
#endif
#include <stdlib.h>
#include <string.h>
/* The launcher publishes settings before guest threads start. Each thread
 * resolves each used feature once; no environment lookup or lock in hot paths.
 * Include after recomp_types.h, which supplies RECOMP_TLS. */
#define MM3_MOD_FLAG(function, environment, fallback) \
    static inline int function(void) { \
        static RECOMP_FLAG_TLS int cached = -1; \
        if (cached < 0) { \
            const char *v = getenv(environment); \
            cached = v && !strcmp(v, "0") ? 0 : v && !strcmp(v, "1") ? 1 : fallback; \
        } \
        return cached; \
    }
MM3_MOD_FLAG(mm3_mod_car_lighting, "MM3_MOD_CAR_LIGHTING", 1)
MM3_MOD_FLAG(mm3_mod_lamp_lighting, "MM3_MOD_LAMP_LIGHTING", 1)
MM3_MOD_FLAG(mm3_mod_world_lighting, "MM3_MOD_WORLD_LIGHTING", 1)
MM3_MOD_FLAG(mm3_mod_native_fog, "MM3_NATIVE_FOG", 1)
MM3_MOD_FLAG(mm3_mod_glow_lift, "MM3_GLOW_LIFT", 1)
MM3_MOD_FLAG(mm3_mod_lamp_glows, "MM3_ALL_STREET_LAMPS", 1)
MM3_MOD_FLAG(mm3_mod_north_marker, "MM3_HUD_NORTH_MARKER", 0)
MM3_MOD_FLAG(mm3_mod_race_arrow, "MM3_HUD_RACE_ARROW", 0)
MM3_MOD_FLAG(mm3_mod_route_navigation, "MM3_ROUTE_NAVIGATION", 1)
MM3_MOD_FLAG(mm3_mod_dlc_race_info, "MM3_DLC_RACE_INFO", 1)
MM3_MOD_FLAG(mm3_mod_falling_trees, "MM3_FALLING_TREES", 1)
MM3_MOD_FLAG(mm3_mod_graphics_menu, "MM3_GRAPHICS_MENU", 1)
MM3_MOD_FLAG(mm3_mod_extra_circuits, "MM3_EXTRA_CIRCUITS", 1)
MM3_MOD_FLAG(mm3_mod_extra_cars, "MM3_EXTRA_CARS", 1)
MM3_MOD_FLAG(mm3_mod_exhaust_triangles, "MM3_EXHAUST_TRIANGLES", 0)
MM3_MOD_FLAG(mm3_mod_quit_button, "MM3_MENU_QUIT", 1)
MM3_MOD_FLAG(mm3_mod_same_car, "MM3_SAME_CAR", 0)
MM3_MOD_FLAG(mm3_mod_ai_full_detail, "MM3_AI_FULL_DETAIL", 0)
#undef MM3_MOD_FLAG
#endif
