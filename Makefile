.DEFAULT_GOAL := all
ACCU64_REQUIRED_RAM ?= 4
ACCU64_HUE_PURPLE ?= 1
N64_ROM_ELFCOMPRESS ?= 1
shell_quote = '$(subst ','"'"',$(1))'

.PHONY: all rom clean host-test toolchain
all accu64.z64 build/accu64.elf: rom

rom:
	python3 tools/build_rom.py \
	    --ram=$(call shell_quote,$(ACCU64_REQUIRED_RAM)) \
	    --hue=$(call shell_quote,$(ACCU64_HUE_PURPLE)) \
	    --skip-tests=$(call shell_quote,$(ACCU64_SKIP_TESTS)) \
	    --elf-compress=$(call shell_quote,$(N64_ROM_ELFCOMPRESS))

toolchain:
	python3 tools/build_rom.py --setup-only

clean:
	rm -rf build accu64.z64

host-test:
	python3 -m unittest discover -s tests -v
