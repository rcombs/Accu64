.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 Zero VI Phase"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: dcache-zero-phase.z64

build/dcache-zero-phase.elf: build/guest.o build/work.o

dcache-zero-origin.z64: N64_ROM_TITLE := "Accu64 Zero Origin"
build/dcache-zero-origin.elf: build/origin.o build/work.o
build/origin.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DZERO_ORIGIN -o $@ $<

clean:
	rm -rf build dcache-zero-phase.z64 dcache-zero-origin.z64

-include build/*.d
