.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Second Yield
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
rdp-second-yield.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
rdp-second-yield-origin.z64: N64_LDFLAGS := -Torigin-arena.ld -Tplacements.ld $(N64_LDFLAGS)
rdp-second-yield-origin.z64: N64_ROM_TITLE := "Accu64 RDP VI Origin"
rdp-second-yield-textured.z64: N64_LDFLAGS := -Ttextured-arena.ld -Tplacements.ld $(N64_LDFLAGS)
rdp-second-yield-textured.z64: N64_ROM_TITLE := "Accu64 0F Placement"

.PHONY: all clean
all: rdp-second-yield.z64

build/rdp-second-yield.elf: build/guest.o build/producer.o placements.ld

build/rdp-second-yield-origin.elf: build/origin_guest.o build/producer.o placements.ld origin-arena.ld

build/origin_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_VI_ORIGIN -MMD -MP -o $@ $<

build/rdp-second-yield-textured.elf: build/textured_guest.o build/producer.o placements.ld textured-arena.ld

build/textured_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_VI_ORIGIN -DACCU64_TEXTURED_PLACEMENT -MMD -MP -o $@ $<

clean:
	rm -rf build rdp-second-yield.z64 rdp-second-yield-origin.z64 rdp-second-yield-textured.z64

-include build/*.d
