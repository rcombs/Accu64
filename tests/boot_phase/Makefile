.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 Boot Phase"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: boot-phase.z64

boot-phase.z64: LDFLAGS += -e boot_phase_entry
build/boot-phase.elf: build/entry.o build/guest.o

boot-retrace-si.z64: N64_ROM_TITLE := "Boot Retrace SI"
boot-retrace-si.z64: LDFLAGS += -e boot_phase_entry
build/boot-retrace-si.elf: build/entry.o build/retrace.o

clean:
	rm -rf build boot-phase.z64 boot-retrace-si.z64

.DELETE_ON_ERROR:
-include build/*.d
