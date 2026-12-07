.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 LoadTile TMEM
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: loadtile-tmem.z64

build/loadtile-tmem.elf: build/guest.o
build/loadtile-reversed-t.elf: build/reversed_guest.o

build/reversed_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_LOADTILE_REVERSED_T -o $@ $<

clean:
	rm -rf build loadtile-tmem.z64 loadtile-reversed-t.z64

-include build/*.d
