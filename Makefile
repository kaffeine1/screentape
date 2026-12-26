# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ScreenTape: build for AmigaOS 3 (68020+) and tools for the computer.
#   make         compiles build/screentape-rec, build/screentape-mp4 and build/ScreenTape
#   make test    tests of the host tools (the Amiga toolchain is not needed)
#   make check   build and all the tests, also the one on an emulated 68040 (needs qemu)
#   make dist    archive build/ScreenTape-VERSION.lha
#   make app     build/ScreenTapeVideo.app, the app for the Mac (only on macOS)
# The toolchain can be changed: make GCC=/path/m68k-amigaos-gcc

GCC    ?= $(HOME)/amiga-dev/toolchain-amiga6-20261028/bin/m68k-amigaos-gcc
# -fbbb=- turns off the optimisations that this version of GCC (6.5.0b) adds: we have seen one of them
# lose the result of a function (docs/architecture.md). Another GCC does not know the option.
SAFE   ?= -fbbb=-
CFLAGS ?= -O1 -noixemul -m68020 $(SAFE)
WARN   ?= -Wall -Wextra
PYTHON ?= python3

VERSION := 0.12
DATE    := 26.12.2026

BUILD   := build
HEADERS := amiga/include/screentape.h amiga/include/ahireq.h common/bts2.h common/ring.h common/bytes.h
OBJS    := $(addprefix $(BUILD)/,main.o audio.o video.o clock.o patch.o writer.o hotkey.o bts2.o ring.o \
             stub.o cgx.o)

vpath %.c amiga/src common
vpath %.s amiga/src

# Test of the patch on an emulated 68040: real code, imitated exec.library.
M68K_TEST := $(addprefix $(BUILD)/,m68k_start.o m68k_test.o patch.o stub.o audio.o bts2.o ring.o)

.PHONY: all check test clean amiga-tests dist aminet app catalogs

all: $(BUILD)/screentape-rec $(BUILD)/screentape-mp4 $(BUILD)/ScreenTape catalogs

$(BUILD)/screentape-rec: $(OBJS)
	$(GCC) $(CFLAGS) -o $@ $(OBJS)

# The MP4 video. The parts in minih264 and vo-aacenc are not ours (mp4/README.md). The same code,
# without main.c and io_amiga.c, also runs on the computer: build/host/screentape-mp4, for test_mp4.
AAC       := $(wildcard mp4/vo-aacenc/aacenc/src/*.c mp4/vo-aacenc/aacenc/basic_op/*.c) mp4/vo-aacenc/common/cmnMemory.c
MP4_SRC   := $(addprefix mp4/,recording.c segments.c mix.c h264.c aac.c container.c movie.c)
MP4_INC   := -Imp4 -Icommon -Iamiga/include $(addprefix -Imp4/vo-aacenc/,common/include aacenc/inc aacenc/basic_op)
MP4_DEP   := $(wildcard mp4/*.h mp4/*/*.h mp4/vo-aacenc/*/*/*.h) common/bytes.h common/bts2.h amiga/include/progress.h Makefile
MP4_FLAGS ?= -O2 -noixemul -m68020-60 $(SAFE)
MP4_OBJS  := $(patsubst %.c,$(BUILD)/%.o,$(MP4_SRC) mp4/main.c mp4/io_amiga.c $(AAC))
HOST_OBJS := $(patsubst %.c,$(BUILD)/host/%.o,$(MP4_SRC) mp4/play.c mp4/io_host.c $(AAC))

$(BUILD)/screentape-mp4: $(MP4_OBJS)
	$(GCC) $(MP4_FLAGS) -o $@ $(MP4_OBJS) -lm

$(BUILD)/mp4/%.o: mp4/%.c $(MP4_DEP)
	@mkdir -p $(@D)
	$(GCC) $(MP4_FLAGS) $(if $(filter mp4/vo-aacenc/% mp4/h264.c,$<),-w -D__unused=,$(WARN)) -DNDEBUG \
	  -DVERSION='"$(VERSION)"' -DDATE='"$(DATE)"' $(MP4_INC) -c -o $@ $<

# With the checks of the compiler: a memory access out of bounds stops the test.
HOST_CFLAGS ?= -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined
$(BUILD)/host/screentape-mp4: $(HOST_OBJS)
	$(CC) $(HOST_CFLAGS) -o $@ $(HOST_OBJS)

