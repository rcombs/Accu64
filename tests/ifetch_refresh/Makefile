.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Ifetch Refresh
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
N64_LDFLAGS += -Taddress.ld

.PHONY: all clean
all: ifetch-refresh.z64

build/ifetch-refresh.elf: build/guest.o build/phase.o build/demand.o address.ld
build/phase.o: ../../src/ifetch_demand.inc
build/demand.o: ../../src/ifetch_demand_program.S ../../src/ifetch_demand.inc
	@mkdir -p $(@D)
	$(CC) $(ASFLAGS) -c -o $@ $<

clean:
	rm -rf build ifetch-refresh.z64

-include build/*.d
