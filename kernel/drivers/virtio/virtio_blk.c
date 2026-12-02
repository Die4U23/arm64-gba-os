#include "blk.h"
#include "virtio.h"
#include "kernel.h"

static struct vdev disk;
static struct vqueue requests;
static uint64_t sectors;
static uint64_t write_count;
struct blk_header { uint32_t type, reserved; uint64_t sector; };
/* One caller in Day 2; retain DMA storage even if a request times out. */
static struct blk_header header;
static uint8_t payload[SECTOR_SIZE], status;
static bool usable;

static uint64_t read_capacity(uintptr_t base)
{
    uint32_t generation, low, high;
    do {
        generation = mmio_read32(base + 0xfc);
        low = mmio_read32(base + 0x100);
        high = mmio_read32(base + 0x104);
    } while (generation != mmio_read32(base + 0xfc));
    return ((uint64_t)high << 32) | low;
}

bool blk_init(uintptr_t base, unsigned irq)
{
    usable = vio_begin(&disk, base, irq) && vq_init(&disk, &requests, 0, 16)
          && vio_ready(&disk);
    sectors = usable ? read_capacity(base) : 0;
    return usable && sectors > 0;
}

uint64_t blk_capacity(void) { return sectors; }
uint64_t blk_write_count(void) { return write_count; }

static bool transfer(uint64_t sector, void *data, bool write)
{
    if (!usable || !data || sector >= sectors)
        return false;
    uint8_t *bytes = data;
    header = (struct blk_header){ .type = write ? 1u : 0u, .sector = sector };
    status = 0xff;
    if (write)
        for (unsigned i = 0; i < SECTOR_SIZE; ++i) payload[i] = bytes[i];
    const struct vbuf chain[] = {
        {&header, sizeof(header), false}, {payload, sizeof(payload), !write},
        {&status, sizeof(status), true}
    };
    uint32_t length = 0;
    if (write) ++write_count;
    if (!vq_sync(&requests, chain, 3, &length)) {
        usable = false;
        return false;
    }
    if (status != 0 || length != (write ? 1u : SECTOR_SIZE + 1u))
        return false;
    if (!write)
        for (unsigned i = 0; i < SECTOR_SIZE; ++i) bytes[i] = payload[i];
    return true;
}

bool blk_read(uint64_t sector, void *data) { return transfer(sector, data, false); }
bool blk_write(uint64_t sector, const void *data) { return transfer(sector, (void *)data, true); }
