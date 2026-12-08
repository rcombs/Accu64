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
N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)

.PHONY: all clean
all: cached-word-pair.z64
build/cached-word-pair.elf: build/guest.o build/work.o placements.ld

clean:
	rm -rf build cached-word-pair.z64

-include build/*.d
