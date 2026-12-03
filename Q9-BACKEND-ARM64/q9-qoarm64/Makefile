#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and test runner for qoarm64, the streaming AArch64 peephole optimizer.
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
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror
BUILD ?= build

.PHONY: all test clean
all: $(BUILD)/qoarm64

$(BUILD)/qoarm64: src/qoarm64.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/qoarm64.c

test: $(BUILD)/qoarm64
	sh tests/run_tests.sh

clean:
	rm -rf $(BUILD)
