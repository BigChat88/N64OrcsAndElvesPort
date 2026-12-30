# Orcs & Elves for the Nintendo 64. Needs libdragon (preview branch): N64_INST.
BUILD_DIR ?= build
include $(N64_INST)/include/n64.mk

N64_ROM_TITLE = "Orcs & Elves"
N64_ROM_SAVETYPE = sram256k

SRC = $(wildcard src/engine/oe1/*.c) src/engine/moddata.c $(wildcard src/port/*.c)
OBJS = $(SRC:%.c=$(BUILD_DIR)/%.o)

# int32_t is "long" here and "int" upstream, and the engine mixes
# both through pointers: allow it, and keep the optimizer from assuming they never alias.
# -fwrapv, -funsigned-char: the engine is reconstructed ARM code (see upstream).
CFLAGS += -Isrc/port -Isrc/engine -Isrc/engine/oe1 -Isrc/third_party \
          -DGAME_OE1=1 -DOE_N64 -DOE_STANDALONE_BRIDGE -fwrapv -funsigned-char
$(filter $(BUILD_DIR)/src/engine/%,$(OBJS)): CFLAGS += -w -Wno-error=incompatible-pointer-types -fno-strict-aliasing
$(BUILD_DIR)/src/port/n64_bar.o: CFLAGS += -Wno-unused-function

all: oe1.z64

# make SCRIPT=file BUILD_DIR=build-script: scripted test build, see main.c.
ifneq ($(SCRIPT),)
CFLAGS += -DOE_SCRIPT
endif

# With the user's own game files in data/, tools/prepare_data.py checks them and
# fills filesystem/. Without them the ROM still builds, and says what is missing.
GAME = $(wildcard data/orcsandelves.bar data/orcsandelves.mod)
STAMP = $(BUILD_DIR)/data.stamp

$(BUILD_DIR)/pmd2wav: tools/pmd2wav.c src/engine/pmd.c src/engine/qcelp.c
	@mkdir -p $(dir $@)
	$(HOSTCC) -O2 -w -Isrc/engine -o $@ $^ -lm
HOSTCC ?= cc

$(STAMP): $(GAME) $(SCRIPT) tools/prepare_data.py $(BUILD_DIR)/pmd2wav
	@mkdir -p filesystem $(BUILD_DIR)/wav
	python3 tools/prepare_data.py data filesystem $(BUILD_DIR)
	@if ls $(BUILD_DIR)/wav/*.wav >/dev/null 2>&1; then \
	  mkdir -p filesystem/snd && $(N64_AUDIOCONV) --wav-compress 1 -o filesystem/snd $(BUILD_DIR)/wav; fi
	@rm -f filesystem/script.txt; if [ -n "$(SCRIPT)" ]; then cp $(SCRIPT) filesystem/script.txt; fi
	@touch $@

$(BUILD_DIR)/oe1.dfs: $(STAMP)
$(BUILD_DIR)/oe1.elf: $(OBJS)
oe1.z64: $(BUILD_DIR)/oe1.dfs

# Port-layer test ROM with synthetic data (no game files needed).
selftest: selftest.z64
$(BUILD_DIR)/selftest.dfs: tests/make_bar.py tests/make_wav.py
	@mkdir -p $(BUILD_DIR)/stfs/snd $(BUILD_DIR)/stwav
	python3 tests/make_bar.py $(BUILD_DIR)/stfs/test.bar
	python3 tests/make_wav.py $(BUILD_DIR)/stwav/1.wav
	$(N64_AUDIOCONV) --wav-compress 1 -o $(BUILD_DIR)/stfs/snd $(BUILD_DIR)/stwav/1.wav
	$(N64_MKDFS) $@ $(BUILD_DIR)/stfs
$(BUILD_DIR)/selftest.elf: $(filter-out $(BUILD_DIR)/src/port/main.o,$(OBJS)) $(BUILD_DIR)/tests/selftest_main.o
selftest.z64: N64_ROM_TITLE = "O&E self-test"
selftest.z64: $(BUILD_DIR)/selftest.dfs

test:
	sh tests/run.sh

clean:
	rm -rf $(BUILD_DIR) filesystem *.z64

.PHONY: all test selftest clean
-include $(OBJS:.o=.d)
