#ifndef KERNBOY_VIRTIO_H
#define KERNBOY_VIRTIO_H

#include <stdbool.h>
#include <stdint.h>

#define VQ_MAX 128
#define VIO_CONFIG 0x100

struct vdev {
    uintptr_t base;
    unsigned irq;
};

struct vbuf {
    void *addr;
    uint32_t len;
    bool write;                  /* writable by the device */
};

struct vdesc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags, next;
};

struct vused {
    uint32_t id, len;
};

/* Identity-mapped, coherent RAM on the QEMU virt board. Keep the queue and
 * all submitted payloads alive until completion (or an acknowledged reset).
 * Each queue has a single submitting/reaping context; IRQs only acknowledge. */
struct vqueue {
    _Alignas(16) struct vdesc desc[VQ_MAX];
    struct {
        uint16_t flags;
        volatile uint16_t idx;
        uint16_t ring[VQ_MAX];
    } avail;
    struct {
        uint16_t flags;
        volatile uint16_t idx;
        volatile struct vused ring[VQ_MAX];
    } used;
    void *cookies[VQ_MAX];
    struct vdev *dev;
    uint16_t size, index, free_head, free_count, consumed;
};

bool vio_begin(struct vdev *, uintptr_t base, unsigned irq);
bool vq_init(struct vdev *, struct vqueue *, unsigned index, unsigned max_entries);
bool vio_ready(struct vdev *);
void vio_irq_ack(struct vdev *);
void vio_reset(struct vdev *);
bool vq_submit(struct vqueue *, const struct vbuf *, unsigned count, void *cookie);
bool vq_pop(struct vqueue *, void **cookie, uint32_t *len);
bool vq_sync(struct vqueue *, const struct vbuf *, unsigned count, uint32_t *len);

#endif
