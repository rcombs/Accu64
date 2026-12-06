.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Serial PI
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0
N64_MKDFS_ROOT := build/filesystem

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: pi-serial.z64

pi-serial.z64: build/pi-serial.elf build/pi-serial.dfs
build/pi-serial.elf: build/guest.o
build/pi-serial.dfs: build/filesystem/payload.bin

build/filesystem/payload.bin: Makefile
	@mkdir -p $(@D)
	python3 -c 'import struct, sys; sys.stdout.buffer.write(struct.pack(">8192H", *((i * 0x9e37 ^ i >> 3 ^ 0x4567) & 0xffff for i in range(8192))))' > $@

clean:
	rm -rf build pi-serial.z64

-include build/*.d
