#include "kernel.h"
#include "platform.h"
#include "virtio.h"

enum {
    MAGIC = 0x000, VERSION = 0x004, DEVICE_ID = 0x008,
    FEATURES = 0x010, FEATURES_SEL = 0x014,
    DRIVER_FEATURES = 0x020, DRIVER_FEATURES_SEL = 0x024,
    QUEUE_SEL = 0x030, QUEUE_MAX = 0x034, QUEUE_NUM = 0x038,
    QUEUE_READY = 0x044, IRQ_STATUS = 0x060, IRQ_ACK = 0x064,
    STATUS = 0x070, DESC = 0x080, AVAIL = 0x090, USED = 0x0a0
};
enum { ACKNOWLEDGE = 1, DRIVER = 2, DRIVER_OK = 4, FEATURES_OK = 8, FAILED = 128 };

static bool fail_init(struct vdev *d)
{
    uintptr_t reg = d->base + STATUS;
    mmio_write32(reg, mmio_read32(reg) | FAILED);
    return false;
}

void vio_reset(struct vdev *d)
{
    mmio_write32(d->base + STATUS, 0);
    uint64_t start = time_us();
    while (mmio_read32(d->base + STATUS)) {
        if (time_us() - start > 1000000) {
            /* The device may still own caller buffers. Never return them. */
            kprintf("VirtIO reset timeout at %p\n", (void *)d->base);
            psci_system_off();
        }
    }
}

static void ack_at_base(void *context)
{
    uintptr_t base = (uintptr_t)context;
    uint32_t pending = mmio_read32(base + IRQ_STATUS);
    if (pending)
        mmio_write32(base + IRQ_ACK, pending);
}

void vio_irq_ack(struct vdev *d)
{
    ack_at_base((void *)d->base);
}

bool vio_begin(struct vdev *d, uintptr_t base, unsigned irq)
{
    if (mmio_read32(base + MAGIC) != 0x74726976 ||
        mmio_read32(base + VERSION) != 2 || !mmio_read32(base + DEVICE_ID))
        return false;
    d->base = base;
    d->irq = irq;
    vio_reset(d);
    mmio_write32(base + STATUS, ACKNOWLEDGE);
    mmio_write32(base + STATUS, ACKNOWLEDGE | DRIVER);
    mmio_write32(base + FEATURES_SEL, 1);
    if (!(mmio_read32(base + FEATURES) & 1))   /* VIRTIO_F_VERSION_1 */
        return fail_init(d);
    mmio_write32(base + DRIVER_FEATURES_SEL, 0);
    mmio_write32(base + DRIVER_FEATURES, 0);
    mmio_write32(base + DRIVER_FEATURES_SEL, 1);
    mmio_write32(base + DRIVER_FEATURES, 1);
    mmio_write32(base + STATUS, ACKNOWLEDGE | DRIVER | FEATURES_OK);
    if (!(mmio_read32(base + STATUS) & FEATURES_OK))
        return fail_init(d);
    irq_set(irq, ack_at_base, (void *)base);
    return true;
}

static void write_addr(uintptr_t reg, uintptr_t addr)
{
    mmio_write32(reg, (uint32_t)addr);
    mmio_write32(reg + 4, (uint32_t)(addr >> 32));
}

bool vq_init(struct vdev *d, struct vqueue *q, unsigned index, unsigned max_entries)
{
    uintptr_t b = d->base;
    mmio_write32(b + QUEUE_SEL, index);
    unsigned limit = mmio_read32(b + QUEUE_MAX);
    if (!max_entries || !limit || mmio_read32(b + QUEUE_READY))
        return fail_init(d);
    unsigned size = 1;
    while (size * 2 <= limit && size * 2 <= max_entries && size * 2 <= VQ_MAX)
        size *= 2;
    q->dev = d;
    q->index = index;
    q->size = q->free_count = size;
    q->free_head = q->consumed = 0;
    q->avail.flags = q->avail.idx = 0;
    q->used.flags = q->used.idx = 0;
    for (unsigned i = 0; i < size; ++i) {
        q->desc[i].next = i + 1;
        q->cookies[i] = 0;
    }
    mmio_write32(b + QUEUE_NUM, size);
    write_addr(b + DESC, (uintptr_t)q->desc);
    write_addr(b + AVAIL, (uintptr_t)&q->avail);
    write_addr(b + USED, (uintptr_t)&q->used);
    mmio_write32(b + QUEUE_READY, 1);
    if (mmio_read32(b + QUEUE_READY) != 1)
        return fail_init(d);
    return true;
}

bool vio_ready(struct vdev *d)
{
    uint32_t status = ACKNOWLEDGE | DRIVER | FEATURES_OK | DRIVER_OK;
    mmio_write32(d->base + STATUS, status);
    if (mmio_read32(d->base + STATUS) != status)
        return fail_init(d);
    return true;
}
