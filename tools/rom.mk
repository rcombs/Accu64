.DEFAULT_GOAL := all

BUILD_DIR := build
SOURCE_DIR := .
include $(N64_INST)/include/n64.mk
# GNU ld reads INSERT scripts before the script they augment.
N64_LDFLAGS := -Tbuild/test_overlays.ld -Tbuild/rdram_fixtures.ld $(N64_LDFLAGS)


N64_ROM_TITLE := "Accu64"
N64_ROM_CATEGORY := D
N64_ROM_SAVETYPE := eeprom4k
N64_ROM_REGIONFREE := true
N64_ROM_CONTROLLER1 := n64
override N64_ROM_HEADER := build/accu64-ipl3.z64
# Keep the fixed cartridge fixtures and overlay directory in place as the
# overlay bundle grows past the old 8 MiB payload.
rom_payload_bytes := 16777216
N64_TOOLFLAGS += --size $(rom_payload_bytes)B

# Keep half a MiB for the SDK stack, framebuffers and runtime allocations.
# Eight MiB is an explicit diagnostic override, never the normal build.
ACCU64_REQUIRED_RAM ?= 4
ifeq ($(ACCU64_REQUIRED_RAM),4)
ram_image_limit := 0x80380000
else ifeq ($(ACCU64_REQUIRED_RAM),8)
ram_image_limit := 0x80780000
else
$(error ACCU64_REQUIRED_RAM must be 4 or 8)
endif

ACCU64_SKIP_TESTS ?=
ACCU64_HUE_PURPLE ?= 1
ifneq ($(ACCU64_HUE_PURPLE),0)
ifneq ($(ACCU64_HUE_PURPLE),1)
$(error ACCU64_HUE_PURPLE must be 0 or 1)
endif
endif
shell_quote = '$(subst ','"'"',$(1))'

