#include "gba.h"
#include "gpu.h"
#include "hotkey.h"
#include "kbd.h"
#include "kernel.h"
#include "packfs.h"
#include "stats.h"
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/gba/core.h>
#include <mgba/internal/gba/input.h>
#include <mgba-util/vfs.h>
#include <stdlib.h>
#include <stdio.h>

enum { GBA_WIDTH = 240, GBA_HEIGHT = 160 };
_Static_assert(sizeof(color_t) == 4 && GPU_WIDTH == GBA_WIDTH * 2 && GPU_HEIGHT == GBA_HEIGHT * 2,
               "The software renderer uses 32-bit pixels and 2x nearest-neighbor scaling");
static color_t pixels[GBA_HEIGHT][GBA_WIDTH];
static struct mCore *game;

static void log_core(struct mLogger *logger, int category, enum mLogLevel level,
                     const char *format, va_list args)
{
    (void)logger;
    if (!(level & (mLOG_WARN | mLOG_ERROR | mLOG_FATAL)))
        return;
    char message[256];
    vsnprintf(message, sizeof(message), format, args);
    const char *name = mLogCategoryName(category);
    kprintf("mGBA %s: %s\n", name ? name : "core", message);
}

bool gba_open(void)
{
    static struct mLogger logger = {.log = log_core};
    mLogSetDefaultLogger(&logger);
    static const char name[] = "Javreak-Out.gba";
    if (game) return true;
    size_t size, got;
    if (!packfs_size(name, &size) || !size) {
        kprintf("GBA missing packfs resource %s\n", name);
        return false;
    }
    /* The VFile borrows this storage for the lifetime of the loaded ROM. */
    void *bytes = malloc(size);
    if (!bytes || !packfs_read(name, bytes, size, &got) || got != size) {
        free(bytes);
        return false;
    }
    struct mCore *core = GBACoreCreate();
    if (!core) { free(bytes); return false; }
    mCoreInitConfig(core, NULL);
    if (!core->init(core)) {
        mCoreConfigDeinit(&core->config);
        free(core);
        free(bytes);
        return false;
    }
    core->setVideoBuffer(core, &pixels[0][0], GBA_WIDTH);
    struct VFile *rom = VFileFromConstMemory(bytes, size);
    if (!rom || !core->isROM(rom) || !core->loadROM(core, rom)) {
        if (rom) rom->close(rom);
        mCoreConfigDeinit(&core->config);
        core->deinit(core);
        free(bytes);
        return false;
    }
    core->opts.useBios = false;
    core->opts.mute = true;
    core->reset(core);
    /* A null option tells mGBA to apply the current opts, including mute. */
    core->reloadConfigOption(core, NULL, NULL);
    game = core;
    uint32_t rom_crc;
    core->checksum(core, &rom_crc, mCHECKSUM_CRC32);
    game_slot_rom((uint32_t)size, rom_crc);
    kprintf("GBA %s loaded, internal HLE BIOS, ROM bytes=%u\n", name, (unsigned)size);
    return true;
}

static bool update_keys(void)
{
    struct key_event event;
    enum kbd_result result;
    while ((result = kbd_next_event(&event)) == KBD_EVENT) {
        if (event.down) hotkey_down(event.code);
    }
    if (result == KBD_ERROR) return false;
    static const struct { uint16_t evdev; enum GBAKey key; } keys[] = {
        {103, GBA_KEY_UP}, {108, GBA_KEY_DOWN}, {105, GBA_KEY_LEFT}, {106, GBA_KEY_RIGHT},
        {44, GBA_KEY_A}, {45, GBA_KEY_B}, {28, GBA_KEY_START}
    };
    unsigned bits = 0;
    for (unsigned i = 0; i < sizeof(keys) / sizeof(*keys); ++i)
        if (kbd_key_down(keys[i].evdev)) bits |= 1u << keys[i].key;
    game->setKeys(game, bits);
    return true;
}

bool gba_frame(void)
{
    if (!game || !update_keys()) return false;
    uint32_t *output = gpu_framebuffer();
    if (!output) return false;
    game->runFrame(game);
    for (unsigned y = 0; y < GBA_HEIGHT; ++y) {
        uint32_t *row = output + 2 * y * GPU_WIDTH;
        for (unsigned x = 0; x < GBA_WIDTH; ++x) {
            uint32_t p = pixels[y][x];
            uint32_t rgb = ((p & 255) << 16) | (p & 0xff00) | ((p >> 16) & 255);
            row[2*x] = row[2*x + 1] = rgb;
            row[GPU_WIDTH + 2*x] = row[GPU_WIDTH + 2*x + 1] = rgb;
        }
    }
    notice_draw();
    if (!gpu_present()) return false;
    stats_frame();
    return true;
}

size_t gba_state_size(void) { return game ? game->stateSize(game) : 0; }
bool gba_save_state(void *state, size_t size)
{
    return game && state && size == gba_state_size() && game->saveState(game, state);
}
bool gba_load_state(const void *state, size_t size)
{
    return game && state && size == gba_state_size() && game->loadState(game, state);
}
