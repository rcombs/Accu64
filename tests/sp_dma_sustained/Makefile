.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Sustained DMA
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: sp-dma-sustained.z64

build/sp-dma-sustained.elf: build/guest.o
build/sp-dma-crossing.elf: build/crossing.o
build/crossing.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DDMA_CROSSING -o $@ $<

sp-dma-cache-refill.z64: N64_ROM_TITLE := "Accu64 DMA Refill"
build/sp-dma-cache-refill.elf: build/refill.o
build/refill.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DDMA_REFILL -o $@ $<

sp-dma-cache-victim.z64: N64_ROM_TITLE := "Accu64 DMA Victim"
build/sp-dma-cache-victim.elf: build/victim.o
build/victim.o: guest.c
	mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DDMA_VICTIM -o $@ $<

clean:
	rm -rf build sp-dma-sustained.z64 sp-dma-crossing.z64 sp-dma-cache-refill.z64 sp-dma-cache-victim.z64

-include build/*.d
