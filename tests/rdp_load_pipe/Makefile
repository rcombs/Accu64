.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Load Pipe
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: load-pipe.z64
build/load-pipe.elf: build/guest.o
build/load-pipe-pair.elf: build/guest-pair.o
build/guest-pair.o: guest.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -DLOAD_PIPE_PAIR -MMD -MP -c $< -o $@

clean:
	rm -rf build load-pipe.z64 load-pipe-pair.z64

-include build/*.d
