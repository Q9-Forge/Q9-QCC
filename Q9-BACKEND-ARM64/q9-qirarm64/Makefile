#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and test runner for qirarm64, the IR-to-ARM64 backend.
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
all: $(BUILD)/qirarm64

$(BUILD)/qirarm64: src/qcc_arm64_backend_c.cpp
	@mkdir -p $(BUILD)
	$(CC) -x c $(CFLAGS) -o $@ $<

test: $(BUILD)/qirarm64
	sh tests/run_tests.sh

clean:
	rm -rf $(BUILD)
