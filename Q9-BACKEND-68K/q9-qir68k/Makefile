#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qir68k, the IR-to-68000 backend.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-11| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| File header added                                                        | cla
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra
BUILD ?= build

.PHONY: all clean
all: $(BUILD)/qir68k

$(BUILD)/qir68k: src/qcc_backend_c.cpp src/qcc_backend_peephole.c
	@mkdir -p $(BUILD)
	$(CC) -x c $(CFLAGS) -o $@ $<

clean:
	rm -rf $(BUILD)
