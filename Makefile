# btsrec - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
#
# btsrec: build per AmigaOS 3 (68020+) e strumenti per il computer.
#   make         compila build/btsrec e build/btsrecGUI
#   make test    test degli strumenti host (non serve la toolchain Amiga)
#   make check   build e tutti i test, anche quello su 68040 emulato (serve qemu)
#   make dist    archivio build/btsrec-VERSIONE.lha
#   make app     build/btsrecVideo.app, l'app per il Mac (solo su macOS)
# La toolchain si puo' cambiare: make GCC=/percorso/m68k-amigaos-gcc

GCC    ?= $(HOME)/amiga-dev/toolchain-amiga6-20261028/bin/m68k-amigaos-gcc
CFLAGS ?= -O1 -noixemul -m68020
WARN   ?= -Wall -Wextra
PYTHON ?= python3

VERSION := 0.7
DATE    := 25.12.2026

BUILD   := build
HEADERS := amiga/include/btsrec.h amiga/include/ahireq.h common/bts2.h common/ring.h common/bytes.h
OBJS    := $(addprefix $(BUILD)/,main.o audio.o video.o clock.o patch.o writer.o hotkey.o bts2.o ring.o \
             stub.o cgx.o)

vpath %.c amiga/src common
vpath %.s amiga/src

# Prova della patch su un 68040 emulato: codice vero, exec.library imitata.
M68K_TEST := $(addprefix $(BUILD)/,m68k_start.o m68k_test.o patch.o stub.o audio.o bts2.o ring.o)

.PHONY: all check test clean amiga-tests dist app

all: $(BUILD)/btsrec $(BUILD)/btsrecGUI

$(BUILD)/btsrec: $(OBJS)
	$(GCC) $(CFLAGS) -o $@ $(OBJS)

$(BUILD)/%.o: %.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -Icommon -c -o $@ $<

$(BUILD)/main.o: WARN += -DVERSION='"$(VERSION)"' -DDATE='"$(DATE)"'

# La finestra MUI. I testi sono scritti in UTF-8, l'Amiga usa ISO 8859-1.
GUI_OBJS := $(addprefix $(BUILD)/gui/,main.o engine.o windows.o area.o logic.o text.o) $(BUILD)/clock.o
$(BUILD)/btsrecGUI: $(GUI_OBJS)
	$(GCC) $(CFLAGS) -o $@ $(GUI_OBJS) -lmui

$(BUILD)/gui/%.o: amiga/gui/%.c amiga/gui/gui.h amiga/gui/logic.h amiga/gui/messages.inc $(HEADERS) Makefile
	@mkdir -p $(BUILD)/gui
	$(GCC) $(CFLAGS) $(WARN) -Wno-pointer-sign -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 \
	  -DVERSION='"$(VERSION)"' -DDATE='"$(DATE)"' -Iamiga/include -Icommon -Iamiga/gui -c -o $@ $<

# Gira per ogni riga di ogni fotogramma.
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

# Programmi per le prove su un Amiga vero (docs/prove-hardware.md).
AMIGA_TESTS := $(addprefix $(BUILD)/,ahistress overpatch movewin synctest walkwin colscreen bigwrite readtest mountinfo)
amiga-tests: $(AMIGA_TESTS)

$(AMIGA_TESTS): $(BUILD)/%: tests/amiga/%.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -o $@ $<

TESTS := $(notdir $(basename $(wildcard tests/test_*.py)))
.PHONY: $(TESTS)

test:
	@$(MAKE) --no-print-directory -k -j4 $(TESTS)

# Un processo per file: indipendenti, quindi insieme.
$(TESTS):
	@PYTHONPATH=host $(PYTHON) -m unittest tests/$@.py

# Prima il programma di prova, anche con -j: senza, test_m68k si salta da solo.
check: all $(BUILD)/test_patch
	@$(MAKE) --no-print-directory test

# Su un Mac anche l'app: test_mac prova il programma compilato, che non deve essere vecchio.
ifneq ($(and $(filter Darwin,$(shell uname)),$(shell command -v swiftc)),)
check: $(BUILD)/mac/$(shell uname -m)
endif

# Se un comando fallisce, il file a meta' non deve sembrare fatto (per esempio l'app non firmata).
.DELETE_ON_ERROR:

# Con il sorgente completo, come chiede la GPL. Fuori riprese, video e appunti privati; i test
# che usano la ripresa in tests/samples si saltano da soli.
PACK   := $(BUILD)/pack
SOURCE := Makefile README.md CHANGELOG.md COPYING amiga common dist docs host mac tests
dist: all
	rm -rf $(PACK) $(BUILD)/btsrec-$(VERSION).lha
	mkdir -p $(PACK)/btsrec/source
	cp $(BUILD)/btsrec $(BUILD)/btsrecGUI COPYING $(PACK)/btsrec/
	find $(SOURCE) -type f ! -name '.*' ! -name '*.pyc' ! -name '*.local.md' ! -name '*.dat' \
	  ! -name '*.mp4' ! -name '*.wav' ! -name '*.lha' | \
	  while read f; do mkdir -p $(PACK)/btsrec/source/`dirname $$f` && cp $$f $(PACK)/btsrec/source/$$f; done
	sed 's/@VERSION@/$(VERSION)/g; s/@DATE@/$(DATE)/g' dist/btsrec.guide > $(PACK)/btsrec/btsrec.guide
	$(PYTHON) dist/mkicon.py guide $(PACK)/btsrec/btsrec.guide.info
	$(PYTHON) dist/mkicon.py tool $(PACK)/btsrec/btsrecGUI.info
	$(PYTHON) dist/mkicon.py drawer $(PACK)/btsrec.info
	$(PYTHON) dist/mklha.py $(BUILD)/btsrec-$(VERSION).lha $(DATE) $(PACK)

# L'app per il Mac, per Apple Silicon e Intel. Firmata solo per questo computer: su un altro Mac
# la prima volta va autorizzata a mano.
APP        := $(BUILD)/btsrecVideo.app
SWIFT      := $(wildcard mac/*.swift)
MAC_ARCHS  := $(BUILD)/mac/arm64 $(BUILD)/mac/x86_64
app: $(APP)/Contents/MacOS/btsrecVideo

$(MAC_ARCHS): $(BUILD)/mac/%: $(SWIFT) Makefile
	@mkdir -p $(BUILD)/mac
	swiftc -O -swift-version 5 -warnings-as-errors -target $*-apple-macos13 -o $@ $(SWIFT)

$(BUILD)/mac/icon.icns: mac/mkicon.py
	$(PYTHON) mac/mkicon.py $(BUILD)/mac/icon.iconset
	iconutil -c icns -o $@ $(BUILD)/mac/icon.iconset

$(APP)/Contents/MacOS/btsrecVideo: $(MAC_ARCHS) $(BUILD)/mac/icon.icns mac/Info.plist
	rm -rf $(APP)
	mkdir -p $(APP)/Contents/MacOS $(APP)/Contents/Resources
	sed 's/@VERSION@/$(VERSION)/g' mac/Info.plist > $(APP)/Contents/Info.plist
	cp $(BUILD)/mac/icon.icns COPYING $(APP)/Contents/Resources/
	lipo -create -output $@ $(MAC_ARCHS)
	codesign --force --sign - $(APP)

clean:
	rm -rf $(BUILD)
