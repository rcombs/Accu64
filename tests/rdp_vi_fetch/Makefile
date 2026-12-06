.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 RDP VI Fetch
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: rdp-vi-fetch.z64

build/rdp-vi-fetch.elf: build/guest.o

clean:
	rm -rf build rdp-vi-fetch.z64

-include build/*.d