# RDK uses the object basename for RSP programs. Keep those names, linker
# placements and the C-then-assembly link order independent of directory.
source_dirs := src $(filter-out src/memtest64,$(patsubst %/,%,$(wildcard src/*/)))
sources := $(foreach dir,$(source_dirs),$(wildcard $(dir)/*.c $(dir)/*.S))
stems := $(basename $(notdir $(sources)))
ifneq ($(words $(stems)),$(words $(sort $(stems))))
$(error Duplicate ROM object basename: $(sort $(foreach stem,$(stems),$(if $(word 2,$(filter $(stem),$(stems))),$(stem)))))
endif
vpath %.c $(source_dirs)
vpath %.S $(source_dirs)
c_objects := $(patsubst %.c,build/%.o,$(sort $(notdir $(filter %.c,$(sources)))))
objects := $(c_objects) $(patsubst %.S,build/%.o,$(sort $(notdir $(filter %.S,$(sources)))))
$(c_objects): CFLAGS += -iquote src
$(objects): ASFLAGS += -iquote src
$(objects): RSPASFLAGS += -iquote src

build/fixture_sp_cpu_issuer.o build/icache_redirect_collision_program.o: src/sp/sp_cpu_issuer_body.inc

overlay_names := $(shell awk '!/^[[:space:]]*#/ && NF { print $$1 }' linker/test_overlays.def)
overlay_files := $(addprefix build/,$(addsuffix .overlay,$(overlay_names)))
# n64tool offsets are relative to the end of the 4 KiB cartridge header.
# Fix the shared PI DragonFS at 0x6c4d0 so its payload begins at 0x6c6d0
# and the first aligned cartridge page remains 0x6c800 as in PCS1.
pi_serial_dfs_offset := 439504
# Page-aligned copied caller and cartridge bodies, after the PI DFS and symbols.
cart_load_rom_offset := 524288
# Keep the memtest image and optional skip table in the gap before the
# cartridge write probe, leaving the rest of the payload for test overlays.
memtest64_rom_offset := 655360
batch_config_rom_offset := 786432
cart_write_probe_offset := 1048320
overlay_rom_offset := 1048576
memtest64_objects := build/memtest64/entry.o build/memtest64/soak.o build/memtest64/screen.o
rom_batch_config := $(if $(strip $(ACCU64_SKIP_TESTS)),build/batch_config.bin)
boot_refresh_origin := $(or $(filter 1 2 3 4,$(ACCU64_BOOT_REFRESH_ORIGIN)),0)
boot_refresh_flags := $(if $(filter 1 2 3 4,$(boot_refresh_origin)),-DACCU64_BOOT_REFRESH_ORIGIN -DACCU_ROM_PAYLOAD_BYTES=$(rom_payload_bytes))
boot_refresh_flags += $(if $(filter 2,$(boot_refresh_origin)),-DACCU64_BOOT_CACHE_DRAIN,-DACCU64_BOOT_LEGACY_BUDGET_PROFILES)
boot_refresh_flags += $(if $(filter 3,$(boot_refresh_origin)),-DACCU64_BOOT_EPOCH)
boot_refresh_flags += $(if $(filter 4,$(boot_refresh_origin)),-DACCU64_BOOT_IMEM)

# Keep the stock source and symbol table byte-identical. Stage the two
# existing #1355 application files only in the Mode 2 diagnostic.
build/boot_count.o build/boot_probe.o: build/boot-refresh-origin
ifeq ($(boot_refresh_origin),2)
boot_cart_app := build/boot-cart-word-app
$(boot_cart_app)/boot_count.c $(boot_cart_app)/boot_probe.c &: src/boot/boot_count.c src/boot/boot_probe.c patches/boot-cart-word-app.patch
	@mkdir -p $(boot_cart_app)
	cp src/boot/boot_count.c src/boot/boot_probe.c $(boot_cart_app)/
	patch -f -F 0 -p3 -d $(boot_cart_app) < patches/boot-cart-word-app.patch

build/boot_count.o build/boot_probe.o: build/%.o: $(boot_cart_app)/%.c
	$(N64_CC) $(CPPFLAGS) $(CFLAGS) -DACCU64_BOOT_CACHE_DRAIN -iquote src/boot -c -o $@ $(boot_cart_app)/$*.c
build/boot_count.o: src/boot/boot_first_handoff.inc
build/si_boot_phase.o: CFLAGS += -DACCU64_BOOT_CACHE_DRAIN
endif
build/si_boot_phase.o: build/boot-refresh-origin

ifeq ($(N64_ROM_ELFCOMPRESS),0)
# The uncompressed ELF would overlap the fixed PI fixture at the front.
# n64tool needs a first file before an explicit offset.
rom_first_file = build/boot-padding.bin
rom_late_elf = --align 256 $<.stripped
rom_extra_input := build/boot-padding.bin
else
rom_first_file = --align 256 $<.stripped
endif

.PHONY: all force-batch-config force-boot-refresh-origin force-build-id force-rdk-revision force-test-registry
all: accu64.z64

accu64.z64: LDFLAGS += -e accu64_boot_entry
# Package with the SDK tools, then fill the legacy CIC-6102 header CRCs.
# The SDK's default ROM recipe leaves these unused by RDK IPL3.
accu64.z64: build/accu64.elf build/test_overlays.bin build/pi_serial.dfs build/pi_cart_probe.bin build/cart_load_odd.bin build/memtest64.bin tools/scope_mailbox.py tools/rom_crc.py tools/check_refill_spacing_layout.py tools/check_rsp_branch_layout.py tools/rom.mk $(N64_ROM_HEADER) build/elf_compression $(rom_extra_input) $(rom_batch_config)
	python3 tools/check_refill_spacing_layout.py $(N64_OBJDUMP) $<
	python3 tools/check_rsp_branch_layout.py $(N64_OBJDUMP) $<
	$(N64_OBJCOPY) $(foreach name,$(overlay_names),--remove-section=.accu64_overlay_$(name)) $< $<.resident
	$(N64_SYM) $<.resident $<.sym
	$(N64_STRIP) -s -o $<.stripped $<.resident
	$(N64_ELFCOMPRESS) -o $(dir $<) -c $(N64_ROM_ELFCOMPRESS) $<.stripped
	$(N64_TOOL) $(N64_TOOLFLAGS) --toc --output $@ $(rom_first_file) \
	    --offset $(pi_serial_dfs_offset) build/pi_serial.dfs --align 8 $<.sym \
	    --offset $(cart_load_rom_offset) build/cart_load_odd.bin \
	    --offset $(memtest64_rom_offset) build/memtest64.bin \
	    $(if $(rom_batch_config),--offset $(batch_config_rom_offset) $(rom_batch_config)) \
	    --offset $(cart_write_probe_offset) build/pi_cart_probe.bin \
	    --offset $(overlay_rom_offset) build/test_overlays.bin \
	    $(rom_late_elf)
	$(N64_ED64ROMCONFIG) $(N64_ED64ROMCONFIGFLAGS) $@
	python3 -B tools/scope_mailbox.py reserve $@
	python3 tools/rom_crc.py $@

build/boot-padding.bin:
	@mkdir -p $(@D)
	python3 -c 'import sys; sys.stdout.buffer.write(bytes(16))' > $@

build/cart_load_odd.bin: build/cart_load_odd_program.o tools/rom.mk
	$(N64_OBJCOPY) -O binary -j .rodata.cart_load_odd_image $< $@

# Test 1292 and its adjacent guard use a dedicated zero-filled slot.
build/pi_cart_probe.bin: Makefile
	@mkdir -p $(@D)
	python3 -c 'import sys; sys.stdout.buffer.write(bytes(8))' > $@

build/pi_serial.dfs: N64_MKDFS_ROOT := build/pi_serial_assets
build/pi_serial.dfs: build/pi_serial_assets/0pad build/pi_serial_assets/payload.bin

# Keep the 444-byte 0pad entry so payload.bin remains at the qualified
# 0x200 offset within the DragonFS image.
# Keep the first aligned 32 bytes zero for #2004. Two 128-byte
# aligned slots later in 0pad supply the versioned qword scope.
build/pi_serial_assets/0pad: tools/rom.mk
	@mkdir -p $(@D)
	python3 -c 'import struct, sys; data = bytearray(444); struct.pack_into(">II", data, 132, 0xf7000000, 0x07c107c1); struct.pack_into(">II", data, 260, 0xf7000000, 0x003f003f); sys.stdout.buffer.write(data)' > $@

build/pi_serial_assets/payload.bin: Makefile
	@mkdir -p $(@D)
	python3 -c 'import struct, sys; sys.stdout.buffer.write(struct.pack(">8192H", *((i * 0x9e37 ^ i >> 3 ^ 0x4567) & 0xffff for i in range(8192))))' > $@

.DELETE_ON_ERROR:

build/accu64.elf: $(objects) build/overlay_catalog.o build/test_registry.o build/test_overlays.ld build/rdram_fixtures.ld build/ram_budget.ld
build/accu64.elf: LDFLAGS += -Tbuild/ram_budget.ld --wrap sbrk

build/test_registry.o: build/test_registry.S
	$(N64_CC) -c $(ASFLAGS) -o $@ $<

# Recheck table membership even when a subsystem source file was removed.
registry_objects := $(filter-out build/main.o,$(c_objects))
build/test_registry.S build/test_count.inc build/test_manifest.json build/batch_config.bin build/batch_config.inc tools/data/test_policy.json &: tools/build_test_registry.py tools/link_overlays.py tools/test_metadata.py linker/test_overlays.def $(registry_objects) force-test-registry
	python3 tools/build_test_registry.py --overlay-groups linker/test_overlays.def --header build/test_count.inc --manifest build/test_manifest.json --host-policy tools/data/test_policy.json --batch-config build/batch_config --skip-tests=$(call shell_quote,$(ACCU64_SKIP_TESTS)) build/test_registry.S $(registry_objects)

ipl3_source := build/ipl3-source
ipl3_boot := $(ipl3_source)/boot
ipl3_image := $(ipl3_boot)/bin/ipl3_dev.z64
# The upstream prebuilt dev image can use a different boot layout. Pin the
# signed development trampoline required by the instrumented IPL3.
ipl3_trampoline_sha256 := a439577f56be98d164a21a533307b932c9ecdf6ed470b13e72658010bbd92252

# Track gitlink changes even if the patch and other build inputs are unchanged.
build/rdk-revision: force-rdk-revision
	@mkdir -p $(@D)
	@revision=$$(git ls-files --stage -- rdk | awk '$$1 == 160000 && $$3 == 0 { print $$2 }'); \
	    if [ -z "$$revision" ] || [ ! -e rdk/.git ] || \
	       [ "$$(git -C rdk rev-parse HEAD)" != "$$revision" ]; then \
	        echo "Check out the pinned RDK revision with git submodule update --init --checkout rdk" >&2; \
	        exit 1; \
	    fi; \
	    printf '%s\n' "$$revision" > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/boot-refresh-origin: force-boot-refresh-origin
	@mkdir -p $(@D)
	@printf '%s\n' "$(boot_refresh_origin)" > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/boot_count.o build/boot_probe.o: CFLAGS += -DACCU64_BOOT_IMEM_ENABLED=$(if $(filter 4,$(boot_refresh_origin)),1,0)

ipl3_imem_sources := src/boot/boot_imem_throughput.h src/boot/boot_imem_throughput_program.S src/boot/boot_imem_throughput_common.inc src/boot/boot_imem_throughput_ipl3.inc
ipl3_imem_sources += src/boot/boot_sp_data_turns.h src/boot/boot_sp_data_turns_bank.inc src/boot/boot_sp_data_turns_publish.inc src/boot/boot_sp_data_turns_program.S
ipl3_imem_sources += src/boot/boot_sp_absent_read.h src/boot/boot_sp_absent_read_bank.inc src/boot/boot_sp_absent_read_program.S
ipl3_imem_sources += src/boot/boot_horizontal_epoch.h src/boot/boot_horizontal_epoch_ipl3.inc src/boot/boot_horizontal_epoch_program.inc
ipl3_imem_sources += src/icache/spa_register_body.inc src/icache/ifetch_sp_copy_layout.h src/cpu/count_phase_gate.inc
ipl3_imem_sources += src/boot/boot_compare_horizontal_ipl3.inc src/boot/boot_compare_horizontal_program.inc
ipl3_imem_sources += src/boot/boot_thermal.h src/boot/boot_thermal_ipl3.inc
ipl3_imem_sources += src/boot/boot_preenable_train_program.inc
build/accu64-ipl3.z64: patches/rdk-ipl3.patch src/boot_ipl3.h src/scope_mailbox.h src/boot/boot_refresh_reset.inc src/boot/boot_refresh_bank.inc src/boot/boot_debug_transport.inc src/boot/boot_continuous_epoch.inc src/boot/boot_refresh_divider_reset.inc src/boot/boot_refresh_divider_bank.inc src/boot/boot_refresh_divider_program.inc src/boot/boot_auto_mode_ipl3.inc src/boot/boot_auto_boundary_program.inc src/boot/boot_application_budget_bank.inc src/boot/boot_application_budget_io.inc src/boot/boot_application_budget_finish.inc src/boot/boot_cart_word.h src/boot/boot_cart_word_ipl3.inc src/rdram/sru_refresh_poll.inc src/rdram/ri_horizontal_marker.inc tests/boot_rdram/boot_capture.inc tests/boot_rdram/packet.h tests/boot_rdram/tlb_capture.inc tests/boot_rdram/tlb_packet.h $(ipl3_imem_sources) src/cpu/count_phase.h tools/rom.mk build/rdk-revision build/toolchain-config build/boot-refresh-origin
	rm -rf $(ipl3_source)
	mkdir -p $(ipl3_source)
	git -C rdk archive --output="$(abspath $(ipl3_source)/boot.tar)" "$$(cat build/rdk-revision)" boot
	tar -xf $(ipl3_source)/boot.tar -C $(ipl3_source)
	rm $(ipl3_source)/boot.tar
	patch -f -F 0 -p1 -d $(ipl3_source) < $<
	cp tests/boot_rdram/boot_capture.inc $(ipl3_boot)/
	cp tests/boot_rdram/packet.h $(ipl3_boot)/boot_rdram_packet.h
	cp tests/boot_rdram/tlb_capture.inc $(ipl3_boot)/
	cp tests/boot_rdram/tlb_packet.h $(ipl3_boot)/boot_tlb_packet.h
	cp src/boot_ipl3.h $(ipl3_boot)/accu64_boot_ipl3.h
	cp src/scope_mailbox.h src/boot/boot_refresh_reset.inc src/boot/boot_refresh_bank.inc src/boot/boot_debug_transport.inc src/boot/boot_continuous_epoch.inc $(ipl3_boot)/
	cp src/boot/boot_refresh_divider_reset.inc src/boot/boot_refresh_divider_bank.inc src/rdram/sru_refresh_poll.inc src/rdram/ri_horizontal_marker.inc $(ipl3_boot)/
	cp src/boot/boot_auto_mode_ipl3.inc src/boot/boot_auto_boundary_program.inc $(ipl3_boot)/
	cp src/boot/boot_application_budget_bank.inc src/boot/boot_application_budget_io.inc src/boot/boot_application_budget_finish.inc $(ipl3_boot)/
	cp src/boot/boot_cart_word.h src/boot/boot_cart_word_ipl3.inc $(ipl3_boot)/
	cp $(ipl3_imem_sources) $(ipl3_boot)/
	mkdir -p $(ipl3_boot)/boot
	cp src/boot/boot_horizontal_epoch.h $(ipl3_boot)/boot/
	cp src/cpu/count_phase.h $(ipl3_boot)/boot_count_phase.h
	cp src/boot/boot_refresh_divider_program.inc $(ipl3_boot)/boot_refresh_divider.S
	rm $(ipl3_image)
	$(MAKE) -C $(ipl3_boot) N64_INST="$(abspath $(N64_INST))" PROD=0 COMPAT=0 \
	    ACCU64_BOOT_CFLAGS="$(strip $(boot_refresh_flags))"
	@python3 -c 'import hashlib, pathlib, sys; sys.exit(hashlib.sha256(pathlib.Path(sys.argv[1]).read_bytes()[64:4096]).hexdigest() != sys.argv[2])' $(ipl3_image) $(ipl3_trampoline_sha256) \
	    || { echo "IPL3 does not contain the pinned signed RDK development trampoline" >&2; exit 1; }
	cp $(ipl3_image) $@

build/rdram_fixtures.ld: linker/rdram_fixtures.ld.S linker/probe_workspaces.def src/rdram_fixtures.h src/icache/icache_index_timing_layout.h src/test_overlay.h tests/dcache_zero_phase/layout.h build/toolchain-config
	@mkdir -p $(@D)
	$(N64_CC) -E -P -x assembler-with-cpp -Ibuild -Isrc -o $@ $<

build/test_overlays.ld build/overlay_catalog.c &: $(objects) linker/test_overlays.def tools/link_overlays.py tools/test_metadata.py src/test_overlay.h tools/rom.mk
	python3 tools/link_overlays.py linker/test_overlays.def build/test_overlays.ld.S build/overlay_catalog.c $(objects)
	$(N64_CC) -E -P -x assembler-with-cpp -Isrc -o build/test_overlays.ld build/test_overlays.ld.S

build/overlay_catalog.o: build/overlay_catalog.c
	$(N64_CC) $(CFLAGS) -Os -Isrc -c $< -o $@

build/%.overlay: build/accu64.elf
	$(N64_OBJCOPY) --set-section-flags .accu64_overlay_$*=alloc,load,readonly,code,contents \
	    -O binary -j .accu64_overlay_$* $< $@

build/test_overlays.bin: $(overlay_files) tools/pack_overlays.py Makefile
	python3 tools/pack_overlays.py $@ $(overlay_files)

# Both images contain the same freestanding code at different RDRAM
# addresses. Neither image is linked into the resident Accu64 executable.
build/memtest64/%.o: src/memtest64/%.c tools/rom.mk
	@mkdir -p $(@D)
	$(N64_CC) $(CFLAGS) -Os -ffreestanding -fno-pic -mno-abicalls -mno-memcpy -G0 \
	    -DMEMTEST64_ROM_OFFSET=$(memtest64_rom_offset) -c $< -o $@

build/memtest64/entry.o: src/memtest64/entry.S src/memtest64.h tools/rom.mk
	@mkdir -p $(@D)
	$(N64_CC) $(ASFLAGS) -c $< -o $@

build/memtest64/layout.ld: linker/memtest64.ld.S src/memtest64.h build/toolchain-config
	@mkdir -p $(@D)
	$(N64_CC) -E -P -x assembler-with-cpp -Isrc -o $@ $<

build/memtest64/high.elf: memtest64_link_option := --defsym memtest64_high=1
build/memtest64/low.elf build/memtest64/high.elf: $(memtest64_objects) build/memtest64/layout.ld
	$(N64_LD) $(memtest64_link_option) -T build/memtest64/layout.ld -o $@ $(memtest64_objects)

build/memtest64/%.bin: build/memtest64/%.elf
	$(N64_OBJCOPY) -O binary -j .memtest64 $< $@

build/memtest64.bin: build/memtest64/low.bin build/memtest64/high.bin
	cat $^ > $@

build/ram_budget.ld: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' 'ASSERT(__bss_end <= $(ram_image_limit), "Accu64 image exceeds RAM budget: reserve 512 KiB for stack and runtime")' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/cop1_pack_program.o build/cop1_edge_program.o: src/cop1/cop1_pack_words.inc
build/sp_dma_response_program.o build/sp_bank_eligibility_program.o: src/sp/sp_dma_response_address_image.inc

build/main.o: build/batch_config.inc build/build_id.inc build/test_count.inc tools/rom.mk
build/optical_grid.o: build/hue_config
build/optical_grid.o: CFLAGS += -DACCU64_HUE_PURPLE=$(ACCU64_HUE_PURPLE)
# Rebuild ROM objects when the toolchain or shared compiler flags change.
$(objects) $(memtest64_objects) build/test_registry.o build/overlay_catalog.o: tools/rom.mk build/toolchain-config
$(c_objects): CFLAGS += -Os
build/main.o: CFLAGS += -Ibuild
build/main.o build/test_overlay.o: CFLAGS += -DACCU_OVERLAY_GROUPS=$(words $(overlay_names))
build/main.o build/test_overlay.o: linker/test_overlays.def
build/test_overlay.o: CFLAGS += -DACCU_OVERLAY_ROM_OFFSET=$(overlay_rom_offset) -DACCU_ROM_PAYLOAD_BYTES=$(rom_payload_bytes)
build/main.o: CFLAGS += -DACCU_ROM_PAYLOAD_BYTES=$(rom_payload_bytes) -DMEMTEST64_ROM_OFFSET=$(memtest64_rom_offset)
build/boot_entry.o: ASFLAGS += -DACCU_ROM_PAYLOAD_BYTES=$(rom_payload_bytes)
build/main.o: CFLAGS += -DACCU_BATCH_CONFIG_ROM_OFFSET=$(batch_config_rom_offset)

build/vi_compare_sample.o: CFLAGS += -DACCU_CLO_ROM_OFFSET=$(cart_load_rom_offset)
build/pi.o: CFLAGS += -DACCU_CART_WRITE_ROM_OFFSET=$(cart_write_probe_offset)
build/rsp.o build/vi_paced_rdp.o build/wire_device_overlap.o build/wrapping_dma_bandwidth.o build/si.o: CFLAGS += -fno-inline-functions-called-once
build/main.o build/report.o build/datamatrix.o build/boot.o: CFLAGS += -falign-functions=4
# Keep startup and dispatch below the fixed test overlay window.
build/main.o: private CFLAGS += -Oz -fno-inline-functions-called-once
build/vr4300_reuse.o: CFLAGS += -fno-inline-functions-called-once
# Keep small live samples in scalar code on these timing paths.
build/ai_fifo_phase.o build/cache_probe_sustain.o build/rdp_startup.o build/rdp_empty_startup.o: CFLAGS += -mno-memcpy

build/build_id.inc: tools/build_id.py force-build-id
	python3 tools/build_id.py . $@

# The cold-scope record follows the payload size in both loaders and the ROM.
build/accu64-ipl3.z64 build/boot_entry.o build/main.o build/test_overlay.o: build/elf_compression
build/elf_compression: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' $(call shell_quote,$(N64_ROM_ELFCOMPRESS)) > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/hue_config: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' '$(ACCU64_HUE_PURPLE)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

-include $(objects:.o=.d) $(memtest64_objects:.o=.d) build/overlay_catalog.d
