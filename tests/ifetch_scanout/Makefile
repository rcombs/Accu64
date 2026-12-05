.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Ifetch Scanout
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

include $(N64_INST)/include/n64.mk

N64_TOOLFLAGS += --size 2M
N64_LDFLAGS += -Taddress.ld

.PHONY: all clean
all: ifetch-scanout.z64

build/ifetch-scanout.elf: build/guest.o build/phase.o build/demand.o
build/phase.o: ../../src/ifetch_demand.inc
build/demand.o: ../../src/ifetch_demand_program.S ../../src/ifetch_demand.inc
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS) -c -o $@ $<
build/ifetch-scanout.elf: address.ld

clean:
	rm -rf build ifetch-scanout.z64

-include build/*.d
