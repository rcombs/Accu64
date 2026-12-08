.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 Zero VI Phase"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: dcache-zero-phase.z64

build/dcache-zero-phase.elf: build/guest.o build/work.o

dcache-zero-origin.z64: N64_ROM_TITLE := "Accu64 Zero Origin"
build/dcache-zero-origin.elf: build/origin.o build/work.o
build/origin.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DZERO_ORIGIN -o $@ $<

dcache-zero-victim.z64: N64_ROM_TITLE := "Accu64 Zero Victim"
build/dcache-zero-victim.elf: build/victim.o build/victim-work.o
build/victim.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DZERO_ORIGIN -DZERO_VICTIM -o $@ $<
build/victim-work.o: work.S
	mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DZERO_VICTIM -o $@ $<

dcache-zero-first-store.z64: N64_ROM_TITLE := "Accu64 First Store"
build/dcache-zero-first-store.elf: build/first-store.o build/first-store-work.o
build/first-store.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DZERO_FIRST_STORE -o $@ $<
build/first-store-work.o: work.S
	mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DZERO_FIRST_STORE -o $@ $<

dcache-zero-crossing.z64: N64_ROM_TITLE := "Accu64 Store Cross"
build/dcache-zero-crossing.elf: build/crossing.o build/crossing-work.o
build/crossing.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DZERO_CROSSING -o $@ $<
build/crossing-work.o: work.S
	mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DZERO_CROSSING -o $@ $<

clean:
	rm -rf build dcache-zero-phase.z64 dcache-zero-origin.z64 dcache-zero-victim.z64 dcache-zero-first-store.z64 dcache-zero-crossing.z64

-include build/*.d
