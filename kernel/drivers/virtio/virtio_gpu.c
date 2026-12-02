#include "kernel.h"
#include "platform.h"
#include "virtio.h"
#include "gpu.h"

enum {
    RESOURCE = 1, FORMAT_B8G8R8X8 = 2,
    GET_DISPLAY_INFO = 0x100, RESOURCE_CREATE_2D = 0x101, SET_SCANOUT = 0x103,
    RESOURCE_FLUSH = 0x104, TRANSFER_TO_HOST_2D = 0x105, RESOURCE_ATTACH_BACKING = 0x106,
    OK_NODATA = 0x1100, OK_DISPLAY_INFO = 0x1101
};

struct gpu_header {
    uint32_t type, flags;
    uint64_t fence;
    uint32_t context;
    uint8_t ring, padding[3];
};
struct rect { uint32_t x, y, width, height; };
struct display_info {
    struct gpu_header header;
    struct { struct rect area; uint32_t enabled, flags; } displays[16];
};
_Static_assert(sizeof(struct gpu_header) == 24, "VirtIO GPU control header");
_Static_assert(sizeof(struct display_info) == 408, "VirtIO GPU display info");

static struct vdev device;
static struct vqueue control;
static _Alignas(4096) uint32_t pixels[GPU_HEIGHT * GPU_WIDTH];

static bool gpu_command(void *request, uint32_t request_size, void *reply,
                        uint32_t reply_size, uint32_t expected)
{
    struct vbuf buffers[] = {{request, request_size, false}, {reply, reply_size, true}};
    uint32_t received = 0;
    if (!vq_sync(&control, buffers, 2, &received))
        return false;
    struct gpu_header *response = reply;
    if (received != reply_size || response->type != expected) {
        struct gpu_header *cmd = request;
        kprintf("gpu cmd=0x%x response=0x%x bytes=%u\n", cmd->type, response->type, received);
        return false;
    }
    return true;
}

static bool gpu_ok(void *request, uint32_t bytes)
{
    struct gpu_header reply = {0};
    return gpu_command(request, bytes, &reply, sizeof(reply), OK_NODATA);
}

bool gpu_init(uintptr_t base, unsigned irq)
{
    if (!vio_begin(&device, base, irq) || !vq_init(&device, &control, 0, 16) ||
        !vio_ready(&device))
        return false;
    struct gpu_header query = {.type = GET_DISPLAY_INFO};
    struct display_info info = {0};
    if (!gpu_command(&query, sizeof(query), &info, sizeof(info), OK_DISPLAY_INFO) ||
        !info.displays[0].enabled || info.displays[0].area.width != GPU_WIDTH ||
        info.displays[0].area.height != GPU_HEIGHT)
        return false;

    struct {
        struct gpu_header header;
        uint32_t resource, format, width, height;
    } create = {{.type = RESOURCE_CREATE_2D}, RESOURCE, FORMAT_B8G8R8X8, GPU_WIDTH, GPU_HEIGHT};
    struct {
        struct gpu_header header;
        uint32_t resource, entries;
        uint64_t address;
        uint32_t length, padding;
    } attach = {{.type = RESOURCE_ATTACH_BACKING}, RESOURCE, 1, (uintptr_t)pixels, sizeof(pixels), 0};
    struct {
        struct gpu_header header;
        struct rect area;
        uint32_t scanout, resource;
    } scanout = {{.type = SET_SCANOUT}, {0, 0, GPU_WIDTH, GPU_HEIGHT}, 0, RESOURCE};
    return gpu_ok(&create, sizeof(create)) && gpu_ok(&attach, sizeof(attach)) &&
           gpu_ok(&scanout, sizeof(scanout));
}

uint32_t *gpu_framebuffer(void)
{
    return pixels;
}

bool gpu_flush_rect(unsigned x, unsigned y, unsigned width, unsigned height)
{
    if (!width || !height || x >= GPU_WIDTH || y >= GPU_HEIGHT ||
        width > GPU_WIDTH - x || height > GPU_HEIGHT - y)
        return false;
    struct rect area = {x, y, width, height};
    struct {
        struct gpu_header header;
        struct rect area;
        uint64_t offset;
        uint32_t resource, padding;
    } transfer = {{.type = TRANSFER_TO_HOST_2D}, area,
                  (y * GPU_WIDTH + x) * sizeof(uint32_t), RESOURCE, 0};
    struct {
        struct gpu_header header;
        struct rect area;
        uint32_t resource, padding;
    } flush = {{.type = RESOURCE_FLUSH}, area, RESOURCE, 0};
    return gpu_ok(&transfer, sizeof(transfer)) && gpu_ok(&flush, sizeof(flush));
}

bool gpu_present(void)
{
    return gpu_flush_rect(0, 0, GPU_WIDTH, GPU_HEIGHT);
}
