# make host   -> build/host/orbtool, the same code as a command-line tool with memory checks
# make pkg    -> build/OrBeats-<version>.pkg for a PS4 with GoldHEN
ROOT    := $(abspath ..)
MBEDTLS ?= $(ROOT)/.tools/mbedtls-3.6.8
SDK     ?= $(ROOT)/.tools/openorbis/OpenOrbis/PS4Toolchain
VERSION := $(shell cat ../VERSION)
LEVEL   ?= -O1

CORE    := $(wildcard core/*.cpp) $(wildcard ui/*.cpp)
VENDOR  := third_party/meshoptimizer/simplifier.cpp third_party/meshoptimizer/allocator.cpp third_party/build.c third_party/miniz.c $(wildcard $(MBEDTLS)/library/*.c)
COMMON  := -Icore -Iui -isystem third_party -isystem $(ROOT)/plugin -isystem $(MBEDTLS)/include -DMBEDTLS_CONFIG_FILE='"tls_config.h"' \
           -DAPP_VERSION='"$(VERSION)"' -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES -ffp-contract=off -MD -MP
WARN    := -Wall -Wextra -Wshadow -Wno-missing-field-initializers -Wno-missing-designated-field-initializers

# ---- This computer -------------------------------------------------------------------------------
HOST    := build/host
CHECKS  ?= -fsanitize=address,undefined -fno-omit-frame-pointer
HOSTOBJ := $(patsubst %,$(HOST)/%.o,$(notdir $(CORE) $(wildcard host/*.cpp) $(VENDOR)))
vpath %.cpp core ui host ps4 tests third_party/meshoptimizer
vpath %.c third_party $(MBEDTLS)/library

include ps4/package.mk
.DEFAULT_GOAL := host
host: $(HOST)/orbtool $(HOST)/parallel_test assets
$(HOST)/parallel_test: $(filter-out %/orbtool.cpp.o,$(HOSTOBJ)) $(HOST)/parallel_test.cpp.o
	clang++ $(CHECKS) -o $@ $^ -lpthread
assets: $(ASSETS)  # In one folder, as in the package.
	install -D -m 644 -t build/assets $^
$(HOST)/orbtool: $(HOSTOBJ)
	clang++ $(CHECKS) -o $@ $^ -lpthread
$(HOST)/%.cpp.o: %.cpp Makefile ../VERSION | $(HOST)
	clang++ -std=c++17 -g $(LEVEL) $(CHECKS) $(COMMON) $(WARN) -c -o $@ $<
$(HOST)/%.c.o: %.c Makefile core/tls_config.h | $(HOST)
	clang -g $(LEVEL) $(CHECKS) $(COMMON) -w -c -o $@ $<
$(HOST):
	mkdir -p $@

-include $(wildcard $(HOST)/*.d build/ps4/*.d)
.PHONY: host assets pkg clean
clean:
	rm -rf build
