.DEFAULT_GOAL := all

BUILD_DIR := build
ROM := dcache-zero-vi
VARIANT := original
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Dcache Zero VI
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(strip $(FIRST8_GAP)),)
ifeq ($(filter 0 16 48,$(FIRST8_GAP)),)
$(error FIRST8_GAP must be 0, 16, or 48)
endif
ifneq ($(words $(FIRST8_GAP)),1)
$(error FIRST8_GAP must select one spacing)
endif
VARIANT := first8-$(FIRST8_GAP)
BUILD_DIR := build/$(VARIANT)
CFLAGS += -DDCACHE_ZERO_FIRST8_GAP=$(FIRST8_GAP)
ASFLAGS += -DDCACHE_ZERO_FIRST8_GAP=$(FIRST8_GAP)
endif

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: $(ROM).z64

$(BUILD_DIR)/$(ROM).elf: $(BUILD_DIR)/guest.o $(BUILD_DIR)/work.o

# Keep the ELF basename recorded in the ROM table of contents.
$(ROM).z64: build/current-variant

.PHONY: force-variant
build/current-variant: force-variant
	@mkdir -p build
	@printf '%s\n' '$(VARIANT)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

clean:
	rm -rf build $(ROM).z64

-include $(BUILD_DIR)/*.d
