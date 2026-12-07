.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 RSP END Offers
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: rdp-rsp-offers.z64

build/rdp-rsp-offers.elf: build/guest.o build/producer.o

clean:
	rm -rf build rdp-rsp-offers.z64

-include build/*.d
