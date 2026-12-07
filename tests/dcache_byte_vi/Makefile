.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Dcache Byte VI
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: dcache-byte-vi.z64

dcache-byte-vi.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/dcache-byte-vi.elf: build/guest.o build/work.o placements.ld

clean:
	rm -rf build dcache-byte-vi.z64

-include build/*.d
