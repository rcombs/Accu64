.DEFAULT_GOAL := all

VARIANT ?= legal-front
case.legal-front := 0
case.legal-back := 1
case.four-front := 2
case.four-back := 3
ifeq ($(case.$(VARIANT)),)
$(error Unknown VARIANT: $(VARIANT))
endif

BUILD_DIR := build/$(VARIANT)
ROM := loadtile-$(VARIANT)
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 LoadTile Width
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
N64_CFLAGS += -DPROBE_CASE=$(case.$(VARIANT))

.PHONY: all clean
all: $(ROM).z64

$(BUILD_DIR)/$(ROM).elf: $(BUILD_DIR)/guest.o

clean:
	rm -rf build loadtile-legal-front.z64 loadtile-legal-back.z64 loadtile-four-front.z64 loadtile-four-back.z64

-include $(BUILD_DIR)/*.d
