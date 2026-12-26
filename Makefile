# ScreenTape - Copyright (C) 2026 Michele Dipace
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ScreenTape: build per AmigaOS 3 (68020+) e strumenti per il computer.
#   make         compila build/screentape-rec, build/screentape-mp4 e build/ScreenTape
#   make test    test degli strumenti host (non serve la toolchain Amiga)
#   make check   build e tutti i test, anche quello su 68040 emulato (serve qemu)
#   make dist    archivio build/ScreenTape-VERSIONE.lha
#   make app     build/ScreenTapeVideo.app, l'app per il Mac (solo su macOS)
# La toolchain si puo' cambiare: make GCC=/percorso/m68k-amigaos-gcc

GCC    ?= $(HOME)/amiga-dev/toolchain-amiga6-20261028/bin/m68k-amigaos-gcc
# -fbbb=- spegne le ottimizzazioni che questa versione di GCC (6.5.0b) aggiunge: ne abbiamo vista una
# perdere il risultato di una funzione (docs/architettura.md). Un altro GCC non conosce l'opzione.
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

# Prova della patch su un 68040 emulato: codice vero, exec.library imitata.
M68K_TEST := $(addprefix $(BUILD)/,m68k_start.o m68k_test.o patch.o stub.o audio.o bts2.o ring.o)

.PHONY: all check test clean amiga-tests dist aminet app catalogs

all: $(BUILD)/screentape-rec $(BUILD)/screentape-mp4 $(BUILD)/ScreenTape catalogs

$(BUILD)/screentape-rec: $(OBJS)
	$(GCC) $(CFLAGS) -o $@ $(OBJS)

# Il video MP4. Le parti in minih264 e vo-aacenc non sono nostre (mp4/README.md). Lo stesso codice,
# senza main.c e io_amiga.c, gira anche sul computer: build/host/screentape-mp4, per test_mp4.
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

# Con i controlli del compilatore: un accesso fuori posto ferma il test.
HOST_CFLAGS ?= -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined
$(BUILD)/host/screentape-mp4: $(HOST_OBJS)
	$(CC) $(HOST_CFLAGS) -o $@ $(HOST_OBJS)

$(BUILD)/host/mp4/%.o: mp4/%.c $(MP4_DEP)
	@mkdir -p $(@D)
	$(CC) $(HOST_CFLAGS) $(if $(filter mp4/vo-aacenc/% mp4/h264.c,$<),-w -fno-sanitize=undefined -fwrapv,$(WARN)) $(MP4_INC) -c -o $@ $<

# (La regola generale viene dopo: make 3.81 prende la prima che va bene.)
$(BUILD)/%.o: %.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -Icommon -c -o $@ $<

$(BUILD)/main.o: WARN += -DVERSION='"$(VERSION)"' -DDATE='"$(DATE)"'

# I testi della finestra: l'inglese va nel programma, le altre lingue in cataloghi di locale.library.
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

# La finestra, con il lettore, che legge le riprese come screentape-mp4. Quello che si vede sta in view.c e
# pview.c: qui quelli di MUI, su AmigaOS 4 quelli di ReAction.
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
check: all $(BUILD)/test_patch $(BUILD)/host/screentape-mp4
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

# I due file da caricare su Aminet, che non vuole la versione nel nome.
AMINET := $(BUILD)/aminet
aminet: dist
	rm -rf $(AMINET)
	mkdir -p $(AMINET)
	cp $(BUILD)/ScreenTape-$(VERSION).lha $(AMINET)/ScreenTape.lha
	sed 's/@VERSION@/$(VERSION)/' dist/ScreenTape.readme > $(AMINET)/ScreenTape.readme

# L'app per il Mac, per Apple Silicon e Intel. Firmata solo per questo computer: su un altro Mac
# la prima volta va autorizzata a mano.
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

# AmigaOS 4.1 (PowerPC): make os4. Il compilatore sta in un container, che ha anche il suo make: da
# fuori si chiama lui, con questo stesso Makefile, senza rete e con i sorgenti in sola lettura.
# Con un ppc-amigaos-gcc nel PATH il container non serve.
OS4_MORE  := amiga/src/patch amiga/src/stub_os4 amiga/src/video amiga/os4/cgx
OS4       := $(BUILD)/os4
OS4CC     ?= ppc-amigaos-gcc
OS4IMAGE  ?= walkero/amigagccondocker:os4-gcc11
# PowerPC a 32 bit e basta, senza AltiVec ne' istruzioni di un solo modello: 440, 460, 603e, 7447, e5500.
OS4FLAGS  ?= -O2 -mcpu=powerpc -mcrt=newlib
# os4.h fa compilare le chiamate scritte per AmigaOS 3. Senza -ffp-contract=off i conti con la virgola
# si arrotondano in un altro modo, e il video non sarebbe piu' uguale byte per byte.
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

# Per le prove su OS4: i programmi di tests/os4 e quelli di tests/amiga che non toccano la tabella 68k.
OS4_TESTS := $(addprefix $(OS4)/tests/,probe screentest disktest runseg overpatch ahistress movewin walkwin synctest)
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
# Due volte: sotto emulazione ogni tanto il compilatore si pianta senza motivo.
OS4RUN = docker run --rm --platform linux/amd64 --network none -v "$(CURDIR)":/opt/code:ro \
           -v "$(CURDIR)/$(OS4)":/opt/code/$(OS4) -w /opt/code $(OS4IMAGE) make --no-print-directory
os4: $(BUILD)/gui/texts.h
	@mkdir -p $(OS4)
	$(OS4RUN) -k -j4 os4 || $(OS4RUN) os4
os4-tests: os4
	$(OS4RUN) -k -j4 os4-tests || $(OS4RUN) os4-tests
endif
