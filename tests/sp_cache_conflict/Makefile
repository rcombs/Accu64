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

sp-cache-refill-aperture.z64: N64_ROM_TITLE := "Accu64 SP Aperture"
sp-cache-refill-aperture.z64: N64_LDFLAGS := -Trefill_arena.ld $(N64_LDFLAGS)
build/sp-cache-refill-aperture.elf: build/refill_aperture.o build/refill_aperture_probe.o refill_arena.ld

build/refill_aperture.o: refill.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_REFILL_APERTURE -MMD -MP -o $@ $<

build/refill_aperture_probe.o: refill_probe.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_REFILL_APERTURE -MMD -MP -o $@ $<

sp-cache-refill-victims.z64: N64_ROM_TITLE := "Accu64 SP Victims"
sp-cache-refill-victims.z64: N64_LDFLAGS := -Trefill_arena.ld $(N64_LDFLAGS)
build/sp-cache-refill-victims.elf: build/refill_victims.o build/refill_victims_probe.o refill_arena.ld

build/refill_victims.o: refill.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_REFILL_VICTIMS -MMD -MP -o $@ $<

build/refill_victims_probe.o: refill_probe.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_REFILL_VICTIMS -MMD -MP -o $@ $<

clean:
	rm -rf build sp-cache-conflict.z64 sp-cache-refill.z64 sp-cache-refill-aperture.z64 sp-cache-refill-victims.z64

-include build/*.d
