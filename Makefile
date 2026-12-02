CROSS_COMPILE ?= aarch64-linux-gnu-
KCC := $(CROSS_COMPILE)gcc
KERNEL_CPPFLAGS := -nostdinc -isystem $(shell $(KCC) -print-file-name=include) -Ikernel/core -Ikernel/arch/aarch64 -Ikernel/mm -Ikernel/drivers/virtio -Ikernel/fs
KERNEL_CPPFLAGS += -Ikernel/sched -Ikernel/lib/include -Iapp -Iapp/gba -Iapp/audio -Iapp/input -Iapp/stress
KERNEL_CFLAGS := -std=c11 -O2 -g -Wall -Wextra -Werror -ffreestanding -fno-builtin \
                 -fno-stack-protector -fno-pie -mgeneral-regs-only -mcpu=cortex-a57
KERNEL_C := $(wildcard kernel/core/*.c kernel/lib/*.c kernel/mm/*.c kernel/fs/*.c kernel/sched/*.c \
              kernel/arch/aarch64/*.c kernel/drivers/*/*.c app/*.c app/selftest/*.c app/gba/*.c app/audio/*.c app/input/*.c app/stress/*.c)
KERNEL_ASM := $(wildcard kernel/arch/aarch64/*.S)
KERNEL_OBJECTS := $(KERNEL_ASM:%.S=build/%.o) $(KERNEL_C:%.c=build/%.o)

.PHONY: all probe run
all: build/kernel.elf

build/kernel.elf: $(KERNEL_OBJECTS) kernel/arch/aarch64/linker.ld build/libmgba_gba.a
	$(KCC) -nostdlib -static -no-pie -Wl,--build-id=none,-T,kernel/arch/aarch64/linker.ld \
	    $(KERNEL_OBJECTS) -Wl,--whole-archive build/libmgba_gba.a -Wl,--no-whole-archive -lgcc -o $@

.PHONY: check-mgba
build/libmgba_gba.a: check-mgba
	$(MAKE) --no-print-directory -f tools/mgba.mk $@

build/app/gba/%.o: KERNEL_CPPFLAGS += -Ithird_party/mgba/include -DM_CORE_GBA -DMINIMAL_CORE=2 -DDISABLE_THREADING
build/app/audio/%.o: KERNEL_CPPFLAGS += -Ithird_party/dr_libs
build/kernel/lib/%.o build/app/gba/%.o build/app/audio/%.o: KERNEL_CFLAGS := $(filter-out -mgeneral-regs-only -std=c11,$(KERNEL_CFLAGS)) -std=gnu11

build/%.o: %.c
	@mkdir -p $(dir $@)
	$(KCC) $(KERNEL_CPPFLAGS) $(KERNEL_CFLAGS) -MMD -MP -c $< -o $@

build/%.o: %.S
	@mkdir -p $(dir $@)
	$(KCC) -g -mcpu=cortex-a57 -c $< -o $@

probe: build/kernel.elf
	bash scripts/probe_boot.sh

run:
	bash scripts/run.sh

assets/music/bgm1.wav assets/music/bgm2.wav &: tools/gen_bgm.py
	python3 $<

build/disk.img: tools/mkdisk.py assets/roms/Javreak-Out.gba assets/music/bgm1.wav assets/music/bgm2.wav
	@mkdir -p $(@D)
	python3 $< $@ --game

-include $(KERNEL_OBJECTS:.o=.d)
