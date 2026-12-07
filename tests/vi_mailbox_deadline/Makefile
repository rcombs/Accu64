.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 VI Mailbox Deadline
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: vi-mailbox-deadline.z64
build/vi-mailbox-deadline.elf: build/guest.o build/producer.o

clean:
	rm -rf build vi-mailbox-deadline.z64

-include build/*.d
