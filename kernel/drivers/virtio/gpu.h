#ifndef KERNBOY_GPU_H
#define KERNBOY_GPU_H

#include <stdbool.h>
#include <stdint.h>

enum { GPU_WIDTH = 480, GPU_HEIGHT = 320 };

bool gpu_init(uintptr_t base, unsigned irq);
/* Row-major 32-bit pixels, 0x00RRGGBB on little-endian AArch64. */
uint32_t *gpu_framebuffer(void);
bool gpu_flush_rect(unsigned x, unsigned y, unsigned width, unsigned height);
bool gpu_present(void);

#endif
