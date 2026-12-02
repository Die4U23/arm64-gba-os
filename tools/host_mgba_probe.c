#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/gba/core.h>
#include <mgba/internal/gba/input.h>
#include <mgba-util/vfs.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 240, HEIGHT = 160, PIXELS = WIDTH * HEIGHT };
_Static_assert(sizeof(color_t) == 4, "The probe needs mGBA's 32-bit renderer");
static color_t frame[PIXELS], reference[PIXELS];

static unsigned char *read_rom(const char *path, size_t *length) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        perror(path);
        return NULL;
    }
    long size = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        size = ftell(file);
    }
    unsigned char *data = NULL;
    if (size > 0 && fseek(file, 0, SEEK_SET) == 0) {
        data = malloc((size_t)size);
        if (data && fread(data, 1, (size_t)size, file) != (size_t)size) {
            free(data);
            data = NULL;
        }
    }
    fclose(file);
    if (data) {
        *length = (size_t)size;
    } else {
        fprintf(stderr, "Could not read ROM: %s\n", path);
    }
    return data;
}

static void run_frames(struct mCore *core, unsigned keys, unsigned count) {
    core->setKeys(core, keys);
    for (unsigned i = 0; i < count; ++i) {
        core->runFrame(core);
    }
}

static bool write_frame(void) {
    const char *path = "build/probe_frame.ppm";
    FILE *file = fopen(path, "wb");
    if (!file) {
        perror(path);
        return false;
    }
    bool written = fprintf(file, "P6\n%d %d\n255\n", WIDTH, HEIGHT) > 0;
    bool nonuniform = false;
    for (size_t y = 0; written && y < HEIGHT; ++y) {
        unsigned char row[WIDTH * 3];
        for (size_t x = 0; x < WIDTH; ++x) {
            color_t p = frame[y * WIDTH + x];
            row[3 * x] = (unsigned char)p;
            row[3 * x + 1] = (unsigned char)(p >> 8);
            row[3 * x + 2] = (unsigned char)(p >> 16);
            nonuniform |= ((p ^ frame[0]) & 0x00ffffffu) != 0;
        }
        written = fwrite(row, 1, sizeof(row), file) == sizeof(row);
    }
    if (fclose(file) != 0 || !written) {
        fprintf(stderr, "Could not write %s\n", path);
        return false;
    }
    printf("frame=300 ppm=%s nonuniform=%s\n", path, nonuniform ? "yes" : "no");
    return nonuniform;
}

/* Branch at the same emulated frame so ordinary animation cannot pass this test. */
static bool check_key(struct mCore *core, void *state, enum GBAKey key,
                      const char *name, unsigned held, unsigned released) {
    if (!core->saveState(core, state)) {
        return false;
    }
    run_frames(core, 0, held + released);
    memcpy(reference, frame, sizeof(frame));
    if (!core->loadState(core, state)) {
        return false;
    }
    run_frames(core, 1u << key, held);
    run_frames(core, 0, released);
    size_t changed = 0;
    for (size_t i = 0; i < PIXELS; ++i) {
        changed += ((reference[i] ^ frame[i]) & 0x00ffffffu) != 0;
    }
    printf("key=%s changed_rgb_pixels=%zu\n", name, changed);
    return changed != 0;
}

static void play_60_frames(struct mCore *core) {
    run_frames(core, 1u << GBA_KEY_LEFT, 15);
    run_frames(core, 0, 15);
    run_frames(core, 1u << GBA_KEY_RIGHT, 15);
    run_frames(core, 0, 15);
}

static bool probe_rom(struct mCore *core, void *state) {
    run_frames(core, 0, 300);
    if (!write_frame()) {
        return false;
    }
    /* Javreak-Out's intro lasts 390 frames, followed by a 60-frame title fade. */
    run_frames(core, 0, 240);
    /* Level 1 builds the brick columns before enabling the paddle. At 420
     * released frames the pinned ROM shows the completed board and Ready?. */
    if (!check_key(core, state, GBA_KEY_START, "Start", 2, 420) ||
        !check_key(core, state, GBA_KEY_LEFT, "Left", 12, 1) ||
        !check_key(core, state, GBA_KEY_RIGHT, "Right", 12, 1)) {
        return false;
    }
    /* A launches the ball from the ready screen. */
    run_frames(core, 1u << GBA_KEY_A, 1);
    run_frames(core, 0, 1);
    if (!core->saveState(core, state)) {
        return false;
    }
    play_60_frames(core);
    memcpy(reference, frame, sizeof(frame));
    if (!core->loadState(core, state)) {
        return false;
    }
    play_60_frames(core);
    bool equal = memcmp(reference, frame, sizeof(frame)) == 0;
    printf("replay_frames=60 framebuffer_bytes=%zu equal=%s\n",
           sizeof(frame), equal ? "yes" : "no");
    return equal;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s assets/roms/Javreak-Out.gba\n", argv[0]);
        return 2;
    }
    size_t length = 0;
    unsigned char *rom = read_rom(argv[1], &length);
    if (!rom) {
        return 1;
    }
    struct mCore *core = GBACoreCreate();
    mCoreInitConfig(core, NULL);
    struct mStandardLogger logger = {0};
    mStandardLoggerInit(&logger);
    logger.d.filter->defaultLevels = mLOG_WARN | mLOG_ERROR | mLOG_FATAL;
    logger.logToStdout = true;
    mLogSetDefaultLogger(&logger.d);
    if (!core->init(core)) {
        fputs("mGBA initialization failed\n", stderr);
        mCoreConfigDeinit(&core->config);
        free(core);
        free(rom);
        mLogSetDefaultLogger(NULL);
        mStandardLoggerDeinit(&logger);
        return 1;
    }
    core->setVideoBuffer(core, frame, WIDTH);
    struct VFile *vf = VFileFromConstMemory(rom, length);
    bool success = false;
    if (vf && core->isROM(vf) && core->loadROM(core, vf)) {
        /* loadROM transferred vf to the core. No external BIOS is loaded. */
        core->reset(core);
        size_t state_size = core->stateSize(core);
        printf("rom=%s bios=internal state_bytes=%zu\n", argv[1], state_size);
        void *state = state_size ? malloc(state_size) : NULL;
        success = state && probe_rom(core, state);
        free(state);
    } else {
        fprintf(stderr, "Could not load GBA ROM: %s\n", argv[1]);
        if (vf) {
            vf->close(vf);
        }
    }
    mCoreConfigDeinit(&core->config);
    core->deinit(core);
    free(rom);
    mLogSetDefaultLogger(NULL);
    mStandardLoggerDeinit(&logger);
    return success ? 0 : 1;
}
