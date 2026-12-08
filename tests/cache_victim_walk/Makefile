.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Dcache Victim Walk
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: cache-victim-admission.z64

cache-victim-admission.z64: N64_ROM_TITLE := "Accu64 Victim Admit"
cache-victim-admission.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/cache-victim-admission.elf: build/admission.o build/admission_work.o placements.ld

cache-victim-history.z64: N64_ROM_TITLE := "Accu64 Victim History"
cache-victim-history.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/cache-victim-history.elf: build/history_guest.o build/history_work.o placements.ld

build/history_guest.o: admission.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_ADMISSION_HISTORY -MMD -MP -o $@ $<

build/history_work.o: admission_work.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_ADMISSION_HISTORY -MMD -MP -o $@ $<

clean:
	rm -rf build cache-victim-admission.z64 cache-victim-history.z64

-include build/*.d
