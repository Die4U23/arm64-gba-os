#include "gba.h"
#include "blk.h"
#include "packfs.h"
#include <mgba-util/crc32.h>
#include <stdlib.h>
#include <string.h>

/* Little-endian disk format. All words and the payload start aligned. */
struct save_header {
    char magic[8];
    uint32_t version, header_size;
    uint32_t rom_crc, rom_size;
    uint32_t state_size, state_crc;
};
_Static_assert(sizeof(struct save_header) == 32, "Packfs save header layout");
static const char magic[8] = "KBOYSV01";
static uint32_t rom_size, rom_crc;
static bool limit_write;

void game_slot_rom(uint32_t size, uint32_t crc)
{
    rom_size = size;
    rom_crc = crc;
}

void game_slot_limit(bool enabled) { limit_write = enabled; }
uint64_t game_slot_writes(void) { return blk_write_count(); }

size_t game_slot_budget(void)
{
    size_t capacity = packfs_slot_size();
    if (limit_write) {
        size_t limit = sizeof(struct save_header) + gba_state_size() - 1;
        if (capacity > limit) capacity = limit;
    }
    return capacity;
}

const char *game_slot_save(void)
{
    size_t size = gba_state_size();
    if (!size || size > UINT32_MAX) return "Save state invalid";
    size_t total = sizeof(struct save_header) + size;
    if (total > game_slot_budget()) return "Save slot too small";
    /* The pinned serializer leaves reserved fields untouched. */
    struct save_header *h = calloc(1, total);
    if (!h) return "Out of memory";
    void *payload = h + 1;
    const char *message = "Save state invalid";
    if (gba_save_state(payload, size)) {
        memcpy(h->magic, magic, sizeof(magic));
        h->version = 1;
        h->header_size = sizeof(*h);
        h->rom_crc = rom_crc;
        h->rom_size = rom_size;
        h->state_size = (uint32_t)size;
        h->state_crc = doCrc32(payload, size);
        message = packfs_slot_write(h, total) ? "Saved" : "Save I/O error";
    }
    free(h);
    return message;
}

const char *game_slot_load(void)
{
    struct save_header h;
    static const struct save_header empty;
    if (!packfs_slot_read(0, &h, sizeof(h))) return "Save I/O error";
    if (!memcmp(&h, &empty, sizeof(h))) return "Save slot empty";
    if (memcmp(h.magic, magic, sizeof(magic)) || h.version != 1 || h.header_size != sizeof(h))
        return "Save format invalid";
    if (h.rom_size != rom_size || h.rom_crc != rom_crc) return "Save ROM mismatch";
    size_t size = gba_state_size();
    if (!size || h.state_size != size || size > packfs_slot_size() - sizeof(h))
        return "Save state invalid";

    void *payload = malloc(size);
    if (!payload) return "Out of memory";
    const char *message;
    if (!packfs_slot_read(sizeof(h), payload, size)) message = "Save I/O error";
    else if (doCrc32(payload, size) != h.state_crc) message = "Save checksum mismatch";
    else message = gba_load_state(payload, size) ? "Loaded" : "Save state invalid";
    free(payload);
    return message;
}
