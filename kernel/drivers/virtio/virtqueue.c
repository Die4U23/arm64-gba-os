#include "kernel.h"
#include "platform.h"
#include "virtio.h"

enum { DESC_NEXT = 1, DESC_WRITE = 2, QUEUE_NOTIFY = 0x50 };
_Static_assert(sizeof(struct vdesc) == 16, "split descriptor size");
_Static_assert(sizeof(struct vused) == 8, "used element size");

bool vq_submit(struct vqueue *q, const struct vbuf *buf, unsigned n, void *cookie)
{
    if (!cookie || !n || n > q->free_count)
        return false;
    bool writing = false;
    for (unsigned i = 0; i < n; ++i) {
        if (!buf[i].addr || !buf[i].len || (writing && !buf[i].write))
            return false;
        writing = buf[i].write;
    }
    uint16_t head = q->free_head;
    for (unsigned i = 0; i < n; ++i) {
        struct vdesc *d = &q->desc[q->free_head];
        q->free_head = d->next;
        d->addr = (uintptr_t)buf[i].addr;
        d->len = buf[i].len;
        d->flags = (buf[i].write ? DESC_WRITE : 0) | (i + 1 < n ? DESC_NEXT : 0);
    }
    q->free_count -= n;
    q->cookies[head] = cookie;
    uint16_t pos = q->avail.idx;
    q->avail.ring[pos % q->size] = head;
    __asm__ volatile("dmb oshst" ::: "memory");
    q->avail.idx = pos + 1;
    mmio_write32(q->dev->base + QUEUE_NOTIFY, q->index);
    return true;
}

bool vq_pop(struct vqueue *q, void **cookie, uint32_t *len)
{
    if (q->used.idx == q->consumed)
        return false;
    __asm__ volatile("dmb oshld" ::: "memory");
    volatile struct vused *entry = &q->used.ring[q->consumed % q->size];
    uint32_t head = entry->id;
    if (head >= q->size || !q->cookies[head]) {
        kprintf("VirtIO invalid used head %u in queue %u\n", head, (unsigned)q->index);
        vio_reset(q->dev);
        return false;
    }
    if (cookie)
        *cookie = q->cookies[head];
    if (len)
        *len = entry->len;
    q->cookies[head] = 0;
    q->consumed++;
    uint16_t tail = head;
    ++q->free_count;
    while (q->desc[tail].flags & DESC_NEXT) {
        tail = q->desc[tail].next;
        ++q->free_count;
    }
    q->desc[tail].next = q->free_head;
    q->free_head = head;
    return true;
}

bool vq_sync(struct vqueue *q, const struct vbuf *buf, unsigned count, uint32_t *len)
{
    if (q->free_count != q->size || !vq_submit(q, buf, count, q))
        return false;
    uint64_t start = time_us();
    void *cookie;
    while (!vq_pop(q, &cookie, len)) {
        if (time_us() - start > 3000000) {
            kprintf("VirtIO completion timeout on queue %u\n", (unsigned)q->index);
            vio_reset(q->dev);
            return false;
        }
    }
    return cookie == q;
}
