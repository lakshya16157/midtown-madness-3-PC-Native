#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define RECOMP_GENERATED_CODE
#include "recomp_types.h"

ptrdiff_t g_xbox_mem_offset;
RECOMP_TLS uint32_t g_eax, g_ebx, g_ecx, g_edx, g_esp, g_ebp, g_seh_ebp;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top, g_fp_cmp;
RECOMP_TLS uint16_t g_fp_cc, g_fp_control_word;

enum { PLAYER = 0x10000, OTHER = 0x11000, VEHICLE = 0x12000, CAR = 0x13000,
       SIM = 0x23000, STATE = 0x24000, PARAMETERS = 0x25000, STACK = 0x26000 };

static int wheel_connected;
int mm3_is_primary_player(uint32_t player) { return player == PLAYER; }
int xbox_InputWheelConnected(unsigned port) { assert(port == 0); return wheel_connected; }

#include "native_wheel_steering.inc"

static void select_player(uint32_t player, int native_mode, int connected)
{
    MEM32(player + 0x19C) = VEHICLE;
    MEM32(player + 0x488) = native_mode;
    wheel_connected = connected;
    g_ebx = player;
    select_assist();
}

static float steering(float input, float speed, float dt)
{
    MEMF(CAR + 0x48) = input;
    MEMF(SIM + 8) = speed;
    g_ecx = CAR;
    g_esp = STACK;
    MEM32(STACK) = 0;
    MEMF(STACK + 4) = dt;
    g_fp_top = 0;
    sub_001CCA1C();
    assert(g_fp_top == 0 && g_esp == STACK + 8);
    assert(MEMF(SIM + 0x1C) == MEMF(SIM + 0x20));
    return MEMF(SIM + 0x1C);
}

int main(void)
{
    void *memory = calloc(1, 0x400000);
    assert(memory);
    g_xbox_mem_offset = (ptrdiff_t)memory;
    native_constants();
    MEM32(VEHICLE + 8) = CAR;
    MEM32(CAR + 0x34) = PARAMETERS;
    MEM32(CAR + 0x3C) = SIM;
    MEM32(SIM) = STATE;
    MEM8(CAR + 0x8714) = 1;
    MEMF(PARAMETERS + 0x14) = 0.6f;
    MEMF(SIM + 0xB4) = 1.0f;
    MEMF(CAR + 0x98) = 0.35f;
    MEMF(CAR + 0x9C) = 0.04f;
    MEMF(CAR + 0xA0) = 1.0f;
    MEMF(CAR + 0xA4) = 0.15f;
    MEMF(CAR + 0xA8) = 300.0f;
    MEMF(CAR + 0xAC) = 1.5f;
    MEMF(CAR + 0xB0) = 0.1f; /* Exercise the rate limit as well as gain. */

    /* Retain the native mode-2 direct path and the controller/AI assist. */
    select_player(PLAYER, 0, 0);
    assert(MEM8(CAR + 0x8C) == 1);
    select_player(OTHER, 0, 1);
    assert(MEM8(CAR + 0x8C) == 1);
    select_player(OTHER, 2, 1);
    assert(MEM8(CAR + 0x8C) == 0);
    select_player(PLAYER, 2, 0);
    assert(MEM8(CAR + 0x8C) == 0);

    select_player(PLAYER, 0, 1);
    assert(MEM8(CAR + 0x8C) == 0);
    const float speeds[] = {0, 30, 120, 300, 350};
    const float inputs[] = {0, 0.01f, 0.25f, 0.5f, 0.75f, 0.89f, 0.91f, 1, -1, -0.5f, -0.01f, 0};
    for (unsigned s = 0; s < sizeof speeds / sizeof speeds[0]; ++s) {
        for (unsigned i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
            MEMF(STATE + 0xC) = 0.4f; /* An old thumbstick steering hold. */
            float result = steering(inputs[i], speeds[s], 1.0f / 60.0f);
            assert(fabsf(result - inputs[i] * 0.6f) < 0.000001f);
        }
    }
    /* Unplugging immediately selects the stock input path again. A half
     * turn is attenuated even when the optional return-rate limit is off. */
    select_player(PLAYER, 0, 0);
    assert(MEM8(CAR + 0x8C) == 1);
    MEMF(CAR + 0xB0) = 0;
    MEMF(STATE + 0xC) = 0;
    assert(fabsf(steering(0.5f, 0, 1.0f / 60.0f) - 0.105f) < 0.000001f);
    /* Stock high-stick hold ramps sensitivity up; the exact cause of #53. */
    float first = steering(0.95f, 0, 0.1f);
    float later = steering(0.95f, 0, 0.5f);
    assert(later > first + 0.04f);
    free(memory);
    puts("PASS: native steering selection, linear lock at every speed, native stock gain and hot unplug");
    return 0;
}
