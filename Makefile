# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ScreenTape: build for AmigaOS 3 (68020+) and tools for the computer.
#   make         compiles build/screentape-rec, build/screentape-mp4 and build/ScreenTape
#   make test    tests of the host tools (the Amiga toolchain is not needed)
#   make check   build and all the tests, also the one on an emulated 68040 (needs qemu)
#   make dist    archive build/ScreenTape-VERSION.lha
#   make aminet      build/aminet, the archive and the readme for Aminet
#   make os4         the three programs for AmigaOS 4, in build/os4 (see below)
#   make aminet-os4  build/aminet-os4, the archive and the readme of the AmigaOS 4 version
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
HEADERS := amiga/include/screentape.h amiga/include/cgx.h amiga/include/system.h amiga/include/ahireq.h common/bts2.h common/ring.h common/bytes.h
OBJS    := $(addprefix $(BUILD)/,main.o audio.o video.o clock.o patch.o writer.o hotkey.o bts2.o ring.o \
             stub.o cgx.o)

vpath %.c amiga/src common
vpath %.s amiga/src

# Test of the patch on an emulated 68040: real code, imitated exec.library.
M68K_TEST := $(addprefix $(BUILD)/,m68k_start.o m68k_test.o patch.o stub.o audio.o bts2.o ring.o)

.PHONY: all check test clean amiga-tests dist aminet aminet-os4 app catalogs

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

# The window, with the player, which reads the recordings like screentape-mp4. What is seen is in view.c
# and pview.c: here those of MUI, on AmigaOS 4 those of ReAction.
GUI_SRC  := control engine windows area logic text player open
GUI_HDR  := $(wildcard amiga/gui/*.h amiga/gui/*/*.h) $(BUILD)/gui/texts.h
GUI_OBJS := $(patsubst %,$(BUILD)/gui/%.o,$(GUI_SRC) mui/view mui/pview) \
            $(BUILD)/clock.o $(BUILD)/cgx.o $(addprefix $(BUILD)/mp4/,play.o recording.o segments.o mix.o io_amiga.o)
$(BUILD)/ScreenTape: $(GUI_OBJS)
	$(GCC) $(CFLAGS) -o $@ $(GUI_OBJS) -lmui -lm

