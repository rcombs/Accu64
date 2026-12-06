.DEFAULT_GOAL := all

VARIANT ?= original
ifeq ($(VARIANT),original)
BUILD_DIR := build
ROM := rdp-dma-start
else
BUILD_DIR := build/$(VARIANT)
ROM := rdp-dma-start-$(VARIANT)
endif
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 RSP DMA START
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

ifneq ($(filter $(VARIANT),relocated no-successor),)
N64_CFLAGS += -DRDP_START_RELOCATED
endif
ifeq ($(VARIANT),no-successor)
N64_CFLAGS += -DRDP_START_NO_SUCCESSOR
N64_ASFLAGS += -DRDP_START_NO_SUCCESSOR
endif

.PHONY: all clean
all: $(ROM).z64

$(BUILD_DIR)/$(ROM).elf: $(BUILD_DIR)/guest.o $(BUILD_DIR)/producer.o

clean:
	rm -rf build rdp-dma-start.z64 rdp-dma-start-relocated.z64 rdp-dma-start-no-successor.z64

-include $(BUILD_DIR)/*.d
