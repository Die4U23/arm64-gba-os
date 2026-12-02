# The vendor tree contains the translation units used by the GBA core.
VENDOR := third_party/mgba
SOURCES := $(sort $(shell find $(VENDOR)/src -type f -name '*.c'))
HOST_OBJS := $(patsubst $(VENDOR)/%.c,build/mgba/host/%.o,$(SOURCES))
ARM_OBJS := $(patsubst $(VENDOR)/%.c,build/mgba/aarch64/%.o,$(SOURCES))
CROSS_COMPILE ?= aarch64-linux-gnu-

# Optional frontend/library features are disabled by leaving their macros
# undefined. MINIMAL_CORE is numeric and must match the public mCore layout.
DEFINES := -DM_CORE_GBA -DMINIMAL_CORE=2 -DDISABLE_THREADING -DBUILD_STATIC \
           -DNDEBUG -D_DEFAULT_SOURCE -DHAVE_LOCALE -DHAVE_LOCALTIME_R \
           -DHAVE_STRDUP -DHAVE_STRNDUP -DHAVE_USELOCALE
COMMON := -std=gnu11 -I$(VENDOR)/include -I$(VENDOR)/src $(DEFINES) \
          -ffunction-sections -fdata-sections -Werror=implicit-function-declaration

.PHONY: all
all: build/host_mgba_probe build/mgba_undefined_syms.txt

build/mgba/host/%.o: $(VENDOR)/%.c tools/mgba.mk
	@mkdir -p $(@D)
	$(CC) $(COMMON) -O2 -MMD -MP -c $< -o $@

build/mgba/aarch64/%.o: $(VENDOR)/%.c tools/mgba.mk
	@mkdir -p $(@D)
	$(CROSS_COMPILE)gcc $(COMMON) -nostdinc -Ikernel/lib/include \
	    -isystem $(shell $(CROSS_COMPILE)gcc -print-file-name=include) -ffreestanding -O3 -fno-pie \
	    -fno-stack-protector -U_FORTIFY_SOURCE -mno-outline-atomics -MMD -MP -c $< -o $@

build/libmgba_host.a: $(HOST_OBJS)
	$(RM) $@.tmp
	$(AR) rcs $@.tmp $^
	mv $@.tmp $@

build/libmgba_gba.a: $(ARM_OBJS)
	$(RM) $@.tmp
	$(CROSS_COMPILE)ar rcs $@.tmp $^
	mv $@.tmp $@

build/host_mgba_probe: tools/host_mgba_probe.c build/libmgba_host.a tools/mgba.mk
	$(CC) $(COMMON) -O2 $< build/libmgba_host.a -Wl,--gc-sections -lm -o $@

# Resolve references between archive members before enumerating the symbols
# the freestanding executable would need from outside mGBA.
build/mgba/all-aarch64.o: build/libmgba_gba.a
	$(CROSS_COMPILE)ld -r -o $@ --whole-archive $< --no-whole-archive

build/mgba_undefined_syms.txt: build/mgba/all-aarch64.o
	$(CROSS_COMPILE)nm -u -P $< > $@.nm
	awk '{ print $$1 }' $@.nm | LC_ALL=C sort -u > $@.tmp
	mv $@.tmp $@
	$(RM) $@.nm

-include $(HOST_OBJS:.o=.d) $(ARM_OBJS:.o=.d)
