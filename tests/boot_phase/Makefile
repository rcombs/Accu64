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

PYTHON ?= python3
boot-count.z64: N64_ROM_TITLE := "Boot Count NTSC"
boot-count.z64: LDFLAGS += -e boot_count_entry
boot-count.z64: build/boot-count.dfs
build/boot-count.elf: build/count_entry.o build/count.o

build/count-assets/count.bin: ../../tools/check_boot_count.py
	@mkdir -p $(@D)
	$(PYTHON) -B $< payload $@

build/boot-count.dfs: N64_MKDFS_ROOT := build/count-assets
build/boot-count.dfs: build/count-assets/count.bin

clean:
	rm -rf build boot-phase.z64 boot-retrace-si.z64 boot-count.z64

.DELETE_ON_ERROR:
-include build/*.d
