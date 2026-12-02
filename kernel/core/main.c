#include "kernel.h"
#include "platform.h"
#include "game.h"
#include "sched.h"

static const char *device_name(uint32_t id)
{
    switch (id) {
    case 2: return "blk";
    case 16: return "gpu";
    case 18: return "keyboard";
    case 25: return "sound";
    default: return "unknown";
    }
}

static bool has_arg(const char *args, const char *word)
{
    if (!args) return false;
    while (*args) {
        while (*args == ' ') ++args;
        const char *end = args;
        while (*end && *end != ' ') ++end;
        const char *p = args, *q = word;
        while (p < end && *q && *p == *q) { ++p; ++q; }
        if (p == end && !*q) return true;
        args = end;
    }
    return false;
}

void kmain(uint64_t dtb_addr)
{
    struct platform_info platform;
    uintptr_t dtb = dtb_addr ? dtb_addr : 0x40000000u;
    kprintf("kernboy | AArch64 virt MMIO probe\ndtb_addr=%p (entry x0); FDT=%p\n",
            (void *)(uintptr_t)dtb_addr, (void *)dtb);
    if (!fdt_read(dtb, &platform)) {
        kprintf("[FAIL] FDT invalid or unsupported\n");
        psci_system_off();
    }
    kprintf("bootargs=%s\n", platform.bootargs ? platform.bootargs : "");
    struct mmio_node devices[26] = {0};
    unsigned found = 0;
    for (unsigned i = 0; i < platform.count; ++i) {
        struct mmio_node node = platform.nodes[i];
        uintptr_t base = node.base;
        if (mmio_read32(base) != 0x74726976u) continue;
        uint32_t id = mmio_read32(base + 8);
        if (!id) continue;
        kprintf("slot=%u base=%p Version=%u DeviceID=%u (%s) VendorID=0x%x IRQ=%u\n",
                (unsigned)((base - 0x0a000000u) / 0x200u), (void *)base,
                mmio_read32(base + 4), id, device_name(id), mmio_read32(base + 12), node.irq);
        if (id < 26) devices[id] = node;
        ++found;
    }
    const char *args = platform.bootargs;
    bool play = has_arg(args, "mode=play");
    if (!play && !has_arg(args, "mode=test")) {
        kprintf("probe_complete devices=%u; PSCI SYSTEM_OFF\n", found);
        psci_system_off();
    }

    platform_init();
    typedef void (*constructor)(void);
    extern constructor __init_array_start[], __init_array_end[];
    for (constructor *fn = __init_array_start; fn != __init_array_end; ++fn) (*fn)();
    sched_init();
    const char *name = "unknown";
    bool ok = false;
    if (play) { name = "play"; ok = run_game(devices, PLAY_INTERACTIVE); }
    else if (has_arg(args, "case=T01")) { name = "T01"; ok = test_t01(); }
    else if (has_arg(args, "case=T02")) { name = "T02"; ok = test_t02(); }
    else if (has_arg(args, "case=T03")) { name = "T03"; ok = test_t03(); }
    else if (has_arg(args, "case=T04")) { name = "T04"; ok = test_t04(); }
    else if (has_arg(args, "case=T08")) { name = "T08"; ok = run_game(devices, PLAY_INPUT_TEST); }
    else if (has_arg(args, "case=T09")) { name = "T09"; ok = run_game(devices, PLAY_AUDIO_TEST); }
    else if (has_arg(args, "case=T13")) { name = "T13"; ok = run_game(devices, PLAY_STRESS_TEST); }
    else if (has_arg(args, "case=T10") || has_arg(args, "case=T11") ||
             has_arg(args, "case=T12") || has_arg(args, "case=T14")) {
        if (has_arg(args, "case=T10")) name = "T10";
        else if (has_arg(args, "case=T11")) name = "T11";
        else if (has_arg(args, "case=T12")) name = "T12";
        else name = "T14";
        ok = run_game(devices, has_arg(args, "expect=missing") ? PLAY_MISSING_TEST : PLAY_HOTKEY_TEST);
    }
    else {
        static const struct device_test {
            const char *arg, *name;
            unsigned id;
            bool (*run)(uintptr_t, unsigned);
        } cases[] = {
            {"case=T05", "T05", 16, test_gpu}, {"case=T06", "T06", 2, test_block},
            {"case=T07", "T07", 25, test_sound}, {"case=KBD", "KBD", 18, test_keyboard}
        };
        for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            if (!has_arg(args, cases[i].arg)) continue;
            name = cases[i].name;
            struct mmio_node node = devices[cases[i].id];
            ok = node.base && cases[i].run(node.base, node.irq);
            break;
        }
    }
    kprintf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    psci_system_off();
}
