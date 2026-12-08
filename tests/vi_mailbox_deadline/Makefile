.DEFAULT_GOAL := all

BUILD_DIR := build
N64_INST ?= /opt/libdragon
N64_ROM_TITLE := Accu64 VI Mailbox Deadline
N64_ROM_CATEGORY := D
N64_ROM_REGIONFREE := true
N64_ROM_ELFCOMPRESS := 0

ifneq ($(MAKECMDGOALS),clean)
include $(N64_INST)/include/n64.mk
endif

N64_TOOLFLAGS += --size 2M

.PHONY: all clean
all: vi-mailbox-deadline.z64
build/vi-mailbox-deadline.elf: build/guest.o build/producer.o

vi-mailbox-publication.z64: N64_ROM_TITLE := "VI Mailbox Publish"
build/vi-mailbox-publication.elf: build/publication.o build/producer.o

build/publication.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_VI_PUBLICATION -o $@ $<

vi-mailbox-dpc-progress.z64: N64_ROM_TITLE := "VI Mailbox DPC"
build/vi-mailbox-dpc-progress.elf: build/dpc-progress.o build/producer.o

build/dpc-progress.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_VI_DPC_PROGRESS -o $@ $<

vi-mailbox-preposted.z64: N64_ROM_TITLE := "VI Mailbox Preposted"
build/vi-mailbox-preposted.elf: build/preposted.o build/producer.o

build/preposted.o: guest.c
	@mkdir -p $(@D)
	$(CC) -c $(CFLAGS) -DACCU64_VI_PREPOSTED -o $@ $<

vi-mailbox-rsp-backlog.z64: N64_ROM_TITLE := "VI RSP Backlog"
build/vi-mailbox-rsp-backlog.elf: build/tutorial_backlog.o build/tutorial_producer.o

clean:
	rm -rf build vi-mailbox-deadline.z64 vi-mailbox-publication.z64 vi-mailbox-dpc-progress.z64 vi-mailbox-preposted.z64 vi-mailbox-rsp-backlog.z64

-include build/*.d
