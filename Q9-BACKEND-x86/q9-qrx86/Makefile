#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qrx86, the x86 assembler.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version                                                          | afoe
# 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra
BUILD ?= build

.PHONY: all clean test
all: $(BUILD)/qrx86

$(BUILD)/qrx86: src/qrx86.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

test: $(BUILD)/qrx86
	$(BUILD)/qrx86 tests/tool_backend_smoke.sx86 $(BUILD)/tool_backend_smoke.r
	test -s $(BUILD)/tool_backend_smoke.r

clean:
	rm -rf $(BUILD)
