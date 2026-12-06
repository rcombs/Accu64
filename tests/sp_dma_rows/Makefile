.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 SP DMA Rows
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
N64_LDFLAGS := -Taddress.ld $(N64_LDFLAGS)

.PHONY: all clean
all: sp-dma-rows.z64

build/sp-dma-rows.elf: build/guest.o build/producer.o address.ld

clean:
	rm -rf build sp-dma-rows.z64

-include build/*.d