$(BUILD)/host/mp4/%.o: mp4/%.c $(MP4_DEP)
	@mkdir -p $(@D)
	$(CC) $(HOST_CFLAGS) $(if $(filter mp4/vo-aacenc/% mp4/h264.c,$<),-w -fno-sanitize=undefined -fwrapv,$(WARN)) $(MP4_INC) -c -o $@ $<

# (The general rule comes after: make 3.81 takes the first one that fits.)
$(BUILD)/%.o: %.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -Icommon -c -o $@ $<

$(BUILD)/main.o: WARN += -DVERSION='"$(VERSION)"' -DDATE='"$(DATE)"'

# The texts of the window: English goes into the program, the other languages into catalogs of
# locale.library.
CD       := catalogs/ScreenTape.cd
CT       := $(wildcard catalogs/*.ct)
CATALOGS := $(BUILD)/Catalogs
catalogs: $(CATALOGS)/.done
$(CATALOGS)/.done: $(CD) $(CT) dist/mkcat.py Makefile
	rm -rf $(CATALOGS)
	$(PYTHON) dist/mkcat.py catalogs $(CD) $(VERSION) $(DATE) $(CATALOGS) $(CT)
	touch $@

$(BUILD)/gui/texts.h: $(CD) dist/mkcat.py Makefile
	@mkdir -p $(BUILD)/gui
	$(PYTHON) dist/mkcat.py header $(CD) $(VERSION) $@

# The MUI window, with the player, which reads the recordings like screentape-mp4.
GUI_OBJS := $(addprefix $(BUILD)/gui/,main.o engine.o windows.o area.o logic.o text.o player.o open.o) \
            $(BUILD)/clock.o $(BUILD)/cgx.o $(addprefix $(BUILD)/mp4/,play.o recording.o segments.o mix.o io_amiga.o)
$(BUILD)/ScreenTape: $(GUI_OBJS)
	$(GCC) $(CFLAGS) -o $@ $(GUI_OBJS) -lmui -lm

$(BUILD)/gui/%.o: amiga/gui/%.c amiga/gui/gui.h amiga/gui/logic.h $(BUILD)/gui/texts.h amiga/include/progress.h $(wildcard mp4/*.h) $(HEADERS) Makefile
	@mkdir -p $(BUILD)/gui
	$(GCC) $(CFLAGS) $(WARN) -Wno-pointer-sign \
	  -DVERSION='"$(VERSION)"' -DDATE='"$(DATE)"' -Iamiga/include -Icommon -Imp4 -Iamiga/gui -I$(BUILD)/gui -c -o $@ $<

# Runs for every row of every frame.
$(BUILD)/bts2.o: CFLAGS := $(subst -O1,-O2,$(CFLAGS))

$(BUILD)/%.o: %.s Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) -c -o $@ $<

$(BUILD)/m68k_start.o: tests/m68k/start.s Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) -c -o $@ $<

$(BUILD)/m68k_test.o: tests/m68k/test_patch.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -Icommon -c -o $@ $<

$(BUILD)/test_patch: $(M68K_TEST)
	$(GCC) $(CFLAGS) -nostartfiles -o $@ $(M68K_TEST)

# Programs for the tests on a real Amiga (docs/hardware-tests.md).
AMIGA_TESTS := $(addprefix $(BUILD)/,ahistress overpatch movewin synctest walkwin colscreen bigwrite readtest mountinfo)
amiga-tests: $(AMIGA_TESTS)

$(AMIGA_TESTS): $(BUILD)/%: tests/amiga/%.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -o $@ $<

TESTS := $(notdir $(basename $(wildcard tests/test_*.py)))
.PHONY: $(TESTS)

test:
	@$(MAKE) --no-print-directory -k -j4 $(TESTS)

# One process per file: independent, so all together.
$(TESTS):
	@PYTHONPATH=host $(PYTHON) -m unittest tests/$@.py

# First the test program, also with -j: without it test_m68k skips itself.
check: all $(BUILD)/test_patch $(BUILD)/host/screentape-mp4
	@$(MAKE) --no-print-directory test

# On a Mac the app too: test_mac tests the compiled program, which must not be old.
ifneq ($(and $(filter Darwin,$(shell uname)),$(shell command -v swiftc)),)
check: $(BUILD)/mac/$(shell uname -m)
endif

# If a command fails, the half made file must not look finished (for example the unsigned app).
.DELETE_ON_ERROR:

# With the complete source, as the GPL asks. Without recordings, videos and private notes; the tests
# that use the recording in tests/samples skip themselves.
PACK   := $(BUILD)/pack
NOTES  := docs/analisi.md docs/disco-maxtransfer.md
SOURCE := Makefile README.md README.it.md CHANGELOG.md COPYING amiga catalogs common dist docs host mac mp4 tests
dist: all
	rm -rf $(PACK) $(BUILD)/ScreenTape-$(VERSION).lha
	mkdir -p $(PACK)/ScreenTape/source
	cp -R $(CATALOGS) $(PACK)/ScreenTape/Catalogs
	rm $(PACK)/ScreenTape/Catalogs/.done
	cp $(BUILD)/screentape-rec $(BUILD)/screentape-mp4 $(BUILD)/ScreenTape COPYING $(PACK)/ScreenTape/
	find $(SOURCE) -type f ! -name '.*' ! -name '*.pyc' ! -name '*.local.md' ! -name '*.dat' $(NOTES:%=! -path %) \
	  ! -name '*.mp4' ! -name '*.wav' ! -name '*.lha' | \
	  while read f; do mkdir -p $(PACK)/ScreenTape/source/`dirname $$f` && cp $$f $(PACK)/ScreenTape/source/$$f; done
	sed 's/@VERSION@/$(VERSION)/g; s/@DATE@/$(DATE)/g' dist/ScreenTape.guide > $(PACK)/ScreenTape/ScreenTape.guide
	$(PYTHON) dist/mkicon.py guide $(PACK)/ScreenTape/ScreenTape.guide.info
	$(PYTHON) dist/mkicon.py tool $(PACK)/ScreenTape/ScreenTape.info
	$(PYTHON) dist/mkicon.py drawer $(PACK)/ScreenTape.info
	$(PYTHON) dist/mklha.py $(BUILD)/ScreenTape-$(VERSION).lha $(DATE) $(PACK)

# The two files to upload to Aminet, which does not want the version in the name.
AMINET := $(BUILD)/aminet
aminet: dist
	rm -rf $(AMINET)
	mkdir -p $(AMINET)
	cp $(BUILD)/ScreenTape-$(VERSION).lha $(AMINET)/ScreenTape.lha
	sed 's/@VERSION@/$(VERSION)/' dist/ScreenTape.readme > $(AMINET)/ScreenTape.readme

# The app for the Mac, for Apple Silicon and Intel. Signed only for this computer: on another Mac
# it must be allowed by hand the first time.
APP        := $(BUILD)/ScreenTapeVideo.app
SWIFT      := $(wildcard mac/*.swift)
MAC_ARCHS  := $(BUILD)/mac/arm64 $(BUILD)/mac/x86_64
app: $(APP)/Contents/MacOS/ScreenTapeVideo

$(MAC_ARCHS): $(BUILD)/mac/%: $(SWIFT) Makefile
	@mkdir -p $(BUILD)/mac
	swiftc -O -swift-version 5 -warnings-as-errors -target $*-apple-macos13 -o $@ $(SWIFT)

$(BUILD)/mac/icon.icns: mac/mkicon.py
	$(PYTHON) mac/mkicon.py $(BUILD)/mac/icon.iconset
	iconutil -c icns -o $@ $(BUILD)/mac/icon.iconset

$(APP)/Contents/MacOS/ScreenTapeVideo: $(MAC_ARCHS) $(BUILD)/mac/icon.icns mac/Info.plist
	rm -rf $(APP)
	mkdir -p $(APP)/Contents/MacOS $(APP)/Contents/Resources
	sed 's/@VERSION@/$(VERSION)/g' mac/Info.plist > $(APP)/Contents/Info.plist
	cp $(BUILD)/mac/icon.icns COPYING $(APP)/Contents/Resources/
	lipo -create -output $@ $(MAC_ARCHS)
	codesign --force --sign - $(APP)

clean:
	rm -rf $(BUILD)
