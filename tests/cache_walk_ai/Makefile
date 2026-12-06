.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Cache Walk AI
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: cache-walk-ai.z64

build/cache-walk-ai.elf: build/guest.o build/walk.o

build/walk.o: ../../src/vr4300_traversal_program.S ../../src/vr4300_reuse.h
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS) -DACCU64_WEIGHTED_WALK_STAMP=1 -c -o $@ $<

clean:
	rm -rf build cache-walk-ai.z64

-include build/*.d
