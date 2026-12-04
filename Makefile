.DEFAULT_GOAL := all

BUILD_DIR := build
SOURCE_DIR := src
N64_INST ?= /opt/libdragon

ifneq ($(filter-out host-test clean,$(or $(MAKECMDGOALS),all)),)
include $(N64_INST)/include/n64.mk
endif


N64_ROM_TITLE := "Accu64"
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_CONTROLLER1 := n64
N64_TOOLFLAGS += --size 2M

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
ACCU64_FAST ?= 0
ACCU64_AI_SETUP_DIAGNOSTIC ?= 0
ACCU64_CPU_TRAVERSAL ?= 0
ACCU64_RDP_FROZEN_QUEUE ?= 0
ifneq ($(ACCU64_RDP_FROZEN_QUEUE),0)
ifneq ($(ACCU64_RDP_FROZEN_QUEUE),1)
$(error ACCU64_RDP_FROZEN_QUEUE must be 0 or 1)
endif
endif
ifneq ($(ACCU64_CPU_TRAVERSAL),0)
ifneq ($(ACCU64_CPU_TRAVERSAL),1)
$(error ACCU64_CPU_TRAVERSAL must be 0 or 1)
endif
endif
ifneq ($(ACCU64_AI_SETUP_DIAGNOSTIC),0)
ifneq ($(ACCU64_AI_SETUP_DIAGNOSTIC),1)
$(error ACCU64_AI_SETUP_DIAGNOSTIC must be 0 or 1)
endif
endif
ifneq ($(ACCU64_FAST),0)
ifneq ($(ACCU64_FAST),1)
$(error ACCU64_FAST must be 0 or 1)
endif
endif
batch_skip_ids := $(foreach id,$(ACCU64_SKIP_TESTS),$(id),)
shell_quote = '$(subst ','"'"',$(1))'

objects := $(patsubst src/%,build/%,$(wildcard src/*.c src/*.S))
objects := $(patsubst %.c,%.o,$(objects))
objects := $(patsubst %.S,%.o,$(objects))
# Keep standalone RDP probe code after the timing-sensitive tests.
late_rdp_objects := build/rdp_copy_rect.o build/rdp_wrap_queue.o build/rdp_texture_load.o build/rsp_dp_break.o build/rdp_copy_0d.o build/rsp_imem_halt.o build/rsp_imem_mixed.o build/ai_setup.o
# Fit title trace storage ahead of the aligned scratch without moving the
# calibrated RDRAM fixtures or heap.
objects := $(filter-out $(late_rdp_objects) build/vi_title_retrace.o,$(objects)) $(late_rdp_objects) build/vi_title_retrace.o

.PHONY: all clean host-test force-batch-config force-build-id
all: accu64.z64

accu64.z64: LDFLAGS += -e accu64_boot_entry
# Package with the SDK tools, then fill the legacy CIC-6102 header CRCs.
# The SDK's default ROM recipe leaves these unused by libdragon IPL3.
accu64.z64: build/accu64.elf tools/rom_crc.py Makefile
	$(N64_SYM) $< $<.sym
	cp $< $<.stripped
	$(N64_STRIP) -s $<.stripped
	$(N64_ELFCOMPRESS) -o $(dir $<) -c $(N64_ROM_ELFCOMPRESS) $<.stripped
	$(N64_TOOL) $(N64_TOOLFLAGS) --toc --output $@ --align 256 $<.stripped --align 8 $<.sym --align 8
	$(N64_ED64ROMCONFIG) $(N64_ED64ROMCONFIGFLAGS) $@
	python3 tools/rom_crc.py $@

.DELETE_ON_ERROR:

build/accu64.elf: $(objects) build/ram_budget.ld
build/accu64.elf: LDFLAGS += -Tbuild/ram_budget.ld

build/ram_budget.ld: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' 'ASSERT(__bss_end <= $(ram_image_limit), "Accu64 image exceeds RAM budget: reserve 512 KiB for stack and runtime")' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/main.o: build/batch_config.inc
build/main.o: build/mode_config.inc
build/main.o: build/build_id.inc
build/ai.o build/ai_setup.o build/vr4300_reuse.o build/rdp.o build/rdp_copy_0d.o: build/mode_config.inc
build/ai.o build/ai_setup.o build/vr4300_reuse.o build/rdp.o build/rdp_copy_0d.o: CFLAGS += -Ibuild
# Keep the UI and result formatter compact so timing fixtures retain
# their qualified RDRAM layout as the report grows.
build/main.o: CFLAGS += -Ibuild -Os
build/report.o: CFLAGS += -Os
build/datamatrix.o build/fault.o build/rdp.o build/rdp_copy_stall.o build/rdp_copy_rect.o build/rdp_wrap_queue.o build/rdp_texture_load.o build/rsp_dp_break.o build/rdp_copy_0d.o build/rsp_imem_halt.o build/rsp_imem_mixed.o build/ai_setup.o build/cpu.o: CFLAGS += -Os
# Retain the paced FullSync buffers at their qualified RDRAM layout.
build/boot.o build/cop1.o build/vr4300_reuse.o: CFLAGS += -Os
build/rsp.o build/wrapping_dma_bandwidth.o: CFLAGS += -Os
# Keep the refill probe and its scratch bank at the qualified RDRAM addresses.
build/si.o build/ai.o: CFLAGS += -Os
build/vi_paced_rdp.o build/wire_device_overlap.o build/memory.o build/refill.o: CFLAGS += -Os
# Keep the aligned PCM and RDRAM timing buffers at their qualified addresses.
build/refresh.o build/refresh_contention.o: CFLAGS += -Os

# Leave the existing timing buffers at their qualified RDRAM addresses.
build/contention.o build/dcache_index.o build/pi.o: CFLAGS += -Os
build/rsp.o build/vi_paced_rdp.o build/wire_device_overlap.o build/wrapping_dma_bandwidth.o build/si.o: CFLAGS += -fno-inline-functions-called-once
build/main.o build/report.o build/datamatrix.o build/boot.o: CFLAGS += -falign-functions=4
build/vr4300_reuse.o: CFLAGS += -fno-inline-functions-called-once

build/build_id.inc: tools/build_id.py force-build-id
	python3 tools/build_id.py . $@

build/batch_config.inc: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' $(call shell_quote,$(batch_skip_ids)) > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

build/mode_config.inc: force-batch-config
	@mkdir -p $(@D)
	@printf '%s\n' '#define ACCU64_START_FAST $(ACCU64_FAST)' \
	    '#define ACCU64_AI_SETUP_DIAGNOSTIC $(ACCU64_AI_SETUP_DIAGNOSTIC)' \
	    '#define ACCU64_CPU_TRAVERSAL $(ACCU64_CPU_TRAVERSAL)' \
	    '#define ACCU64_RDP_FROZEN_QUEUE $(ACCU64_RDP_FROZEN_QUEUE)' > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

clean:
	rm -rf build accu64.z64

host-test:
	python3 -m unittest discover -s tests -v

-include $(objects:.o=.d)
