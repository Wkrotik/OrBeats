# make        -> orbeats.prx, the GoldHEN plugin (needs ../setup-tools.sh once)
# make check  -> the plugin's tests on this computer
SDK   ?= $(abspath ../.tools/openorbis/OpenOrbis/PS4Toolchain)
BUILD := build
PYTHON ?= python3
VERSION := $(shell cat ../VERSION)
# -mstackrealign: GoldHEN starts plugins with a stack that is not aligned. Other plugins call our open() hook with it too, so every function aligns its own.
FLAGS := --target=x86_64-pc-freebsd12-elf -mstackrealign -fPIC -funwind-tables -O2 -Wall -Wextra -Werror -isysroot $(SDK) -isystem $(SDK)/include -Iinclude -DORBEATS_PS4 -DPLUGIN_VERSION='"v$(VERSION)"' -MMD -MP
OBJ   := $(patsubst src/%.cpp,$(BUILD)/%.o,$(wildcard src/*.cpp)) $(BUILD)/cJSON.o $(BUILD)/mods.o $(patsubst addons/%.c,$(BUILD)/addon-%.o,$(wildcard addons/*.c))

orbeats.prx: $(OBJ) link.x
	ld.lld -m elf_x86_64 -pie -e _init --script link.x --eh-frame-hdr -L$(SDK)/lib $(SDK)/lib/crtprx.o $(OBJ) \
	  -lGoldHEN_Hook -lSceLibcInternal -lkernel -lSceNet -lSceSsl -lSceHttp -lSceSysmodule -o $(BUILD)/orbeats.elf
	OO_PS4_TOOLCHAIN=$(SDK) DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1 $(SDK)/bin/linux/create-fself -in=$(BUILD)/orbeats.elf -out=$(BUILD)/orbeats.oelf --lib=$@ --paid 0x3800000000000011
$(BUILD)/%.o: src/%.cpp Makefile ../VERSION | $(BUILD)
	clang++ $(FLAGS) -isystem $(SDK)/include/c++/v1 -c -o $@ $<
$(BUILD)/cJSON.o: third_party/cjson/cJSON.c Makefile | $(BUILD)
	clang $(FLAGS) -DCJSON_NESTING_LIMIT=16 -fvisibility=hidden -c -o $@ $<
# Taken over from Custom4Saber, so without the warnings about what we don't use.
$(BUILD)/mods.o: mods/mods.c Makefile | $(BUILD)
	clang $(filter-out -Wextra,$(FLAGS)) -std=gnu11 -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -ffp-contract=off -c -o $@ $<
$(BUILD)/addon-%.o: addons/%.c Makefile | $(BUILD)
	clang $(FLAGS) -std=gnu11 -fvisibility=hidden -Wno-missing-braces -Wno-missing-field-initializers -c -o $@ $<
$(BUILD):
	mkdir -p $@
check: $(if $(wildcard $(SDK)),orbeats.prx)
	$(PYTHON) -m pytest -q -p no:cacheprovider tests
clean:
	rm -rf $(BUILD) orbeats.prx
-include $(wildcard $(BUILD)/*.d)
.PHONY: check clean
