#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and test runner for qrarm64, the AArch64 ROF64 assembler.
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-03| 0.10| Initial version                                                          | agy
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror -I../include
BUILD ?= build

.PHONY: all test clean
all: $(BUILD)/qrarm64

$(BUILD)/qrarm64: src/qrarm64.c ../include/q9_rof64.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/qrarm64.c

test: $(BUILD)/qrarm64
	sh tests/run_tests.sh

clean:
	rm -rf $(BUILD)
