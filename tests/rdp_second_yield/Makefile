.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Second Yield
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)

.PHONY: all clean
all: rdp-second-yield.z64

build/rdp-second-yield.elf: build/guest.o build/producer.o placements.ld

clean:
	rm -rf build rdp-second-yield.z64

-include build/*.d
