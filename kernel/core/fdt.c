#include "platform.h"

enum { BEGIN_NODE = 1, END_NODE = 2, PROP = 3, NOP = 4, END = 9 };

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8 | p[3];
}

static const unsigned char *terminator(const unsigned char *p,
                                       const unsigned char *end)
{
    while (p < end && *p)
        ++p;
    return p < end ? p : 0;
}

static bool equal(const unsigned char *p, const char *s)
{
    while (*p && *p == (unsigned char)*s) {
        ++p;
        ++s;
    }
    return *p == (unsigned char)*s;
}

static bool compatible_virtio(const unsigned char *p, const unsigned char *end)
{
    while (p < end) {
        const unsigned char *nul = terminator(p, end);
        if (!nul)
            break;
        if (equal(p, "virtio,mmio"))
            return true;
        p = nul + 1;
    }
    return false;
}

/* The virt machine describes its MMIO transports as children of the root. */
bool fdt_read(uintptr_t address, struct platform_info *out)
{
    const unsigned char *blob = (const unsigned char *)(address ? address : 0x40000000u);
    if (be32(blob) != 0xd00dfeed)
        return false;
    uint32_t size = be32(blob + 4);
    uint32_t structs = be32(blob + 8), names = be32(blob + 12);
    uint32_t name_len = be32(blob + 32), struct_len = be32(blob + 36);
    if (size < 40 || structs > size || struct_len > size - structs ||
        names > size || name_len > size - names)
        return false;

    const unsigned char *p = blob + structs, *end = p + struct_len;
    const unsigned char *strings = blob + names;
    unsigned depth = 0, addr_cells = 2;
    bool chosen = false, virtio = false;
    uintptr_t base = 0;
    unsigned irq = 0;
    out->count = 0;
    out->bootargs = "";
    while ((size_t)(end - p) >= 4) {
        uint32_t token = be32(p);
        p += 4;
        if (token == BEGIN_NODE) {
            const unsigned char *nul = terminator(p, end);
            if (!nul)
                return false;
            if (++depth == 2) {
                chosen = equal(p, "chosen");
                virtio = false;
                base = 0;
                irq = 0;
            }
            size_t span = ((size_t)(nul - p) + 4) & ~(size_t)3;
            if (span > (size_t)(end - p))
                return false;
            p += span;
        } else if (token == END_NODE) {
            if (depth == 0)
                return false;
            if (depth == 2 && virtio) {
                if (!base || !irq || out->count >= 32)
                    return false;
                out->nodes[out->count++] = (struct mmio_node){ .base = base, .irq = irq };
            }
            --depth;
        } else if (token == PROP) {
            if ((size_t)(end - p) < 8)
                return false;
            uint32_t len = be32(p), off = be32(p + 4);
            p += 8;
            size_t padded = ((size_t)len + 3) & ~(size_t)3;
            if (padded > (size_t)(end - p) || off >= name_len ||
                !terminator(strings + off, strings + name_len))
                return false;
            const unsigned char *name = strings + off;
            if (depth == 1 && len == 4 && equal(name, "#address-cells"))
                addr_cells = be32(p);
            if (depth == 2) {
                if (chosen && equal(name, "bootargs") && terminator(p, p + len))
                    out->bootargs = (const char *)p;
                else if (equal(name, "compatible"))
                    virtio = compatible_virtio(p, p + len);
                else if (equal(name, "reg")) {
                    if (addr_cells == 1 && len >= 4)
                        base = be32(p);
                    else if (addr_cells == 2 && len >= 8)
                        base = (uint64_t)be32(p) << 32 | be32(p + 4);
                } else if (equal(name, "interrupts") && len >= 12 && be32(p) == 0)
                    irq = 32u + be32(p + 4);
            }
            p += padded;
        } else if (token == END) {
            return depth == 0;
        } else if (token != NOP) {
            return false;
        }
    }
    return false;
}
