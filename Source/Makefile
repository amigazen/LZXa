# Makefile for alzx — GNU make, AmigaOS 68k via vbcc
#
# Default build uses vbcc (vc + vlink → Hunk executable).
# Host smoke-test only: make HOST=1

# Stop GNU make's built-in .c.o rules from invoking $(CC)=cc.
MAKEFLAGS += -r

CPPFLAGS += -Iinclude -Isrc
AR      ?= ar
LZX     = lzx

CLISRC = cli/lzx.c cli/lzx_parse.c cli/lzx_util.c cli/lzx_cmds.c
CLIOBJ = $(CLISRC:.c=.o)

ifeq ($(HOST),1)
CC      := cc
CFLAGS  := -std=c89 -pedantic -Wall -O2
LDFLAGS :=
else
# override beats CC=cc from the shell environment.
override CC := vc
CFLAGS  := +aos68k_posix -O2
# Do not use -ansi here: vbcc's NDK stdlib.h uses inline/C99 bits that
# fail in ansi/iso-mode (error 42 in stdlib.h).  Sources are still C89.
LDFLAGS := +aos68k_posix -Lstack=131072
endif

COMPILE = $(CC) $(CFLAGS) $(CPPFLAGS) -c -o
LINK    = $(CC) $(LDFLAGS) -o

LIBSRC = \
	src/alzx_error.c \
	src/alzx_buf.c \
	src/alzx_const.c \
	src/alzx_crc32.c \
	src/alzx_bitio.c \
	src/alzx_huffman.c \
	src/alzx_pretree.c \
	src/alzx_lz77.c \
	src/alzx_block.c \
	src/alzx_decoder.c \
	src/alzx_datetime.c \
	src/alzx_archive.c

LIBOBJ = $(LIBSRC:.c=.o)

.PHONY: all clean show

all: show $(LZX) libalzx.a

show:
	@echo "CC=$(CC)"
	@echo "COMPILE=$(COMPILE)"

libalzx.a: $(LIBOBJ)
	-delete $@
	$(AR) q $@ $(LIBOBJ)

$(LZX): $(CLIOBJ) $(LIBOBJ)
	$(LINK) $@ $(CLIOBJ) $(LIBOBJ)

# Static pattern rules bind each listed .o to its .c.  Plain cli/%.o rules are
# unreliable with MAKEFLAGS=-r on some Amiga GNU make 4 builds.
$(LIBOBJ): %.o: %.c src/alzx_internal.h include/alzx.h
	$(COMPILE) $@ $<

$(CLIOBJ): %.o: %.c include/alzx.h
	$(COMPILE) $@ $<

clean:
	-delete $(LIBOBJ) $(CLIOBJ) libalzx.a $(LZX)
	rm -f $(LIBOBJ) $(CLIOBJ) libalzx.a $(LZX)
