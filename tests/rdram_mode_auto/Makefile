.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "RDRAM Auto MODE"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0
N64_ROM_HEADER := $(abspath build/loader/boot/bin/ipl3_dev.z64)

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
BOOT_TOOLS := ../../tools

.PHONY: all clean
all: rdram-mode-auto.z64

rdram-mode-auto.z64: build/rdram-mode-auto.elf $(N64_ROM_HEADER)
build/rdram-mode-auto.elf: build/guest.o build/observe.o

rdram-mode-auto-settle.z64: build/rdram-mode-auto-settle.elf $(N64_ROM_HEADER)
build/rdram-mode-auto-settle.elf: build/settle_guest.o build/settle_observe.o

build/settle_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_AUTO_SETTLE -o $@ $<

build/settle_observe.o: observe.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_AUTO_SETTLE -o $@ $<

rdram-mode-auto-access.z64: build/rdram-mode-auto-access.elf $(N64_ROM_HEADER)
build/rdram-mode-auto-access.elf: build/access_guest.o build/access_observe.o

build/access_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_AUTO_SETTLE -DACCU64_AUTO_ACCESS -o $@ $<

build/access_observe.o: observe.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_AUTO_SETTLE -DACCU64_AUTO_ACCESS -o $@ $<

$(N64_ROM_HEADER): $(BOOT_TOOLS)/prepare_boot_probe.py Makefile
	@test -n "$(LIBDRAGON_CHECKOUT)" || { echo "Set LIBDRAGON_CHECKOUT to the pinned SDK source"; exit 1; }
	mkdir -p build
	rm -rf build/loader
	python3 -B $(BOOT_TOOLS)/prepare_boot_probe.py prepare-mode-current "$(LIBDRAGON_CHECKOUT)" \
		build/loader --n64-inst "$(N64_INST)" --make "$(MAKE)" > build/boot-preparation.json

clean:
	rm -rf build rdram-mode-auto.z64 rdram-mode-auto-settle.z64 rdram-mode-auto-access.z64

.DELETE_ON_ERROR:
-include build/*.d
