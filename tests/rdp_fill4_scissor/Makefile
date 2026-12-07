.DEFAULT_GOAL := all

VARIANT ?= inverted
case.inverted := 0
case.quarter := 1
case.equal := 2
case.ordered := 3
case.rgba16 := 4
case.unsupported := 5
case.coverage-ordered := 6
case.coverage-x-empty := 7
case.coverage-one-row := 8
case.coverage-two-rows := 9
case.coverage-two-rows-half := 10
ifeq ($(case.$(VARIANT)),)
$(error Unknown VARIANT: $(VARIANT))
endif

BUILD_DIR := build/$(VARIANT)
ROM := fill4-$(VARIANT)
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Fill4 Scissor
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M
N64_CFLAGS += -DFILL_CASE=$(case.$(VARIANT))
ifneq ($(filter coverage-%,$(VARIANT)),)
N64_CFLAGS += -DFILL4_COVERAGE
endif

.PHONY: all clean
all: $(ROM).z64

$(BUILD_DIR)/$(ROM).elf: $(BUILD_DIR)/guest.o

clean:
	rm -rf build fill4-*.z64

-include $(BUILD_DIR)/*.d
