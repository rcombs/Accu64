.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 CPU SP Queue
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: sp-cpu-queue.z64

build/sp-cpu-queue.elf: build/guest.o build/producer.o
build/sp-incoming-full.elf: build/full_guest.o build/full_producer.o

build/full_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_INCOMING_FULL -o $@ $<

build/full_producer.o: producer.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_INCOMING_FULL -o $@ $<

clean:
	rm -rf build sp-cpu-queue.z64 sp-incoming-full.z64

-include build/*.d
