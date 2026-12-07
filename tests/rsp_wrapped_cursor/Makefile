.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 RSP Wrapped Cursor"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: rsp-wrapped-cursor.z64

build/rsp-wrapped-cursor.elf: build/guest.o build/program.o

clean:
	rm -rf build rsp-wrapped-cursor.z64

.DELETE_ON_ERROR:
-include build/*.d
