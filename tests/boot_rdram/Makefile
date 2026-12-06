.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 Boot RDRAM"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0
N64_ROM_HEADER := $(abspath build/pre-runtime/boot/bin/ipl3_dev.z64)

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
BOOT_TOOLS := ../../tools

.PHONY: all clean
all: boot-rdram.z64

boot-rdram.z64: build/boot-rdram.elf $(N64_ROM_HEADER) $(BOOT_TOOLS)/rom_crc.py
	$(N64_SYM) $< $<.sym
	cp $< $<.stripped
	$(N64_STRIP) -s $<.stripped
	$(N64_TOOL) $(N64_TOOLFLAGS) --toc --output $@ --align 256 $<.stripped --align 8 $<.sym --align 8
	$(N64_ED64ROMCONFIG) $(N64_ED64ROMCONFIGFLAGS) $@
	python3 -B $(BOOT_TOOLS)/rom_crc.py $@

$(N64_ROM_HEADER): boot_capture.inc packet.h $(BOOT_TOOLS)/prepare_boot_probe.py Makefile
	@test -n "$(LIBDRAGON_CHECKOUT)" || { echo "Set LIBDRAGON_CHECKOUT to the pinned SDK source"; exit 1; }
	mkdir -p build
	rm -rf build/pre-runtime
	python3 -B $(BOOT_TOOLS)/prepare_boot_probe.py prepare-rdram "$(LIBDRAGON_CHECKOUT)" \
		build/pre-runtime --n64-inst "$(N64_INST)" --make "$(MAKE)" > build/boot-preparation.json

build/boot-rdram.elf: build/guest.o placements.ld
build/boot-rdram.elf: LDFLAGS += -Tplacements.ld

clean:
	rm -rf build boot-rdram.z64

.DELETE_ON_ERROR:
-include build/*.d
