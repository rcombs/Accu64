.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 Dcache Victim Walk
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: cache-victim-walk.z64

build/cache-victim-walk.elf: build/guest.o build/walk.o

cache-victim-dependency.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/cache-victim-dependency.elf: build/dependency_guest.o build/paired_walk.o placements.ld

build/dependency_guest.o: guest.c
	@mkdir -p $(@D)
	@echo "    [CC] $< (paired dependency fixture)"
	$(CC) -c $(CFLAGS) -DACCU64_WALK_DEPENDENCY -o $@ $<

cache-victim-window.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/cache-victim-window.elf: build/window_guest.o build/window_walk.o placements.ld

build/window_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_WALK_DEPENDENCY -DACCU64_WALK_WINDOW -MMD -MP -o $@ $<

build/window_walk.o: paired_walk.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_WALK_WINDOW -MMD -MP -o $@ $<

cache-victim-phase.z64: N64_ROM_TITLE := "Accu64 Victim Phase"
cache-victim-phase.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/cache-victim-phase.elf: build/phase_guest.o build/phase_walk.o placements.ld

build/phase_guest.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_WALK_DEPENDENCY -DACCU64_WALK_WINDOW -DACCU64_WALK_PHASE -MMD -MP -o $@ $<

build/phase_walk.o: paired_walk.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_WALK_WINDOW -DACCU64_WALK_PHASE -MMD -MP -o $@ $<

cache-victim-admission.z64: N64_ROM_TITLE := "Accu64 Victim Admit"
cache-victim-admission.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/cache-victim-admission.elf: build/admission.o build/admission_work.o placements.ld

cache-victim-history.z64: N64_ROM_TITLE := "Accu64 Victim History"
cache-victim-history.z64: N64_LDFLAGS := -Tplacements.ld $(N64_LDFLAGS)
build/cache-victim-history.elf: build/history_guest.o build/history_work.o placements.ld

build/history_guest.o: admission.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_ADMISSION_HISTORY -MMD -MP -o $@ $<

build/history_work.o: admission_work.S
	@mkdir -p $(@D)
	$(CC) -c $(ASFLAGS) -DACCU64_ADMISSION_HISTORY -MMD -MP -o $@ $<

clean:
	rm -rf build cache-victim-walk.z64 cache-victim-dependency.z64 cache-victim-window.z64 cache-victim-phase.z64 cache-victim-admission.z64 cache-victim-history.z64

-include build/*.d