$(BUILD)/gui/%.o: amiga/gui/%.c $(GUI_HDR) amiga/include/progress.h $(wildcard mp4/*.h) $(HEADERS) Makefile
	@mkdir -p $(@D)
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
# The guide and the readme are one file for all systems: lines that begin with @OS3 or @OS4 are only for
# that one.
text   = sed '/^@OS[^$(1)] /d; s/^@OS$(1) //; s/@VERSION@/$(VERSION)/g; s/@DATE@/$(DATE)/g'
# $(1): 3 or 4, $(2): where the programs are, $(3): the drawer to fill, $(4): the icon of the program
define pack
	rm -rf $(3)
	mkdir -p $(3)/ScreenTape/source
	cp -R $(CATALOGS) $(3)/ScreenTape/Catalogs
	rm $(3)/ScreenTape/Catalogs/.done
	cp $(2)/screentape-rec $(2)/screentape-mp4 $(2)/ScreenTape COPYING $(3)/ScreenTape/
	find $(SOURCE) -type f ! -name '.*' ! -name '*.pyc' ! -name '*.local.md' ! -name '*.dat' $(NOTES:%=! -path %) \
	  ! -name '*.mp4' ! -name '*.wav' ! -name '*.lha' | \
	  while read f; do mkdir -p $(3)/ScreenTape/source/`dirname $$f` && cp $$f $(3)/ScreenTape/source/$$f; done
	$(call text,$(1)) dist/ScreenTape.guide > $(3)/ScreenTape/ScreenTape.guide
	$(PYTHON) dist/mkicon.py guide $(3)/ScreenTape/ScreenTape.guide.info
	$(PYTHON) dist/mkicon.py $(4) $(3)/ScreenTape/ScreenTape.info
	$(PYTHON) dist/mkicon.py drawer $(3)/ScreenTape.info
endef
dist: all
	$(call pack,3,$(BUILD),$(PACK),tool)
	rm -f $(BUILD)/ScreenTape-$(VERSION).lha
	$(PYTHON) dist/mklha.py $(BUILD)/ScreenTape-$(VERSION).lha $(DATE) $(PACK)

# The two files to upload to Aminet, which does not want the version in the name.
AMINET := $(BUILD)/aminet
aminet: dist
	rm -rf $(AMINET)
	mkdir -p $(AMINET)
	cp $(BUILD)/ScreenTape-$(VERSION).lha $(AMINET)/ScreenTape.lha
	$(call text,3) dist/ScreenTape.readme > $(AMINET)/ScreenTape.readme

# The same two files for AmigaOS 4.
aminet-os4: os4 $(CATALOGS)/.done
	$(call pack,4,$(OS4),$(BUILD)/pack-os4,tool-os4)
	rm -rf $(AMINET)-os4
	mkdir -p $(AMINET)-os4
	$(PYTHON) dist/mklha.py $(AMINET)-os4/ScreenTape-OS4.lha $(DATE) $(BUILD)/pack-os4
	$(call text,4) dist/ScreenTape.readme > $(AMINET)-os4/ScreenTape-OS4.readme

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

# AmigaOS 4.1 (PowerPC): make os4. The compiler is in a container, which has its own make too: from
# outside we call that one, with this same Makefile, without network and with the sources read only.
# With a ppc-amigaos-gcc in the PATH the container is not needed.
OS4_MORE  := amiga/src/patch amiga/src/stub_os4 amiga/src/video amiga/os4/cgx
OS4       := $(BUILD)/os4
OS4CC     ?= ppc-amigaos-gcc
OS4IMAGE  ?= walkero/amigagccondocker:os4-gcc11
# Plain 32 bit PowerPC, without AltiVec or instructions of a single model: 440, 460, 603e, 7447, e5500.
OS4FLAGS  ?= -O2 -mcpu=powerpc -mcrt=newlib
# os4.h makes the calls written for AmigaOS 3 compile. Without -ffp-contract=off the floating point
# results are rounded in another way, and the video would no longer be the same byte for byte.
OS4SYS    := -include amiga/os4/os4.h -Wno-pointer-sign -Wno-deprecated-declarations
OS4_REC   := $(addprefix $(OS4)/,$(addsuffix .o,$(addprefix amiga/src/,main audio clock writer hotkey) \
               amiga/os4/disk common/bts2 common/ring $(OS4_MORE)))
OS4_MP4   := $(patsubst %.c,$(OS4)/%.o,$(MP4_SRC) mp4/main.c mp4/io_amiga.c $(AAC))
OS4_GUI   := $(patsubst %,$(OS4)/%.o,$(addprefix amiga/gui/,$(GUI_SRC)) amiga/os4/view amiga/os4/pview \
               amiga/src/clock amiga/os4/cgx $(addprefix mp4/,play recording segments mix io_amiga))
OS4_BIN   := $(OS4)/screentape-rec $(OS4)/screentape-mp4 $(OS4)/ScreenTape

.PHONY: os4 os4-tests
ifneq ($(shell command -v $(OS4CC) 2>/dev/null),)
os4: $(OS4_BIN)

$(OS4)/screentape-rec: $(OS4_REC)
	$(OS4CC) $(OS4FLAGS) -o $@ $(OS4_REC) -lauto

$(OS4)/screentape-mp4: $(OS4_MP4)
	$(OS4CC) $(OS4FLAGS) -o $@ $(OS4_MP4) -lm

$(OS4)/ScreenTape: $(OS4_GUI)
	$(OS4CC) $(OS4FLAGS) -o $@ $(OS4_GUI) -lauto -lm

# For the tests on OS4: the programs of tests/os4 and those of tests/amiga that do not touch the 68k
# table.
OS4_TESTS := $(addprefix $(OS4)/tests/,probe screentest disktest lagtest runseg overpatch ahistress movewin walkwin synctest)
OS4T       = $(OS4CC) $(OS4FLAGS) $(WARN) -Iamiga/os4 -Iamiga/include -Icommon
os4-tests: $(OS4_TESTS)
$(OS4)/tests/probe: tests/os4/probe.c $(addprefix $(OS4)/,amiga/src/patch.o amiga/src/stub_os4.o amiga/src/clock.o)
$(OS4)/tests/screentest: tests/os4/screentest.c $(OS4)/amiga/os4/cgx.o
$(OS4)/tests/disktest: tests/os4/disktest.c $(addprefix $(OS4)/,amiga/src/writer.o amiga/os4/disk.o amiga/src/clock.o common/ring.o)
$(OS4)/tests/%: tests/os4/%.c
	@mkdir -p $(@D)
	$(OS4T) $(OS4SYS) -o $@ $(filter %.c %.o,$^) -lauto
$(OS4)/tests/%: tests/amiga/%.c
	@mkdir -p $(@D)
	$(OS4T) $(OS4SYS) -o $@ $< -lauto

$(OS4)/%.o: %.S
	@mkdir -p $(@D)
	$(OS4CC) $(OS4FLAGS) -c -o $@ $<

$(OS4_GUI): $(GUI_HDR) amiga/os4/app.h

$(sort $(filter-out %/stub_os4.o,$(OS4_REC)) $(OS4_MP4) $(OS4_GUI)): $(OS4)/%.o: %.c $(MP4_DEP) $(HEADERS) amiga/os4/os4.h
	@mkdir -p $(@D)
	$(OS4CC) $(OS4FLAGS) -ffp-contract=off -DNDEBUG -Iamiga/os4 -Iamiga/gui -I$(BUILD)/gui $(MP4_INC) \
	  $(if $(filter mp4/vo-aacenc/% mp4/h264.c,$<),-w -D__unused= -fwrapv -fno-strict-aliasing,$(WARN)) \
	  $(if $(filter amiga/% common/ring.c mp4/main.c mp4/io_amiga.c,$<),$(OS4SYS)) \
	  -DVERSION='"$(VERSION)"' -DDATE='"$(DATE)"' -c -o $@ $<
else
# Twice: under emulation the compiler sometimes crashes for no reason.
OS4RUN = docker run --rm --platform linux/amd64 --network none -v "$(CURDIR)":/opt/code:ro \
           -v "$(CURDIR)/$(OS4)":/opt/code/$(OS4) -w /opt/code $(OS4IMAGE) make --no-print-directory
os4: $(BUILD)/gui/texts.h $(OS4)/ScreenTape.info
	@mkdir -p $(OS4)
	$(OS4RUN) -k -j4 os4 || $(OS4RUN) os4
$(OS4)/ScreenTape.info: dist/mkicon.py
	@mkdir -p $(OS4)
	$(PYTHON) dist/mkicon.py tool-os4 $@
os4-tests: os4
	$(OS4RUN) -k -j4 os4-tests || $(OS4RUN) os4-tests
endif
