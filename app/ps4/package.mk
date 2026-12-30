# The PS4 program and its installable package.
PS4     := build/ps4
PLUGIN  := $(ROOT)/plugin/orbeats.prx
PS4FLAGS := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -mno-red-zone -ffunction-sections -fdata-sections -O2 -g -march=btver2 \
            -isysroot $(SDK) -isystem $(SDK)/include -D__PS4__ -D_BSD_SOURCE $(COMMON)
PS4OBJ  := $(patsubst %,$(PS4)/%.o,$(notdir $(CORE) ps4/main.cpp ps4/platform_ps4.cpp ps4/startup.cpp ps4/memory.c $(VENDOR)))
ASSETS  := assets/archivo-medium.ttf assets/archivo-bold.ttf assets/header.png assets/splash.png $(PLUGIN) assets/cacert.pem
vpath %.c ps4 third_party $(MBEDTLS)/library

$(PS4)/%.cpp.o: %.cpp Makefile ps4/package.mk ../VERSION | $(PS4)
	clang++ -std=c++17 $(PS4FLAGS) -nostdinc++ -isystem $(SDK)/include/c++/v1 -fno-threadsafe-statics $(WARN) -c -o $@ $<
$(PS4)/%.c.o: %.c Makefile ps4/package.mk core/tls_config.h | $(PS4)
	clang $(PS4FLAGS) -w -c -o $@ $<
$(PS4):
	mkdir -p $@

$(PS4)/orbeats.elf: $(PS4OBJ) ps4/link.ld
	ld.lld -m elf_x86_64 -pie -z max-page-size=0x4000 --no-rosegment --gc-sections --script ps4/link.ld --eh-frame-hdr -Map=$(PS4)/orbeats.map \
	  -L$(SDK)/lib -o $@ $(SDK)/lib/crt1.o $(PS4OBJ) -lc -lc++ -lkernel -lSceSysmodule

$(PLUGIN): $(wildcard $(ROOT)/plugin/src/* $(ROOT)/plugin/include/*)
	$(MAKE) -C $(ROOT)/plugin SDK=$(SDK)
pkg: $(PS4)/orbeats.elf $(ASSETS)
	python3 ps4/package.py --sdk $(SDK) --elf $< --version $(VERSION) --out build/OrBeats-$(VERSION).pkg $(ASSETS)

# tests/compare_builds.sh and tests/run_ps4_program.cpp
$(PS4)/convert_all.elf $(PS4)/install_package.elf: $(PS4)/%.elf: $(filter-out $(PS4)/main.cpp.o,$(PS4OBJ)) $(PS4)/%.cpp.o ps4/link.ld
	ld.lld -m elf_x86_64 -pie -z max-page-size=0x4000 --no-rosegment --gc-sections --script ps4/link.ld --eh-frame-hdr \
	  -L$(SDK)/lib -o $@ $(SDK)/lib/crt1.o $(filter %.o,$^) -lc -lc++ -lkernel -lSceSysmodule
$(HOST)/convert_all: $(filter-out %/orbtool.cpp.o,$(HOSTOBJ)) $(HOST)/convert_all.cpp.o
	clang++ $(CHECKS) -o $@ $^ -lpthread
build/run_ps4_program: tests/run_ps4_program.cpp
	clang++ -std=c++17 -O1 -g -Wall -Wno-c99-designator -o $@ $< -lpthread -ldl
