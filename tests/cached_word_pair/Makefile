.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 Cached Pairs"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
cached-word-pair.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
cached-word-pair-mixed.z64: N64_LDFLAGS := -Tmixed-placements.ld $(N64_LDFLAGS)
cached-word-pair-mixed.z64: N64_ROM_TITLE := "Accu64 Mixed Load Pairs"
cached-byte-pair.z64: N64_LDFLAGS := -Tbyte-placements.ld $(N64_LDFLAGS)
cached-byte-pair.z64: N64_ROM_TITLE := "Accu64 Byte Pairs"

.PHONY: all clean
all: cached-word-pair.z64
build/cached-word-pair.elf: build/guest.o build/work.o placements.ld

build/cached-word-pair-mixed.elf: build/mixed.o build/mixed-work.o mixed-placements.ld

build/cached-byte-pair.elf: build/byte.o build/byte-work.o build/work.o byte-placements.ld

clean:
	rm -rf build cached-word-pair.z64 cached-word-pair-mixed.z64 cached-byte-pair.z64

-include build/*.d
