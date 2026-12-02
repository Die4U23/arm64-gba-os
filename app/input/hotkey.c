#include "hotkey.h"
#include "gba.h"
#include "bgm.h"
#include "gpu.h"
#include "kernel.h"
#include "cpu_stress.h"
#include <string.h>

/* Five rows of three pixels. Text is doubled to keep the 480px HUD legible. */
static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .:%-/";
static const uint8_t glyph[][5] = {
    {2,5,7,5,5},{6,5,6,5,6},{3,4,4,4,3},{6,5,5,5,6},{7,4,6,4,7},
    {7,4,6,4,4},{3,4,5,5,3},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,2},
    {5,5,6,5,5},{4,4,4,4,7},{5,7,7,5,5},{5,7,7,7,5},{2,5,5,5,2},
    {6,5,6,4,4},{2,5,5,7,3},{6,5,6,5,5},{3,4,2,1,6},{7,2,2,2,2},
    {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
    {7,1,2,4,7},{7,5,5,5,7},{2,6,2,2,7},{6,1,2,4,7},{6,1,2,1,6},
    {5,5,7,1,1},{7,4,6,1,6},{3,4,6,5,2},{7,1,2,2,2},{2,5,2,5,2},
    {2,5,3,1,6},{0,0,0,0,0},{0,0,0,0,2},{0,2,0,2,0},{5,1,2,4,5},
    {0,0,7,0,0},{1,1,2,4,4}
};
static char notice[58];
static unsigned remaining;

void notice_show(const char *text)
{
    kprintf("%s\n", text);
    size_t n = strlen(text);
    if (n >= sizeof notice) n = sizeof notice - 1;
    memcpy(notice, text, n);
    notice[n] = 0;
    remaining = 45;
}

void notice_draw(void)
{
    if (!remaining) return;
    --remaining;
    uint32_t *pixels = gpu_framebuffer();
    unsigned length = (unsigned)strlen(notice);
    unsigned width = 8 + 8 * length;
    for (unsigned y = 0; y < 18; ++y)
        for (unsigned x = 0; x < width; ++x)
            pixels[y*GPU_WIDTH+x] = 0x101820;
    for (unsigned i = 0; i < length; ++i) {
        char ch = notice[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        const char *at = strchr(alphabet, ch);
        if (!at) continue;
        const uint8_t *g = glyph[at-alphabet];
        for (unsigned y = 0; y < 10; ++y)
            for (unsigned x = 0; x < 6; ++x)
                if (g[y/2] & (4u >> (x/2)))
                    pixels[(y+4)*GPU_WIDTH+4+i*8+x] = 0xffffff;
    }
}

void hotkey_down(unsigned code)
{
    if (code == 60) { /* evdev KEY_F2 */
        notice_show(stress_toggle());
    } else if (code == 63 || code == 67) { /* evdev KEY_F5, KEY_F9 */
        notice_show(code == 63 ? game_slot_save() : game_slot_load());
        kprintf("slot_writes=%u\n", (unsigned)game_slot_writes());
    } else {
        char feedback[sizeof notice];
        if (bgm_key(code, feedback, sizeof feedback))
            notice_show(feedback);
    }
}
