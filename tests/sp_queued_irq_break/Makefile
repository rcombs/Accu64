.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 SP Queue IRQ"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: sp-queued-irq-break.z64 sp-queued-irq-deferred.z64

build/sp-queued-irq-break.elf: build/guest.o
build/sp-queued-irq-deferred.elf: build/guest-deferred.o

build/guest-deferred.o: guest.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DSP_QUEUE_DEFERRED -MMD -MP -c $< -o $@

clean:
	rm -rf build sp-queued-irq-break.z64 sp-queued-irq-deferred.z64

.DELETE_ON_ERROR:
-include build/*.d
