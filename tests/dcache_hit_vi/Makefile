.DEFAULT_GOAL := all

VARIANT ?= cache-sync
short.cache-sync := 0
short.empty := 1
short.cache-pair := 2
ifeq ($(short.$(VARIANT)),)
$(error VARIANT must be cache-sync, empty or cache-pair)
endif

BUILD_DIR := build/$(VARIANT)
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Dcache Hit VI
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
CFLAGS += -DDCACHE_HIT_SHORT_BODY=$(short.$(VARIANT))
ASFLAGS += -DDCACHE_HIT_SHORT_BODY=$(short.$(VARIANT))

.PHONY: all clean
all: dcache-hit-vi.z64

$(BUILD_DIR)/dcache-hit-vi.elf: $(BUILD_DIR)/guest.o $(BUILD_DIR)/work.o

# libdragon records the ELF basename in the ROM table of contents.
# Keep the qualified basename while switching between object directories.
dcache-hit-vi.z64: build/current-variant

.PHONY: force-variant
build/current-variant: force-variant
	@mkdir -p build
	@printf '%s\n' '$(VARIANT)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

clean:
	rm -rf build dcache-hit-vi.z64

-include $(BUILD_DIR)/*.d
