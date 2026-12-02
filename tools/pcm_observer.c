/* Host-only QEMU 8.2 TCG plugin ABI v1 (qemu/qemu-plugin.h). Execution
 * callbacks at three frozen guest symbols never stop or write the guest.
 * The same DSO observes successful writes to this run's WAV stream. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

struct qemu_plugin_tb;
typedef uint64_t plugin_id;
extern uint64_t qemu_plugin_tb_vaddr(const struct qemu_plugin_tb *);
extern void qemu_plugin_register_vcpu_tb_trans_cb(plugin_id,
    void (*)(plugin_id, struct qemu_plugin_tb *));
extern void qemu_plugin_register_vcpu_tb_exec_cb(struct qemu_plugin_tb *,
    void (*)(unsigned, void *), int, void *);
int qemu_plugin_version = 1;

static unsigned long long addr[7];
static const unsigned char *ram;
static int logfd = -1;
static _Atomic(FILE *) sink;
static atomic_uint_fast64_t sink_frames;

static uint32_t guest_value(unsigned slot, size_t bytes)
{
    uint32_t value = 0;
    memcpy(&value, ram + (addr[slot] - 0x40000000u), bytes);
    return value;
}

static void mark(const char *event)
{
    dprintf(logfd, "%s %llu %u %u %u %u\n", event,
            (unsigned long long)atomic_load(&sink_frames), guest_value(3, 4),
            guest_value(4, 2), guest_value(5, 2), guest_value(6, 1));
}

static void executed(unsigned cpu, void *label)
{
    (void)cpu;
    mark(label);
}

static void translated(plugin_id id, struct qemu_plugin_tb *tb)
{
    (void)id;
    static const char *const labels[] = {"play", "phase", "off"};
    uint64_t pc = qemu_plugin_tb_vaddr(tb);
    for (unsigned i = 0; i < 3; ++i)
        if (pc == addr[i])
            qemu_plugin_register_vcpu_tb_exec_cb(tb, executed, 0, (void *)labels[i]);
}

int qemu_plugin_install(plugin_id id, const void *info, int argc, char **argv)
{
    (void)info; (void)argc; (void)argv;
    const char *values = getenv("KERNBOY_PCM_ADDRS");
    if (!values || sscanf(values, "%llx %llx %llx %llx %llx %llx %llx",
            &addr[0], &addr[1], &addr[2], &addr[3], &addr[4], &addr[5], &addr[6]) != 7)
        return -1;
    for (unsigned i = 0; i < 7; ++i)
        if (addr[i] < 0x40000000 || addr[i] >= 0x50000000-4)
            return -1;
    int fd = open(getenv("KERNBOY_PCM_RAM"), O_RDONLY);
    if (fd < 0) return -1;
    ram = mmap(NULL, 256u << 20, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    logfd = open(getenv("KERNBOY_PCM_LOG"), O_WRONLY|O_APPEND);
    if (ram == MAP_FAILED || logfd < 0) return -1;
    qemu_plugin_register_vcpu_tb_trans_cb(id, translated);
    return 0;
}

size_t fwrite(const void *buf, size_t size, size_t count, FILE *file)
{
    /* QEMU wavaudio.c opens a canonical RIFF header, writes PCM with fwrite,
     * then seeks back twice to patch the four-byte RIFF/data lengths. */
    flockfile(file);
    if (!sink && size*count == 44 && !memcmp(buf, "RIFF", 4) &&
        !memcmp((const char *)buf+36, "data", 4)) {
        struct stat target, stream;
        const char *name = getenv("KERNBOY_PCM_WAV");
        if (name && !stat(name, &target) && !fstat(fileno(file), &stream) &&
            target.st_dev == stream.st_dev && target.st_ino == stream.st_ino)
            sink = file;
    }
    off_t pos = file == sink ? ftello(file) : -1;
    size_t n = fwrite_unlocked(buf, size, count, file);
    if (file == sink && pos >= 44 && n)
        atomic_fetch_add(&sink_frames, n*size/4);
    funlockfile(file);
    return n;
}

int fclose(FILE *file)
{
    int (*original)(FILE *) = dlsym(RTLD_NEXT, "fclose");
    int tracked = file == sink;
    int rc = original(file);
    if (tracked && rc == 0 && logfd >= 0) {
        mark("sink-close");
        sink = NULL;
    }
    return rc;
}
