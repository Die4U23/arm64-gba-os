#include "blk.h"
#include "packfs.h"
#include <string.h>

enum { FILE_LIMIT = 15, NAME_SIZE = 24 };
struct entry { char name[NAME_SIZE]; uint32_t start, size; };
struct directory {
    char magic[8];
    uint32_t count, save_start, save_sectors, reserved;
    struct entry files[FILE_LIMIT];
    uint8_t padding[8];
};
_Static_assert(sizeof(struct directory) == SECTOR_SIZE, "packfs sector layout");
static struct directory directory;
static bool mounted;

static bool same_name(const char *a, const char *b)
{
    for (unsigned i = 0; i < NAME_SIZE; ++i) {
        if (a[i] != b[i]) return false;
        if (!a[i]) return true;
    }
    return false;
}

bool packfs_mount(void)
{
    static const char magic[8] = "KBOYPK01";
    mounted = false;
    if (!blk_read(0, &directory)) return false;
    for (unsigned i = 0; i < sizeof magic; ++i)
        if (directory.magic[i] != magic[i]) return false;
    if (directory.count > FILE_LIMIT || directory.save_start < 1 ||
        directory.save_sectors == 0 ||
        (uint64_t)directory.save_start + directory.save_sectors > blk_capacity()) return false;
    uint64_t next = 1;
    for (unsigned i = 0; i < directory.count; ++i) {
        struct entry *entry = &directory.files[i];
        if (!entry->name[0] || entry->name[NAME_SIZE-1] || entry->start < next) return false;
        next = entry->start + ((uint64_t)entry->size + SECTOR_SIZE-1)/SECTOR_SIZE;
        if (next > directory.save_start) return false;
        for (unsigned j = 0; j < i; ++j)
            if (same_name(entry->name, directory.files[j].name)) return false;
    }
    return mounted = true;
}

static const struct entry *lookup(const char *name)
{
    if (mounted && name)
        for (unsigned i = 0; i < directory.count; ++i)
            if (same_name(directory.files[i].name, name))
                return &directory.files[i];
    return NULL;
}

bool packfs_size(const char *name, size_t *length)
{
    const struct entry *entry = lookup(name);
    if (!entry || !length) return false;
    *length = entry->size;
    return true;
}

bool packfs_read(const char *name, void *data, size_t capacity, size_t *length)
{
    const struct entry *entry = lookup(name);
    if (!entry || !length || capacity < entry->size || (entry->size && !data)) return false;
    uint8_t block[SECTOR_SIZE];
    for (size_t off = 0; off < entry->size; off += SECTOR_SIZE) {
        if (!blk_read(entry->start + off / SECTOR_SIZE, block)) return false;
        size_t n = entry->size - off;
        if (n > SECTOR_SIZE) n = SECTOR_SIZE;
        for (size_t j = 0; j < n; ++j) ((uint8_t *)data)[off+j] = block[j];
    }
    *length = entry->size;
    return true;
}

bool packfs_save_slot(uint32_t *sector, uint32_t *count)
{
    if (!mounted || !sector || !count) return false;
    *sector = directory.save_start;
    *count = directory.save_sectors;
    return true;
}

size_t packfs_slot_size(void)
{
    return mounted ? (size_t)directory.save_sectors * SECTOR_SIZE : 0;
}

bool packfs_slot_read(size_t offset, void *buffer, size_t size)
{
    size_t capacity = packfs_slot_size();
    if (!mounted || (!buffer && size) || offset > capacity || size > capacity - offset)
        return false;
    uint8_t *out = buffer, block[SECTOR_SIZE];
    while (size) {
        uint64_t sector = (uint64_t)directory.save_start + offset / SECTOR_SIZE;
        size_t skip = offset % SECTOR_SIZE, take = SECTOR_SIZE - skip;
        if (take > size) take = size;
        if (take == SECTOR_SIZE) {
            if (!blk_read(sector, out)) return false;
        } else {
            if (!blk_read(sector, block)) return false;
            memcpy(out, block + skip, take);
        }
        offset += take;
        out += take;
        size -= take;
    }
    return true;
}

bool packfs_slot_write(const void *record, size_t size)
{
    if (!record || !size || size > packfs_slot_size()) return false;
    const uint8_t *data = record;
    /* Publish the sector with the new header only after the payload writes
     * complete. A torn payload is rejected by its CRC when read. */
    size_t sectors = (size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    while (sectors) {
        size_t index = --sectors;
        const uint8_t *source = data + index * SECTOR_SIZE;
        uint8_t last[SECTOR_SIZE];
        size_t left = size - index * SECTOR_SIZE;
        if (left < SECTOR_SIZE) {
            memcpy(last, source, left);
            memset(last + left, 0, SECTOR_SIZE - left);
            source = last;
        }
        if (!blk_write((uint64_t)directory.save_start + index, source)) return false;
    }
    return true;
}
