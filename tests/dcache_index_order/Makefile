.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Dcache Index Order
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: dcache-index-order.z64

build/dcache-index-order.elf: build/guest.o build/work.o

clean:
	rm -rf build dcache-index-order.z64

-include build/*.d

dcache-index-order.z64: N64_LDFLAGS := -Taddress.ld $(N64_LDFLAGS)
build/dcache-index-order.elf: address.ld
