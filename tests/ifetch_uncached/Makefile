.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Uncached Fetch
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
N64_LDFLAGS += -Taddress.ld

.PHONY: all clean
all: ifetch-uncached.z64

build/ifetch-uncached.elf: build/guest.o build/timing.o address.ld

ifetch-uncached-row13.z64: N64_ROM_TITLE := "Accu64 Opcode Row 13"
build/ifetch-uncached-row13.elf: build/row13.o build/row13_timing.o address.ld

ifetch-uncached-row48.z64: N64_ROM_TITLE := "Accu64 Opcode Row 48"
build/ifetch-uncached-row48.elf: build/row48.o build/row48_timing.o address.ld
build/row48.o: row13.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (row 48)"
	$(CC) $(CFLAGS) -DIFETCH_ROW48 -c -o $@ $<
build/row48_timing.o: row13_timing.S
	@mkdir -p $(@D)
	@echo "    [AS] $< (row 48)"
	$(CC) $(ASFLAGS) -DIFETCH_ROW48 -c -o $@ $<

clean:
	rm -rf build ifetch-uncached.z64 ifetch-uncached-row13.z64 ifetch-uncached-row48.z64

-include build/*.d
