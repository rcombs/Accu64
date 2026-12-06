.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 RDP VI Fetch
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: rdp-vi-fetch.z64

build/rdp-vi-fetch.elf: build/guest.o

rdp-vi-visits.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-visits.elf: build/visit_guest.o placements.ld

build/visit_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (cursor visits)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_VISITS -o $@ $<

rdp-vi-retained.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-retained.elf: build/retained_guest.o placements.ld

build/retained_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (retained work)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_RETAINED -o $@ $<

rdp-vi-retained-aa.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-retained-aa.elf: build/retained_aa_guest.o placements.ld

build/retained_aa_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (retained work, AA0 and AA1)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_RETAINED -DACCU64_RDP_RETAINED_AA -o $@ $<

clean:
	rm -rf build rdp-vi-fetch.z64 rdp-vi-visits.z64 rdp-vi-retained.z64 rdp-vi-retained-aa.z64

-include build/*.d
