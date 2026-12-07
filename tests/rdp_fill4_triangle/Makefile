.DEFAULT_GOAL := all

VARIANT ?= rgba4-long
case.nop-long := 0
case.rgba16-long := 1
case.rgba4-short := 2
case.rgba4-long := 3
case.rgba4-write := 4
case.moving-short := 5
case.moving-long := 6
case.step-long := 7
ifeq ($(case.$(VARIANT)),)
$(error Unknown VARIANT: $(VARIANT))
endif

BUILD_DIR := build/$(VARIANT)
ROM := fill4-triangle-$(VARIANT)
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 Fill4 Tri"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
N64_CFLAGS += -DFILL4_TRI_CASE=$(case.$(VARIANT))
ifneq ($(filter moving-short moving-long step-long,$(VARIANT)),)
N64_CFLAGS += -DFILL4_SINGLE_RASTER
endif

.PHONY: all clean
all: $(ROM).z64

$(BUILD_DIR)/$(ROM).elf: $(BUILD_DIR)/guest.o

clean:
	rm -rf build fill4-triangle-*.z64

-include $(BUILD_DIR)/*.d
