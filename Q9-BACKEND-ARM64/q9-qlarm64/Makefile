#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and test runner for qlarm64, the Q9 ARM64 ROF64 linker.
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
all: $(BUILD)/qlarm64

$(BUILD)/qlarm64: src/qlarm64.c ../include/q9_rof64.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/qlarm64.c

test: $(BUILD)/qlarm64
	sh tests/run_tests.sh

clean:
	rm -rf $(BUILD)
