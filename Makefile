# btsrec: build per AmigaOS 3 (68020+) e strumenti per il computer.
#   make         compila build/btsrec
#   make test    test degli strumenti host (non serve la toolchain Amiga)
#   make check   build e tutti i test, anche quello su 68040 emulato (serve qemu)
# La toolchain si puo' cambiare: make GCC=/percorso/m68k-amigaos-gcc

GCC    ?= $(HOME)/amiga-dev/toolchain-amiga6-20261028/bin/m68k-amigaos-gcc
CFLAGS ?= -O1 -noixemul -m68020
WARN   ?= -Wall -Wextra
PYTHON ?= python3

BUILD   := build
HEADERS := amiga/include/btsrec.h amiga/include/ahireq.h common/bts1.h
OBJS    := $(addprefix $(BUILD)/,main.o audio.o video.o clock.o patch.o bts1.o stub.o cgx.o)

vpath %.c amiga/src common
vpath %.s amiga/src

# Prova della patch su un 68040 emulato: codice vero, exec.library imitata.
M68K_TEST := $(addprefix $(BUILD)/,m68k_start.o m68k_test.o patch.o stub.o audio.o bts1.o)

.PHONY: all check test clean amiga-tests

all: $(BUILD)/btsrec

$(BUILD)/btsrec: $(OBJS)
	$(GCC) $(CFLAGS) -o $@ $(OBJS)

$(BUILD)/%.o: %.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -Icommon -c -o $@ $<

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
amiga-tests: $(BUILD)/ahistress $(BUILD)/overpatch

$(BUILD)/ahistress $(BUILD)/overpatch: $(BUILD)/%: tests/amiga/%.c $(HEADERS) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) $(WARN) -Iamiga/include -o $@ $<

test:
	PYTHONPATH=host $(PYTHON) -m unittest discover -s tests -v

check: all $(BUILD)/test_patch test

clean:
	rm -rf $(BUILD)
