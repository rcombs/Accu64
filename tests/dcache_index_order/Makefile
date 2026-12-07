.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Dcache Index Order
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: dcache-index-order.z64

build/dcache-index-order.elf: build/guest.o build/work.o

clean:
	rm -rf build dcache-index-order.z64 dcache-index-order-rows.z64

-include build/*.d

dcache-index-order.z64: N64_LDFLAGS := -Taddress.ld $(N64_LDFLAGS)
build/dcache-index-order.elf: address.ld

dcache-index-order-rows.z64: N64_LDFLAGS := -Taddress.ld --defsym=index_second_bank=0x8007e000 $(N64_LDFLAGS)
build/dcache-index-order-rows.elf: build/rows_guest.o build/rows_work.o address.ld

build/rows_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_INDEX_ROWS -o $@ $<

build/rows_work.o: work.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_INDEX_ROWS -o $@ $<
