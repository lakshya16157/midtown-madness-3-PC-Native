/* Where the game's sound library waits for the sound chip.
 *
 * Its wait for a sound it has switched off (0x0027DE04) comes first, the one for the reverb is below; the third, for
 * room in the chip's command queue, is answered in mm3_apu_mmio.c.
 *
 * The loop reads the clock, without a pause, until the sound chip's interrupt has taken the voice out of its list; it
 * gives up after half a second. The game gets there whenever it frees or restarts a sound that still plays. On the
 * console that is one frame of the voice processor, 0.7 ms at most, and the interrupt runs on the processor that
 * waits. Here it came from another thread, which itself needed the core the loop kept busy (apu_core.c). Now the
 * waiting thread takes it. MM3_SOUND_WAIT=0 restores the loop. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "kernel_delay.h"
#include "recomp_types.h"
#include "apu.h"
#include "mm3_apu_mmio.h"

extern MCPXAPUState *g_apu_state;
extern volatile LONG mcpx_apu_reverb_put_off;
void sub_0027DE04_original(void);
void sub_0027ABEF_original(void);
void sub_0027B258_original(void);

int mm3_sound_wait_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("MM3_SOUND_WAIT");
        on = !(e && !strcmp(e, "0"));
    }
    return on;
}

/* On, and switched off with the chip yet to say so (+0x12, bits 0 and 15). */
static int still_stopping(uint32_t voice)
{
    return (MEM8(voice + 0x12u) & 1u) && (MEM16(voice + 0x12u) & 0x8000u);
}

void sub_0027DE04(void)
{
    uint32_t voice = g_ecx;

    if (g_apu_state && still_stopping(voice) && mm3_sound_wait_on()) {
        /* The first try is enough unless another of the game's threads is editing the voice lists just now: then
         * DirectSound leaves the voice where it is, and that thread needs the processor to finish. */
        for (int tries = 0; tries < 100; tries++) {
            mcpx_apu_take_idle_voices(g_apu_state);
            if (!still_stopping(voice)) break;
            if (!kdelay_precise_wait(tries < 10 ? 500 : 5000, FALSE)) Sleep(tries < 4 ? 0 : 1);     /* 50, 500 us */
        }
    }
    g_ecx = voice;
    sub_0027DE04_original();        /* returns at once now; else its own half second */
}

/* DirectSound's hand-over of changed reverb settings (0x0027ABEF), from CommitDeferredSettings (0x0027B258), which the
 * game's sound engine calls every frame. The effects program takes one change at a time from a mailbox in memory. If the
 * last one is still in there the original waits for it in a loop without a pause or an end -- for the effects thread,
 * which on a phone shares this very core. The changed range is remembered in the object anyway, and grows with every
 * change: leave it for the next frame's call, which sends both at once. */
static uint32_t s_put_off;          /* the effects object with such a range */

static int mailbox_full(uint32_t effects)
{
    return MEM32(MEM32(MEM32(MEM32(effects + 8u) + 0x10u)) + 0x810u) != 0;
}

void sub_0027ABEF(void)
{
    uint32_t effects = g_ecx, length = MEM32(g_esp + 8u);

    if (!length) {                  /* the remembered range */
        s_put_off = 0;
        if (MEM32(effects + 0x18u) != 0x8000u && MEM32(effects + 0x1Cu) && mailbox_full(effects) && mm3_sound_wait_on()) {
            s_put_off = effects;
            InterlockedIncrement(&mcpx_apu_reverb_put_off);
            g_esp += 12u;           /* ret 8 */
            return;
        }
    }
    sub_0027ABEF_original();
}

void sub_0027B258(void)
{
    uint32_t listener = g_ecx;

    if (s_put_off && s_put_off == MEM32(listener + 0x14u) && !mailbox_full(s_put_off)) {
        g_ecx = s_put_off;
        g_esp -= 4u; MEM32(g_esp) = 0;
        g_esp -= 4u; MEM32(g_esp) = 0;
        g_esp -= 4u; MEM32(g_esp) = 0x0027B2FCu;
        sub_0027ABEF();
        g_ecx = listener;
    }
    sub_0027B258_original();
}
