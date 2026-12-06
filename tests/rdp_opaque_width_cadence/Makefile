.DEFAULT_GOAL := guest.z64
BUILD_DIR := build
N64_INST ?= /opt/libdragon
ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif
N64_ROM_TITLE := "RDP Opaque Width Cadence"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_TOOLFLAGS += --size 2M
build/guest.elf: build/guest.o

.PHONY: clean
clean:
	rm -rf build guest.z64

.DELETE_ON_ERROR:
-include build/*.d
