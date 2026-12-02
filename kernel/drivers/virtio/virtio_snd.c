#include "kernel.h"
#include "platform.h"
#include "virtio.h"
#include "sound.h"

enum {
    PCM_INFO = 0x100, PCM_SET_PARAMS, PCM_PREPARE, PCM_RELEASE, PCM_START, PCM_STOP,
    SND_OK = 0x8000, FMT_S16 = 5, RATE_48000 = 7,
    CONTROL = 0, EVENT = 1, TX = 2, RX = 3
};
struct pcm_cmd { uint32_t code, stream; };
struct pcm_query { uint32_t code, start, count, size; };
struct pcm_info {
    uint32_t node, features;
    uint64_t formats, rates;
    uint8_t direction, min_channels, max_channels, padding[5];
};
struct pcm_params {
    struct pcm_cmd cmd;
    uint32_t buffer_bytes, period_bytes, features;
    uint8_t channels, format, rate, padding;
};
struct pcm_xfer { uint32_t stream; };
struct pcm_status { uint32_t status, latency_bytes; };
struct period {
    struct pcm_xfer header;
    bool pending;
    struct pcm_status status;
};
_Static_assert(sizeof(struct pcm_info) == 32, "PCM_INFO ABI");
_Static_assert(sizeof(struct pcm_params) == 24, "PCM_SET_PARAMS ABI");
_Static_assert(sizeof(struct pcm_xfer) == 4, "PCM TX request ABI");
_Static_assert(sizeof(struct pcm_status) == 8, "PCM TX completion ABI");

static struct vdev sound;
static struct vqueue queues[4];
static struct period periods[SOUND_PERIODS];
static void (*tx_notify)(void *);
static void *tx_notify_arg;
static uint16_t notified_used;

unsigned sound_queued_periods(void)
{
    /* Count only device-owned periods, even before the player reaps completions. */
    uint16_t completed = queues[TX].used.idx;
    __asm__ volatile("dmb oshld" ::: "memory");
    return (uint16_t)(queues[TX].avail.idx - completed);
}

static void sound_irq(void *arg)
{
    vio_irq_ack(arg);
    uint16_t completed = queues[TX].used.idx;
    if (completed != notified_used) {
        notified_used = completed;
        if (tx_notify)
            tx_notify(tx_notify_arg);
    }
}

void sound_set_tx_irq(void (*notify)(void *), void *arg)
{
    tx_notify_arg = arg;
    tx_notify = notify;
    notified_used = queues[TX].used.idx;
    irq_set(sound.irq, sound_irq, &sound);
}

static bool control(void *command, uint32_t size, struct pcm_info *info)
{
    uint32_t status = 0, used = 0;
    struct vbuf bufs[] = {{command, size, false}, {&status, sizeof(status), true},
                          {info, sizeof(*info), true}};
    /* QEMU 8.2 writes the PCM_INFO payload but reports only its four-byte
     * response header in used.len. Verify the returned capability fields. */
    if (!vq_sync(&queues[CONTROL], bufs, info ? 3 : 2, &used) ||
        used < sizeof(status) || status != SND_OK) {
        kprintf("sound control code=0x%x status=0x%x len=%u\n",
                *(uint32_t *)command, status, used);
        return false;
    }
    return true;
}

static uint32_t stream_id;

static bool pcm_action(uint32_t code)
{
    struct pcm_cmd cmd = {code, stream_id};
    return control(&cmd, sizeof(cmd), 0);
}

bool sound_prepare(void) { return pcm_action(PCM_PREPARE); }
bool sound_start(void) { return pcm_action(PCM_START); }
bool sound_stop(void) { return pcm_action(PCM_STOP); }
bool sound_release(void) { return pcm_action(PCM_RELEASE); }
void sound_reset(void) { vio_reset(&sound); }

bool sound_submit(unsigned slot, const int16_t samples[SOUND_FRAMES][2])
{
    if (slot >= SOUND_PERIODS || periods[slot].pending)
        return false;
    struct period *p = &periods[slot];
    p->header.stream = stream_id;
    p->status.status = 0;
    struct vbuf bufs[] = {{&p->header, sizeof(p->header), false},
                          {(void *)samples, SOUND_FRAMES * sizeof(*samples), false},
                          {&p->status, sizeof(p->status), true}};
    p->pending = vq_submit(&queues[TX], bufs, 3, p);
    return p->pending;
}

int sound_reap(unsigned *slot)
{
    void *cookie;
    uint32_t length;
    if (!vq_pop(&queues[TX], &cookie, &length))
        return 0;
    struct period *p = cookie;
    p->pending = false;
    *slot = (unsigned)(p - periods);
    return length == sizeof(p->status) && p->status.status == SND_OK ? 1 : -1;
}

bool sound_complete(unsigned *slot)
{
    uint64_t start = time_us();
    int result;
    while ((result = sound_reap(slot)) == 0) {
        if (time_us() - start > 3000000) {
            kprintf("sound TX completion timeout\n");
            return false;
        }
    }
    return result > 0;
}

bool sound_open(uintptr_t base, unsigned irq)
{
    if (!vio_begin(&sound, base, irq))
        return false;
    for (unsigned i = CONTROL; i <= RX; ++i)
        if (!vq_init(&sound, &queues[i], i, i == TX ? 32 : 8))
            return false;
    if (!vio_ready(&sound))
        return false;

    uint32_t streams = mmio_read32(base + VIO_CONFIG + 4);
    for (uint32_t i = 0; i < streams; ++i) {
        struct pcm_info info = {0};
        struct pcm_query query = {PCM_INFO, i, 1, sizeof(info)};
        if (!control(&query, sizeof(query), &info))
            return false;
        if (info.direction || info.min_channels > 2 || info.max_channels < 2 ||
            !(info.formats & (1u << FMT_S16)) || !(info.rates & (1u << RATE_48000)))
            continue;
        uint32_t bytes = SOUND_FRAMES * 2 * sizeof(int16_t);
        struct pcm_params p = {{PCM_SET_PARAMS, i}, bytes * SOUND_PERIODS, bytes, 0,
                               2, FMT_S16, RATE_48000, 0};
        kprintf("sound stream=%u PCM_INFO S16 stereo 48000 Hz period_bytes=%u\n",
                i, bytes);
        stream_id = i;
        for (unsigned slot = 0; slot < SOUND_PERIODS; ++slot)
            periods[slot].pending = false;
        return control(&p, sizeof(p), 0);
    }
    return false;
}
