# btsrec: build per AmigaOS 3 (68020+) e strumenti per il computer.
#   make         compila build/btsrec
#   make test    test degli strumenti host (non serve la toolchain Amiga)
#   make check   build e test insieme
# La toolchain si puo' cambiare: make GCC=/percorso/m68k-amigaos-gcc

GCC    ?= $(HOME)/amiga-dev/toolchain-amiga6-20261028/bin/m68k-amigaos-gcc
CFLAGS ?= -O1 -noixemul -m68020
PYTHON ?= python3

BUILD := build
SRC   := amiga/src/btsrec.c

.PHONY: all check test clean

all: $(BUILD)/btsrec

$(BUILD)/btsrec: $(SRC) Makefile
	@mkdir -p $(BUILD)
	$(GCC) $(CFLAGS) -o $@ $(SRC)

test:
	PYTHONPATH=host $(PYTHON) -m unittest discover -s tests -v

check: all test

clean:
	rm -rf $(BUILD)
