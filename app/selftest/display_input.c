#include "gpu.h"
#include "kbd.h"
#include "kernel.h"
#include "platform.h"

static void fill_rect(unsigned x, unsigned y, unsigned w, unsigned h, uint32_t rgb)
{
    uint32_t *pixels = gpu_framebuffer();
    for (unsigned row = y; row < y + h; ++row)
        for (unsigned col = x; col < x + w; ++col)
            pixels[row * GPU_WIDTH + col] = rgb;
}

bool test_gpu(uintptr_t base, unsigned irq)
{
    if (!gpu_init(base, irq))
        return false;
    fill_rect(0, 0, GPU_WIDTH, GPU_HEIGHT, 0x101820);
    fill_rect(32, 48, 112, 96, 0xff0000);
    fill_rect(184, 48, 112, 96, 0x00ff00);
    fill_rect(336, 48, 112, 96, 0x0000ff);
    if (!gpu_present())
        return false;
    kprintf("[READY] FRAME1\n");
    if (uart_getc_timeout(5000000) != 'n')
        return false;
    fill_rect(184, 48, 112, 96, 0xffff00);
    if (!gpu_flush_rect(184, 48, 112, 96))
        return false;
    kprintf("[READY] FRAME2\n");
    return uart_getc_timeout(5000000) == 'n';
}

bool test_keyboard(uintptr_t base, unsigned irq)
{
    enum { KEY_LEFT = 105 };
    if (!kbd_init(base, irq))
        return false;
    kprintf("[READY] KEYBOARD\n");
    bool seen_down = false;
    uint64_t start = time_us();
    while (time_us() - start < 5000000) {
        struct key_event event;
        enum kbd_result result = kbd_next_event(&event);
        if (result == KBD_ERROR)
            return false;
        if (result == KBD_EMPTY || event.code != KEY_LEFT)
            continue;
        bool down = kbd_key_down(KEY_LEFT);
        if (down != event.down || down == seen_down)
            return false;
        kprintf("key=%u %s\n", (unsigned)event.code, down ? "down" : "up");
        if (!down)
            return true;
        seen_down = true;
    }
    return false;
}
