#include "game.h"
#include "gba.h"
#include "bgm.h"
#include "blk.h"
#include "gpu.h"
#include "kbd.h"
#include "kernel.h"
#include "packfs.h"
#include "sched.h"
#include "stats.h"
#include "sync.h"
#include "heap.h"
#include "hotkey.h"
#include "cpu_stress.h"

struct session {
    enum play_mode mode;
    const struct mmio_node *devices;
    struct semaphore done;
    bool ok;
    bool music_started;
};

static bool start_music(struct session *s)
{
    if (s->music_started) return true;
    struct mmio_node sound = s->devices[25];
    if (!sound.base || !bgm_start(sound.base, sound.irq)) {
        const char *error = bgm_error();
        notice_show(error && *error ? error : "Sound startup failed");
        notice_draw();
        gpu_present();
        return false;
    }
    return s->music_started = true;
}

static void print_stats(uint64_t elapsed, uint64_t first_frame)
{
    struct runtime_stats s = stats_snapshot();
    kprintf("GAMESTAT ms=%u frames=%u switches=%u min_audio_frames=%u underruns=%u\n",
            (unsigned)(elapsed / 1000), (unsigned)(s.frames - first_frame),
            (unsigned)s.switches, s.min_audio_frames, (unsigned)s.underruns);
}

static bool realtime_game(struct session *s)
{
    if (!start_music(s)) return false;
    if (!stress_init()) return false;
    uint64_t first_frame = stats_snapshot().frames;
    uint64_t start = time_us(), due = start, report = 5000000;
    print_stats(0, first_frame);
    kprintf("[READY] LIVE\n");
    for (;;) {
        if (!gba_frame()) return false;
        uint64_t now = time_us(), elapsed = now - start;
        if (s->mode == PLAY_AUDIO_TEST && elapsed >= 120000000) {
            print_stats(elapsed, first_frame);
            stress_report("final");
            return stats_snapshot().underruns == 0;
        }
        int command = uart_getc_timeout(0);
        if (s->mode == PLAY_STRESS_TEST && command == 'q') {
            stress_report("final");
            return !stress_active();
        }
        bool queried = command == '?';
        if (elapsed >= report || queried) {
            print_stats(elapsed, first_frame);
            stress_report(queried ? "query" : "periodic");
            report = elapsed + 5000000;
        }
        /* The GBA clocks 280896 cycles per frame at 16.777216 MHz. */
        due += 16743;
        if (due > now) thread_sleep_ms((unsigned)((due - now + 999) / 1000));
        /* Keep the frame clock through short host wake-up delays. Discard
         * old deadlines after a long stall instead of replaying a burst. */
        else if (now - due > 2 * 16743) due = now;
    }
}

static bool stepped_game(struct session *s)
{
    void *snapshot = NULL;
    size_t size = 0;
    bool saved = false, ok = true;
    kprintf("[READY] CONTROL\n");
    while (ok) {
        int command = uart_getc_timeout(1000);
        if (command < 0) { thread_sleep_ms(1); continue; }
        if (command == 'q' || command == 'r') {
            kfree(snapshot);
            if (command == 'r' && (s->mode == PLAY_AUDIO_TEST || s->mode == PLAY_STRESS_TEST))
                return realtime_game(s);
            return command == 'q' && (s->mode == PLAY_INPUT_TEST || s->mode == PLAY_HOTKEY_TEST);
        }
        if (command == 'b') {
            size = gba_state_size();
            if (!snapshot && size) snapshot = kmalloc(size);
            saved = snapshot && gba_save_state(snapshot, size);
            ok = saved;
        } else if (command == 'l') {
            ok = saved && gba_load_state(snapshot, size);
        } else if (s->mode == PLAY_HOTKEY_TEST && command == 'a') {
            start_music(s);
        } else if (s->mode == PLAY_HOTKEY_TEST && (command == 'w' || command == 'u')) {
            game_slot_limit(command == 'w');
            kprintf("slot_budget=%u\n", (unsigned)game_slot_budget());
            kprintf("slot_writes=%u\n", (unsigned)game_slot_writes());
        } else if (s->mode == PLAY_HOTKEY_TEST && command == 'h') {
            kprintf("HEAP bytes=%u\n", (unsigned)heap_bytes_in_use());
            struct runtime_stats stats = stats_snapshot();
            kprintf("AUDIO min_audio_frames=%u underruns=%u\n", stats.min_audio_frames, (unsigned)stats.underruns);
        } else {
            unsigned n;
            switch (command) {
            case 'i': n = 540; break;
            case 't': n = 420; break;
            case 'f': n = 8; break;
            case 's': n = 1; break;
            default: ok = false; n = 0; break;
            }
            for (unsigned i = 0; ok && i < n; ++i) ok = gba_frame();
        }
        if (ok) kprintf("[READY] STEP\n");
    }
    kfree(snapshot);
    return false;
}

static void game_thread(void *argument)
{
    struct session *s = argument;
    const struct mmio_node *d = s->devices;
    if (d[2].base && blk_init(d[2].base, d[2].irq) && packfs_mount() &&
        d[16].base && gpu_init(d[16].base, d[16].irq) &&
        d[18].base && kbd_init(d[18].base, d[18].irq)) {
        size_t rom_size;
        if (!packfs_size("Javreak-Out.gba", &rom_size)) {
            notice_show("Missing Javreak-Out.gba");
            notice_draw();
            gpu_present();
            if (s->mode == PLAY_MISSING_TEST) {
                kprintf("[READY] RESOURCE ERROR\n");
                s->ok = uart_getc_timeout(15000000) == 'q';
            }
        } else if (gba_open()) {
            s->ok = s->mode == PLAY_INTERACTIVE ? realtime_game(s) : stepped_game(s);
        }
        if (!s->ok && s->mode == PLAY_INTERACTIVE) {
            /* Keep the diagnostic on the scanout until the player closes QEMU. */
            for (;;) thread_sleep_ms(1000);
        }
    }
    sem_post(&s->done);
}

bool run_game(const struct mmio_node *devices, enum play_mode mode)
{
    struct session session = { .mode = mode, .devices = devices };
    sem_init(&session.done, 0);
    if (thread_create("gba", game_thread, &session, PRIO_NORMAL) < 0) return false;
    sem_wait(&session.done);
    return session.ok;
}
