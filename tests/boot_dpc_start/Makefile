.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := "Accu64 DPC START"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

ROMS := dpc-start.z64 dpc-start-alias.z64 dpc-start-sham.z64
N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: $(ROMS)

$(ROMS): LDFLAGS += -e dpc_start_entry
build/dpc-start.elf: build/guest.o build/entry-start.o
build/dpc-start-alias.elf: build/guest.o build/entry-alias.o
build/dpc-start-sham.elf: build/guest.o build/entry-sham.o

build/entry-start.o: DPC_OPCODE = 0x40814000
build/entry-alias.o: DPC_OPCODE = 0x44814000
build/entry-sham.o: DPC_OPCODE = 0

build/entry-%.o: entry.S packet.h Makefile
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -DDPC_OPCODE=$(DPC_OPCODE) -c -o $@ $<

clean:
	rm -rf build $(ROMS)

.DELETE_ON_ERROR:
-include build/*.d
