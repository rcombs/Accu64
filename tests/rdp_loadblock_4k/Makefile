.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 LoadBlock 4K
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: loadblock-4k.z64

build/loadblock-4k.elf: build/guest.o

build/loadblock-short.elf: build/short_guest.o

build/short_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (short LoadBlock)"
	$(CC) -c $(CFLAGS) -DACCU64_LOADBLOCK_SHORT -o $@ $<

clean:
	rm -rf build loadblock-4k.z64 loadblock-short.z64

-include build/*.d
