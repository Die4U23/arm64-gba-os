#include "kernel.h"
#include "platform.h"
#include "blk.h"
#include "packfs.h"

static bool equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

bool test_block(uintptr_t base, unsigned irq)
{
    if (!blk_init(base, irq) || !packfs_mount()) return false;
    uint8_t resource[700];
    size_t length;
    if (!packfs_read("fixture.bin", resource, sizeof resource, &length) ||
        length != sizeof resource) return false;
    for (unsigned i = 0; i < sizeof resource; ++i)
        if (resource[i] != (uint8_t)(i * 17 + 3)) return false;
    if (packfs_read("absent", resource, sizeof resource, &length)) return false;

    uint32_t start, count;
    if (!packfs_save_slot(&start, &count) || count < 2 ||
        (uint64_t)start + count != blk_capacity()) return false;
    uint64_t last = blk_capacity() - 1;
    uint8_t before[SECTOR_SIZE], written[SECTOR_SIZE], check[SECTOR_SIZE];
    if (!blk_read(last - 1, before)) return false;
    for (unsigned i = 0; i < SECTOR_SIZE; ++i) written[i] = (uint8_t)(i ^ 0xa5);
    if (!blk_write(last, written) || !blk_read(last, check) ||
        !equal(check, written, SECTOR_SIZE)) return false;
    if (blk_write(last + 1, before) || blk_read(last + 1, check)) return false;
    if (!blk_read(last, check) || !equal(check, written, SECTOR_SIZE) ||
        !blk_read(last - 1, check) || !equal(check, before, SECTOR_SIZE)) return false;
    kprintf("packfs fixture.bin=700 bytes; save=%u+%u; readback=ok bounds=ok neighbor=ok\n",
            start, count);
    return true;
}
