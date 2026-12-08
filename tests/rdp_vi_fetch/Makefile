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

rdp-vi-retained-aa-cursor.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-retained-aa-cursor.elf: build/retained_aa_cursor_guest.o placements.ld

build/retained_aa_cursor_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (retained work, AA0/AA1 cursor landmarks)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_RETAINED -DACCU64_RDP_RETAINED_AA -DACCU64_RDP_AA_CURSOR -o $@ $<

rdp-vi-upload-cuts.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-upload-cuts.elf: build/upload_cut_guest.o placements.ld

build/upload_cut_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (repeated texture upload cuts)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_RETAINED -DACCU64_RDP_UPLOAD_CUTS -o $@ $<

rdp-vi-upload-visibility.z64: N64_LDFLAGS := -Tplacements.ld -Tupload-visibility.ld $(N64_LDFLAGS)
build/rdp-vi-upload-visibility.elf: build/upload_visibility_guest.o placements.ld upload-visibility.ld

build/upload_visibility_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (upload cut depth visibility)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_RETAINED -DACCU64_RDP_UPLOAD_CUTS -DACCU64_RDP_UPLOAD_VISIBILITY -o $@ $<

rdp-vi-post-sp.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-post-sp.elf: build/post_sp_guest.o build/post_sp_rsp.o placements.ld

build/post_sp_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (post-SP backlog)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_POST_SP -o $@ $<

rdp-vi-post-sp-depth.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-post-sp-depth.elf: build/post_sp_depth_guest.o build/post_sp_rsp.o placements.ld

build/post_sp_depth_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (post-SP depth clear)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_POST_SP -DACCU64_RDP_POST_SP_DEPTH -o $@ $<

rdp-vi-pre-yield.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/rdp-vi-pre-yield.elf: build/pre_yield_guest.o build/pre_yield_rsp.o placements.ld

build/pre_yield_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (pre-yield backlog)"
	$(CC) -c $(CFLAGS) -DACCU64_RDP_POST_SP -DACCU64_RDP_PRE_YIELD -o $@ $<

clean:
	rm -rf build rdp-vi-fetch.z64 rdp-vi-visits.z64 rdp-vi-retained.z64 rdp-vi-retained-aa.z64 rdp-vi-retained-aa-cursor.z64 rdp-vi-upload-cuts.z64 rdp-vi-upload-visibility.z64 rdp-vi-post-sp.z64 rdp-vi-post-sp-depth.z64 rdp-vi-pre-yield.z64

-include build/*.d
