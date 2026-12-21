.DEFAULT_GOAL := all

BUILD_DIR := build
SOURCE_DIR := src
N64_INST ?= /opt/libdragon

ifneq ($(filter-out host-test clean,$(or $(MAKECMDGOALS),all)),)
include $(N64_INST)/include/n64.mk
# GNU ld reads INSERT scripts before the script they augment.
N64_LDFLAGS := -Tbuild/test_overlays.ld -Tbuild/rdram_fixtures.ld $(N64_LDFLAGS)
endif


N64_ROM_TITLE := "Accu64"
N64_ROM_CATEGORY := D
N64_ROM_SAVETYPE := eeprom4k
N64_ROM_REGIONFREE := true
N64_ROM_CONTROLLER1 := n64
override N64_ROM_HEADER := build/accu64-ipl3.z64
# Leave room for overlays after the fixed cartridge write probe.
rom_payload_bytes := 8388608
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
batch_skip_ids := $(foreach id,$(ACCU64_SKIP_TESTS),$(id),)
shell_quote = '$(subst ','"'"',$(1))'

c_objects := $(patsubst src/%.c,build/%.o,$(wildcard src/*.c))
objects := $(c_objects) $(patsubst src/%.S,build/%.o,$(wildcard src/*.S))
# Retain the qualified instruction layout for the timing-sensitive tests.
late_test_objects := build/rdp_copy_rect.o build/rdp_wrap_queue.o build/rdp_texture_load.o build/rsp_dp_break.o build/rdp_copy_0d.o build/rsp_imem_halt.o build/rsp_imem_mixed.o build/ai_setup.o build/refresh_bank.o build/rdp_copy32_triangle.o build/vi_setup.o build/ordinary_dma_program.o build/single_dma_row_program.o build/rdp_load_tlut.o build/scalar_phase_probe.o build/rdp_loadblock_history.o build/rdp_deferred_sync.o build/rdp_partial_freeze.o build/rdp_opaque_triangle.o build/cop1_pack.o build/cop1_pack_program.o build/cop1_edges.o build/cop1_edge_program.o build/refill_page.o build/refill_page_program.o build/rdp_end_extensions.o build/rdp_triangle_visibility.o
late_test_objects += build/cop1_convert.o build/cop1_convert_program.o build/vi_rollover.o build/vi_promotion_irq.o
late_test_objects += build/memory_map.o build/memory_bus.o build/cpu_copy64.o build/cpu_copy64_loop.o
late_test_objects += build/rdp_startup.o build/rdp_startup_program.o
late_test_objects += build/rsp_dmem_rollover.o build/dmem_rollover_program.o
late_test_objects += build/rsp_dmem_grant.o build/fixture_rsp_dmem_grant.o
late_test_objects += build/rsp_imem_write_aperture.o build/fixture_rsp_imem_write_aperture.o build/imem_turn_observer.o
late_test_objects += build/imem_short_write.o build/imem_short_write_program.o
late_test_objects += build/eeprom_timing.o build/rsp_store_alias.o
late_test_objects += build/ifetch_demand.o build/ifetch_demand_program.o
late_test_objects += build/eret_probe.o build/eret_program.o
late_test_objects += build/cpu_integer.o build/cpu_integer_program.o
late_test_objects += build/si_irq_wait.o build/si_irq_wait_program.o
late_test_objects += build/cache_probe_short.o build/cache_probe_short_program.o
late_test_objects += build/cache_probe_sustain.o build/cache_probe_sustain_program.o
late_test_objects += build/refill_stream.o build/refill_stream_program.o build/pi_cause_program.o build/rdp_second_yield_textured_z_mode.o
late_test_objects += build/sp_dma_response.o build/sp_dma_response_program.o build/sp_dma_response_spacing.o build/sp_dma_response_retire.o build/sp_dma_response_interlock.o
late_test_objects += build/dcache_index_spacing.o build/dcache_index_spacing_program.o build/dcache_index_publication.o
late_test_objects += build/count_write_read.o build/count_write_read_program.o
late_test_objects += build/kseg1_dwell.o build/kseg1_dwell_program.o
late_test_objects += build/sp_read_phase.o build/fixture_sp_read_phase.o
late_test_objects += build/sp_resume.o build/sp_resume_work.o
late_test_objects += build/icache_redirect_collision.o build/icache_redirect_collision_program.o
late_test_objects += build/rdp_second_yield_events.o build/fixture_rdp_second_yield_events.o
late_test_objects += build/rsp_foreground.o build/fixture_rsp_foreground.o
late_test_objects += build/rdp_second_yield_cadence.o build/rdp_publication_cadence_poll.o
late_test_objects += build/rdp_raster_service.o build/rdp_raster_service_poll.o
late_test_objects += build/cache_beam_copy.o build/cache_beam_copy_program.o build/cache_probe_sustain_grade.o
late_test_objects += build/icache_index_timing.o build/icache_index_timing_program.o
late_test_objects += build/si_posted_read_program.o
late_test_objects += build/cache_beam_first.o build/cache_beam_first_program.o
late_test_objects += build/si_posted_probe_program.o
late_test_objects += build/cache_beam_gates.o build/si_posted_control_program.o
late_test_objects += build/si_posted_phase_program.o
late_test_objects += build/sp_dma_break.o build/sp_dma_break_program.o build/si_eeprom_irq_program.o build/sp_dma_pc.o
late_test_objects += build/rsp_vector_issue.o build/fixture_rsp_vector_issue.o build/fixture_rsp_vector_dma.o build/fixture_rsp_cop2_issue.o
late_test_objects += build/rsp_posted_signal.o build/fixture_rsp_posted_signal.o
late_test_objects += build/fixture_ai_graphics_producer.o build/ai_graphics_poll.o
late_test_objects += build/ai_idle_refill_program.o build/ai_restart_train_program.o
late_test_objects += build/ai_first_divider_program.o
late_test_objects += build/sp_store_burst.o build/sp_store_burst_program.o
late_test_objects += build/ksu_load.o build/ksu_load_program.o
late_test_objects += build/dcache_tlb_alias.o build/dcache_tlb_alias_program.o
late_test_objects += build/icache_fill.o build/icache_fill_program.o
late_test_objects += build/rdp_owner_end_program.o
late_test_objects += build/rdp_compare_scanout_launch.o
late_test_objects += build/rdp_current_response.o build/rdp_current_response_program.o
late_test_objects += build/rdp_idle_pairs.o build/rdp_idle_pairs_program.o
late_test_objects += build/rdp_empty_successor.o build/rdp_empty_successor_program.o
late_test_objects += build/rdp_external_freeze.o build/rdp_external_freeze_program.o
late_test_objects += build/rdp_first_command_rewrite.o build/fixture_rdp_first_command_rewrite.o
late_test_objects += build/rdram_grant_order.o build/rdram_grant_order_program.o
late_test_objects += build/rdp_medium_row.o build/rdp_medium_row_program.o
late_test_objects += build/rsp_wide_imem.o build/fixture_rsp_wide_imem.o build/fixture_rsp_wide_observer.o
late_test_objects += build/rdp_empty_startup.o build/rdp_empty_startup_program.o
late_test_objects += build/rdp_row_publication.o
late_test_objects += build/rdp_read_width.o build/rdp_read_width_program.o
late_test_objects += build/ifetch_opcode_row13_late.o
late_test_objects += build/cop1_mixed.o build/cop1_mixed_program.o
late_test_objects += build/semantic.o build/semantic_program.o build/cpu_semantics.o build/llsc_semantics.o
late_test_objects += build/cache_semantics.o build/tlb_semantics.o build/cop1_semantics.o build/pi_semantics.o
late_test_objects += build/rsp_semantic.o build/rsp_vector_semantics.o build/rsp_memory_semantics.o build/rsp_divider_semantics.o
late_test_objects += build/semantic_mapped.o build/cpu_merge_semantics.o build/cp0_random_semantics.o
late_test_objects += build/cop_usable_semantics.o build/re_semantics.o build/cop1_corpus.o
late_test_objects += build/cpu_decode_semantics.o build/cpu_flow_semantics.o build/cpu_smc_semantics.o
late_test_objects += build/cp0_state_semantics.o build/cp0_state_program.o
late_test_objects += build/rsp_scalar_semantics.o
late_test_objects += build/cop1_modes_semantics.o
late_test_objects += build/rdp_wrap_program.o
late_test_objects += build/rdp_matched_placement_program.o build/rdp_successor_primer_program.o build/rdp_sparse_writer_program.o build/rdp_cache_pressure_program.o build/rdp_triangle_pipeline_program.o build/rdp_isolated_fill_program.o build/rdp_mixed_refills_program.o build/rdp_terminal_burst_program.o build/rdp_dense_fill_program.o build/rdp_horizontal_refill_program.o build/rdp_sustained_rsp_program.o build/fixture_rsp_descriptor_contention.o build/fixture_rsp_write_drain.o build/fixture_sp_parcel_refill.o
late_test_objects += build/sp_dirty_refill.o build/fixture_sp_dirty_refill.o
late_test_objects += build/sp_two_load_prime.o build/fixture_sp_two_load_prime.o
late_test_objects += build/sp_read_pair.o build/fixture_sp_read_pair.o
late_test_objects += build/rdp_loadblock_pressure.o build/fixture_rdp_loadblock_pressure.o
late_test_objects += build/sp_tiny_read.o build/fixture_sp_tiny_read.o
late_test_objects += build/rdp_queued_refill.o build/fixture_rdp_queued_refill.o
late_test_objects += build/sp_imem_pressure.o build/fixture_sp_imem_pressure.o
late_test_objects += build/rdp_moving_depth.o build/fixture_rdp_moving_depth.o
late_test_objects += build/rdp_loadblock_joint_cadence.o build/fixture_rdp_loadblock_joint_cadence.o
late_test_objects += build/rdp_queued_row_visibility.o build/fixture_rdp_queued_row_visibility.o
late_test_objects += build/rdp_thin_depth.o build/fixture_rdp_thin_depth.o
late_test_objects += build/rdp_loadblock_cpu_spacing.o build/fixture_rdp_loadblock_cpu_spacing.o
late_test_objects += build/rdp_loadblock_sp_placement.o build/fixture_rdp_loadblock_sp_placement.o
late_test_objects += build/rdp_loadblock_sp_length.o build/fixture_rdp_loadblock_sp_length.o
late_test_objects += build/ri_bank_sp_handoff.o build/ri_bank_sp_handoff_program.o
late_test_objects += build/rdp_depth_interior.o build/fixture_rdp_depth_interior.o
late_test_objects += build/rdp_color_row_granularity.o build/fixture_rdp_color_row_granularity.o
late_test_objects += build/vi_handler_cache.o build/fixture_vi_handler_cache.o
late_test_objects += build/dp_vi_dispatch_order.o build/fixture_dp_vi_dispatch_order.o
late_test_objects += build/sp_yield_eret.o build/fixture_sp_yield_eret.o
late_test_objects += build/rdp_pressure_vertical.o build/fixture_rdp_pressure_vertical.o
late_test_objects += build/count_target_refill.o build/fixture_count_target_refill.o
late_test_objects += build/cop1_zero_store.o build/cop1_zero_store_program.o
late_test_objects += build/vr4300_md.o build/vr4300_md_program.o
late_test_objects += build/rdp_no_z_credit_poll.o build/rdp_no_z_freeze_poll.o
late_test_objects += build/cop1_cache_triples_program.o
late_test_objects += build/icache_demand_repeat.o build/icache_demand_repeat_program.o build/icache_demand_locality_program.o
late_test_objects += build/icache_closed_line_program.o
late_test_objects += build/cop1_load_spacing_program.o build/cop1_triple_issue_program.o
late_test_objects += build/cop1_load_arithmetic_program.o build/cop1_refill_overlap_program.o build/fixture_dcache_word_store.o build/fixture_dcache_store_scanline.o build/cop1_grouped_interlocks_program.o build/cop1_refill_recurrence_program.o
late_test_objects += build/fixture_dcache_dense_word.o
late_test_objects += build/cop1_conversion_throughput_program.o build/cop1_conversion_boundary_program.o build/cop1_integer_backedge_program.o
late_test_objects += build/cop1_cross_bank_program.o
late_test_objects += build/cached_ld_return.o build/fixture_cached_ld_return.o
late_test_objects += build/pi_address_return.o build/pi_address_return_program.o
late_test_objects += build/cross_dirty_store.o build/cross_dirty_store_program.o
objects := $(filter-out $(late_test_objects),$(objects)) $(late_test_objects)

build/fixture_sp_cpu_issuer.o build/icache_redirect_collision_program.o: src/sp_cpu_issuer_body.inc

overlay_names := $(shell awk '!/^[[:space:]]*#/ && NF { print $$1 }' linker/test_overlays.def)
overlay_files := $(addprefix build/,$(addsuffix .overlay,$(overlay_names)))
# n64tool offsets are relative to the end of the 4 KiB cartridge header.
# Fix the shared PI DragonFS at 0x6c4d0 so its payload begins at 0x6c6d0
# and the first aligned cartridge page remains 0x6c800 as in PCS1.
pi_serial_dfs_offset := 439504
cart_write_probe_offset := 1048320
overlay_rom_offset := 1048576
memtest64_rom_offset := 8257536
memtest64_objects := build/memtest64/entry.o build/memtest64/soak.o build/memtest64/screen.o

.PHONY: all clean host-test force-batch-config force-build-id force-libdragon-revision force-test-registry
all: accu64.z64

accu64.z64: LDFLAGS += -e accu64_boot_entry
# Package with the SDK tools, then fill the legacy CIC-6102 header CRCs.
# The SDK's default ROM recipe leaves these unused by libdragon IPL3.
accu64.z64: build/accu64.elf build/test_overlays.bin build/pi_serial.dfs build/pi_cart_probe.bin build/memtest64.bin tools/scope_mailbox.py tools/rom_crc.py tools/check_refill_spacing_layout.py tools/check_rsp_branch_layout.py Makefile $(N64_ROM_HEADER)
	python3 tools/check_refill_spacing_layout.py $(N64_OBJDUMP) $<
	python3 tools/check_rsp_branch_layout.py $(N64_OBJDUMP) $<
	$(N64_OBJCOPY) $(foreach name,$(overlay_names),--remove-section=.accu64_overlay_$(name)) $< $<.resident
	$(N64_SYM) $<.resident $<.sym
	$(N64_STRIP) -s -o $<.stripped $<.resident
	$(N64_ELFCOMPRESS) -o $(dir $<) -c $(N64_ROM_ELFCOMPRESS) $<.stripped
	$(N64_TOOL) $(N64_TOOLFLAGS) --toc --output $@ --align 256 $<.stripped \
	    --offset $(pi_serial_dfs_offset) build/pi_serial.dfs --align 8 $<.sym \
	    --offset $(cart_write_probe_offset) build/pi_cart_probe.bin \
	    --offset $(overlay_rom_offset) build/test_overlays.bin \
	    --offset $(memtest64_rom_offset) build/memtest64.bin
	$(N64_ED64ROMCONFIG) $(N64_ED64ROMCONFIGFLAGS) $@
	python3 -B tools/scope_mailbox.py reserve $@
	python3 tools/rom_crc.py $@

# Test 1292 and its adjacent guard use a dedicated zero-filled slot.
build/pi_cart_probe.bin: Makefile
	@mkdir -p $(@D)
	python3 -c 'import sys; sys.stdout.buffer.write(bytes(8))' > $@

build/pi_serial.dfs: N64_MKDFS_ROOT := build/pi_serial_assets
build/pi_serial.dfs: build/pi_serial_assets/payload.bin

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
build/test_registry.S build/test_count.inc build/test_manifest.json tools/data/test_policy.json &: tools/build_test_registry.py tools/link_overlays.py tools/test_metadata.py linker/test_overlays.def $(registry_objects) force-test-registry
	python3 tools/build_test_registry.py --overlay-groups linker/test_overlays.def --header build/test_count.inc --manifest build/test_manifest.json --host-policy tools/data/test_policy.json build/test_registry.S $(registry_objects)

ipl3_source := build/ipl3-source
ipl3_boot := $(ipl3_source)/boot
ipl3_image := $(ipl3_boot)/bin/ipl3_dev.z64

# Track gitlink changes even if the patch and other build inputs are unchanged.
build/libdragon-revision: force-libdragon-revision
	@mkdir -p $(@D)
	@revision=$$(git ls-files --stage -- libdragon | awk '$$1 == 160000 && $$3 == 0 { print $$2 }'); \
	    if [ -z "$$revision" ] || [ ! -e libdragon/.git ] || \
	       [ "$$(git -C libdragon rev-parse HEAD)" != "$$revision" ]; then \
	        echo "Check out the pinned libdragon revision with git submodule update --init --checkout libdragon" >&2; \
	        exit 1; \
	    fi; \
	    printf '%s\n' "$$revision" > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/accu64-ipl3.z64: patches/libdragon-ipl3.patch src/boot_ipl3.h tests/boot_rdram/boot_capture.inc tests/boot_rdram/packet.h tests/boot_rdram/tlb_capture.inc tests/boot_rdram/tlb_packet.h Makefile build/libdragon-revision
	rm -rf $(ipl3_source)
	mkdir -p $(ipl3_source)
	git -C libdragon archive --output="$(abspath $(ipl3_source)/boot.tar)" "$$(cat build/libdragon-revision)" boot
	tar -xf $(ipl3_source)/boot.tar -C $(ipl3_source)
	rm $(ipl3_source)/boot.tar
	patch -f -F 0 -p1 -d $(ipl3_source) < $<
	cp tests/boot_rdram/boot_capture.inc $(ipl3_boot)/
	cp tests/boot_rdram/packet.h $(ipl3_boot)/boot_rdram_packet.h
	cp tests/boot_rdram/tlb_capture.inc $(ipl3_boot)/
	cp tests/boot_rdram/tlb_packet.h $(ipl3_boot)/boot_tlb_packet.h
	cp src/boot_ipl3.h $(ipl3_boot)/accu64_boot_ipl3.h
	dd if=$(ipl3_image) of=$(ipl3_source)/trampoline.bin bs=64 skip=1 count=63 2>/dev/null
	rm $(ipl3_image)
	$(MAKE) -C $(ipl3_boot) N64_INST="$(abspath $(N64_INST))" PROD=0 COMPAT=0
	@dd if=$(ipl3_image) bs=64 skip=1 count=63 2>/dev/null | cmp -s $(ipl3_source)/trampoline.bin - \
	    || { echo "IPL3 does not contain the original signed libdragon trampoline" >&2; exit 1; }
	cp $(ipl3_image) $@

build/rdram_fixtures.ld: linker/rdram_fixtures.ld.S linker/probe_workspaces.def src/rdram_fixtures.h src/icache_index_timing_layout.h src/test_overlay.h
	@mkdir -p $(@D)
	$(N64_CC) -E -P -x assembler-with-cpp -Ibuild -Isrc -o $@ $<

build/test_overlays.ld build/overlay_catalog.c &: $(objects) linker/test_overlays.def tools/link_overlays.py tools/test_metadata.py src/test_overlay.h Makefile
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
build/memtest64/%.o: src/memtest64/%.c Makefile
	@mkdir -p $(@D)
	$(N64_CC) $(CFLAGS) -Os -ffreestanding -fno-pic -mno-abicalls -mno-memcpy -G0 \
	    -DMEMTEST64_ROM_OFFSET=$(memtest64_rom_offset) -c $< -o $@

build/memtest64/entry.o: src/memtest64/entry.S src/memtest64.h Makefile
	@mkdir -p $(@D)
	$(N64_CC) $(ASFLAGS) -c $< -o $@

build/memtest64/layout.ld: linker/memtest64.ld.S src/memtest64.h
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

build/cop1_pack_program.o build/cop1_edge_program.o: src/cop1_pack_words.inc
build/sp_dma_response_program.o build/sp_bank_eligibility_program.o: src/sp_dma_response_address_image.inc

build/main.o: build/batch_config.inc build/build_id.inc build/test_count.inc
build/optical_grid.o: build/hue_config
build/optical_grid.o: CFLAGS += -DACCU64_HUE_PURPLE=$(ACCU64_HUE_PURPLE)
# Rebuild the C objects when the shared compile flags change.
$(c_objects): Makefile
$(c_objects): CFLAGS += -Os
build/main.o: CFLAGS += -Ibuild
build/main.o build/test_overlay.o: CFLAGS += -DACCU_OVERLAY_GROUPS=$(words $(overlay_names))
build/main.o build/test_overlay.o: linker/test_overlays.def
build/test_overlay.o: CFLAGS += -DACCU_OVERLAY_ROM_OFFSET=$(overlay_rom_offset) -DACCU_ROM_PAYLOAD_BYTES=$(rom_payload_bytes)
build/main.o: CFLAGS += -DACCU_ROM_PAYLOAD_BYTES=$(rom_payload_bytes) -DMEMTEST64_ROM_OFFSET=$(memtest64_rom_offset)
build/main.o build/test_overlay.o: Makefile

build/pi.o: CFLAGS += -DACCU_CART_WRITE_ROM_OFFSET=$(cart_write_probe_offset)
build/rsp.o build/vi_paced_rdp.o build/wire_device_overlap.o build/wrapping_dma_bandwidth.o build/si.o: CFLAGS += -fno-inline-functions-called-once
build/main.o build/report.o build/datamatrix.o build/boot.o: CFLAGS += -falign-functions=4
build/vr4300_reuse.o: CFLAGS += -fno-inline-functions-called-once
# Keep small live samples in scalar code on these timing paths.
build/ai_fifo_phase.o build/cache_probe_sustain.o build/rdp_startup.o build/rdp_empty_startup.o: CFLAGS += -mno-memcpy

build/build_id.inc: tools/build_id.py force-build-id
	python3 tools/build_id.py . $@

build/batch_config.inc: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' $(call shell_quote,$(batch_skip_ids)) > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/hue_config: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' '$(ACCU64_HUE_PURPLE)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

clean:
	rm -rf build accu64.z64

host-test:
	python3 -m unittest discover -s tests -v

-include $(objects:.o=.d) $(memtest64_objects:.o=.d) build/overlay_catalog.d
