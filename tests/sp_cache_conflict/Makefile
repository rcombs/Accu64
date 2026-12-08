.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 SP Cache"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: sp-cache-conflict.z64
build/sp-cache-conflict.elf: build/guest.o build/probe.o

sp-cache-refill.z64: N64_ROM_TITLE := "Accu64 SP Refill"
build/sp-cache-refill.elf: build/refill.o build/refill_probe.o

clean:
	rm -rf build sp-cache-conflict.z64 sp-cache-refill.z64

-include build/*.d
