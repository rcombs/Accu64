.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 SP CPU Timing
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: sp-cpu-timing.z64

build/sp-cpu-timing.elf: build/guest.o build/bodies.o
build/sp-cpu-issuer.elf: build/issuer.o build/issuer_bodies.o
build/sp-rdram-absent.elf: build/absent.o build/absent_bodies.o build/issuer_bodies.o

build/sp-rdram-absent-spacing.elf: build/absent_spacing.o build/absent_spacing_bodies.o build/issuer_bodies.o

build/absent_spacing.o: absent.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DABSENT_SPACING -o $@ $<

clean:
	rm -rf build sp-cpu-timing.z64 sp-cpu-issuer.z64 sp-rdram-absent.z64 sp-rdram-absent-spacing.z64

-include build/*.d
