# GoMiNT.  Targets 68020-68060 (Falcon, TT, Raven, ARAnyM).
#   make                       default build: "Start" bitmap and clock font (gomac_copy.h)
#   make DEFS=                 release build: own art and VDI text only
#   make CROSS=m68k-atari-mintelf-   with the GCC 13 mintelf toolchain
CROSS  ?= m68k-atari-mint-
CC     := $(CROSS)gcc
STRIP  := $(CROSS)strip
DEFS   ?= -DGOMAC_COPY
CFLAGS ?= -O2 -m68020-60 -Wall -fomit-frame-pointer
LIBS   := -lgem

gomint.app: gomint.c gomint_art.h gomac_copy.h
	$(CC) $(CFLAGS) $(DEFS) -o $@ gomint.c $(LIBS)
	$(STRIP) $@

# regenerate the art header after editing art/icons.txt
gomint_art.h: art/icons.txt art/genart.py
	python3 art/genart.py


clean:
	rm -f gomint.app

.PHONY: clean
