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

objects := $(patsubst src/%,build/%,$(wildcard src/*.c src/*.S))
objects := $(patsubst %.c,%.o,$(objects))
objects := $(patsubst %.S,%.o,$(objects))

.PHONY: all clean host-test
all: accu64.z64

accu64.z64: LDFLAGS += -e accu64_boot_entry
build/accu64.elf: $(objects)

clean:
	rm -rf build accu64.z64

host-test:
	python3 -m unittest discover -s tests -v

-include $(objects:.o=.d)
