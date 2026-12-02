#include "kernel.h"
#include "platform.h"
#include "virtio.h"
#include "kbd.h"

enum { EV_KEY = 1, KEY_COUNT = 768, RECEIVE_COUNT = 16, FIFO_SIZE = 32 };
struct input_event { uint16_t type, code; uint32_t value; };
_Static_assert(sizeof(struct input_event) == 8, "VirtIO input event");

static struct vdev keyboard;
static struct vqueue events;
static struct input_event receive_buf[RECEIVE_COUNT];
static uint32_t pressed[KEY_COUNT / 32];
static struct key_event fifo[FIFO_SIZE];
static unsigned produced, consumed;
static bool input_error;

static bool post_buffer(struct input_event *event)
{
    struct vbuf buf = {event, sizeof(*event), true};
    return vq_submit(&events, &buf, 1, event);
}

/* The IRQ is the sole producer of the software FIFO; foreground code only reads it. */
static void record_key(uint16_t code, bool down)
{
    uint32_t mask = UINT32_C(1) << (code % 32);
    uint32_t *word = &pressed[code / 32];
    uint32_t state = __atomic_load_n(word, __ATOMIC_RELAXED);
    __atomic_store_n(word, down ? state | mask : state & ~mask, __ATOMIC_RELEASE);

    unsigned head = __atomic_load_n(&produced, __ATOMIC_RELAXED);
    if (head - __atomic_load_n(&consumed, __ATOMIC_ACQUIRE) >= FIFO_SIZE) {
        __atomic_store_n(&input_error, true, __ATOMIC_RELEASE);
        return;
    }
    fifo[head % FIFO_SIZE] = (struct key_event){code, down};
    __atomic_store_n(&produced, head + 1, __ATOMIC_RELEASE);
}

static void keyboard_irq(void *context)
{
    vio_irq_ack(context);
    void *cookie;
    uint32_t len;
    while (vq_pop(&events, &cookie, &len)) {
        struct input_event *event = cookie;
        if (len != sizeof(*event)) {
            __atomic_store_n(&input_error, true, __ATOMIC_RELEASE);
        } else if (event->type == EV_KEY && event->code < KEY_COUNT && event->value <= 1) {
            record_key(event->code, event->value == 1);
        }
        if (!post_buffer(event)) {
            __atomic_store_n(&input_error, true, __ATOMIC_RELEASE);
            break;
        }
    }
}

bool kbd_init(uintptr_t base, unsigned irq)
{
    if (!vio_begin(&keyboard, base, irq) || !vq_init(&keyboard, &events, 0, RECEIVE_COUNT))
        return false;
    /* Keep IRQs from recycling descriptors while the foreground pre-fills this queue. */
    uint64_t saved_daif;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #2" : "=r"(saved_daif) :: "memory");
    produced = consumed = 0;
    input_error = false;
    for (unsigned i = 0; i < KEY_COUNT / 32; ++i)
        pressed[i] = 0;
    irq_set(irq, keyboard_irq, &keyboard);
    bool ok = vio_ready(&keyboard);
    for (unsigned i = 0; ok && i < events.size; ++i)
        ok = post_buffer(&receive_buf[i]);
    __asm__ volatile("msr daif, %0" :: "r"(saved_daif) : "memory");
    return ok;
}

enum kbd_result kbd_next_event(struct key_event *out)
{
    if (__atomic_load_n(&input_error, __ATOMIC_ACQUIRE))
        return KBD_ERROR;
    unsigned tail = __atomic_load_n(&consumed, __ATOMIC_RELAXED);
    if (tail == __atomic_load_n(&produced, __ATOMIC_ACQUIRE))
        return KBD_EMPTY;
    *out = fifo[tail % FIFO_SIZE];
    __atomic_store_n(&consumed, tail + 1, __ATOMIC_RELEASE);
    return KBD_EVENT;
}

bool kbd_key_down(uint16_t code)
{
    if (code >= KEY_COUNT)
        return false;
    uint32_t word = __atomic_load_n(&pressed[code / 32], __ATOMIC_ACQUIRE);
    return (word & (UINT32_C(1) << (code % 32))) != 0;
}
