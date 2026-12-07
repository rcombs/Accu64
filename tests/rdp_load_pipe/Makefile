.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Load Pipe
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

# Set only the selector word when building another cold observer visit.
STATUS_PLAN ?= 224
STATUS_ROM := load-pipe-status-$(STATUS_PLAN)
$(STATUS_ROM).z64: N64_LDFLAGS := -Tstatus_layout.ld $(N64_LDFLAGS)

.PHONY: all clean
all: load-pipe.z64
build/load-pipe.elf: build/guest.o
build/load-pipe-pair.elf: build/guest-pair.o
build/guest-pair.o: guest.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -DLOAD_PIPE_PAIR -MMD -MP -c $< -o $@

build/load-pipe-size.elf: build/guest-size.o
build/guest-size.o: guest.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DLOAD_PIPE_PAIR -DLOAD_PIPE_SIZE -MMD -MP -c $< -o $@

build/$(STATUS_ROM).elf: build/guest-status-$(STATUS_PLAN).o status_layout.ld
build/guest-status-$(STATUS_PLAN).o: guest.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DLOAD_PIPE_PAIR -DLOAD_PIPE_STATUS=$(STATUS_PLAN) -MMD -MP -c $< -o $@

clean:
	rm -rf build load-pipe.z64 load-pipe-pair.z64 load-pipe-size.z64 load-pipe-status-*.z64

-include build/*.d
