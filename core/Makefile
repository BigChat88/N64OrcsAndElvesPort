# Orcs & Elves I and II for the Nintendo 64. Needs libdragon (preview branch): N64_INST.
# GAME=oe1 (the first game) or GAME=oe2 (the second).
GAME ?= oe1
ifeq ($(GAME),oe2)
BUILD_DIR ?= build_oe2
else
BUILD_DIR ?= build
endif
include $(N64_INST)/include/n64.mk

N64_ROM_SAVETYPE = sram256k

# The view is drawn by these three files. Linked next to each other they share the
# 16 KB instruction cache instead of evicting one another.
HOT = src/engine/$(GAME)/render.c src/engine/$(GAME)/render_span.c src/engine/$(GAME)/render_sprite.c
SRC = $(HOT) $(filter-out $(HOT),$(wildcard src/engine/$(GAME)/*.c)) src/engine/moddata.c $(wildcard src/port/*.c)
OBJS = $(SRC:%.c=$(BUILD_DIR)/%.o) $(BUILD_DIR)/src/port/rsp_blit565.o

# int32_t is "long" here and "int" upstream, and the engine mixes
# both through pointers: allow it, and keep the optimizer from assuming they never alias.
# -fwrapv, -funsigned-char: the engine is reconstructed ARM code (see upstream).
CFLAGS += -Isrc/port -Isrc/engine -Isrc/engine/$(GAME) -Isrc/third_party \
          $(if $(filter oe2,$(GAME)),-DGAME_OE2=1,-DGAME_OE1=1) -DOE_N64 -DOE_STANDALONE_BRIDGE -fwrapv -funsigned-char
$(filter $(BUILD_DIR)/src/engine/%,$(OBJS)): CFLAGS += -w -Wno-error=incompatible-pointer-types -fno-strict-aliasing
$(BUILD_DIR)/src/port/n64_bar.o: CFLAGS += -Wno-unused-function

# The ROM itself is packed by ../app/build_rom.py from the user's own game files.
all: engine
.PHONY: all engine test selftest clean

# make SCRIPT=1 BUILD_DIR=build_script engine: scripted test build, see main.c
# (pack it with build_rom.py --engine-dir core/build_script --script FILE).
ifneq ($(SCRIPT),)
CFLAGS += -DOE_SCRIPT
endif

# Engine-only build: build/$(GAME).elf.stripped + build/$(GAME).elf.sym, without any
# game data. n64.mk sets the N64 toolchain only for %.z64 targets, so the same
# assignments are repeated here.
engine: CC=$(N64_CC)
engine: CXX=$(N64_CXX)
engine: AS=$(N64_AS)
engine: LD=$(N64_LD)
engine: CFLAGS+=$(N64_CFLAGS)
engine: CXXFLAGS+=$(N64_CXXFLAGS)
engine: ASFLAGS+=$(N64_ASFLAGS)
engine: RSPASFLAGS+=$(N64_RSPASFLAGS)
engine: LDFLAGS+=$(N64_LDFLAGS)
engine: $(BUILD_DIR)/$(GAME).elf.stripped $(BUILD_DIR)/$(GAME).elf.sym

$(BUILD_DIR)/$(GAME).elf: $(OBJS)

$(BUILD_DIR)/$(GAME).elf.sym: $(BUILD_DIR)/$(GAME).elf
	$(N64_SYM) $< $@

$(BUILD_DIR)/$(GAME).elf.stripped: $(BUILD_DIR)/$(GAME).elf
	cp $< $@
	$(N64_STRIP) -s $@
	$(N64_ELFCOMPRESS) -o $(dir $@) -c $(N64_ROM_ELFCOMPRESS) $@

# Port-layer test ROM with synthetic data (no game files needed).
selftest: selftest.z64
$(BUILD_DIR)/selftest.dfs: tests/make_bar.py tests/make_wav.py
	@mkdir -p $(BUILD_DIR)/stfs/snd $(BUILD_DIR)/stwav
	python3 tests/make_bar.py $(BUILD_DIR)/stfs/test.bar
	python3 tests/make_wav.py $(BUILD_DIR)/stwav/1.wav
	$(N64_AUDIOCONV) --wav-compress 1 -o $(BUILD_DIR)/stfs/snd $(BUILD_DIR)/stwav/1.wav
	cp -r ../app/vendor/fs/intro $(BUILD_DIR)/stfs/
	$(N64_MKDFS) $@ $(BUILD_DIR)/stfs
$(BUILD_DIR)/selftest.elf: $(filter-out $(BUILD_DIR)/src/port/main.o,$(OBJS)) $(BUILD_DIR)/tests/selftest_main.o
selftest.z64: N64_ROM_TITLE = "O&E self-test"
selftest.z64: $(BUILD_DIR)/selftest.dfs

test:
	sh tests/run.sh

clean:
	rm -rf $(BUILD_DIR) *.z64

-include $(OBJS:.o=.d)
