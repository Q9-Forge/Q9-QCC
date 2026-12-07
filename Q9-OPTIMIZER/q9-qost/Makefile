#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Build and test the stack IR optimizer.
# Owner:       Q9-Forge
# Version:     0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Document build file and edition history                                  | codex
# 26-12-07| 0.11| Add 32-bit literal limit regression test                                 | isa
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c89 -O2 -Wall -Wextra -Werror
BUILD ?= build

.PHONY: all test clean
all: $(BUILD)/qost

$(BUILD)/qost: src/qost.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

test: all
	@$(BUILD)/qost tests/constants.ir $(BUILD)/constants.opt.ir
	@diff -u tests/constants.expected.ir $(BUILD)/constants.opt.ir
	@$(BUILD)/qost tests/overflow.ir $(BUILD)/overflow.opt.ir
	@diff -u tests/overflow.ir $(BUILD)/overflow.opt.ir
	@$(BUILD)/qost tests/operators.ir $(BUILD)/operators.opt.ir
	@$(BUILD)/qost tests/attributes.ir $(BUILD)/attributes.opt.ir
	@diff -u tests/attributes.ir $(BUILD)/attributes.opt.ir
	@$(BUILD)/qost tests/limits.ir $(BUILD)/limits.opt.ir
	@diff -u tests/limits.expected.ir $(BUILD)/limits.opt.ir
	@set -e; before=$$(python3 ../../tools/qccvm.py tests/constants.ir); \
	 after=$$(python3 ../../tools/qccvm.py $(BUILD)/constants.opt.ir); \
	 test "$$before" = "$$after"
	@set -e; before=$$(python3 ../../tools/qccvm.py tests/overflow.ir); \
	 after=$$(python3 ../../tools/qccvm.py $(BUILD)/overflow.opt.ir); \
	 test "$$before" = "$$after"
	@set -e; before=$$(python3 ../../tools/qccvm.py tests/operators.ir); \
	 after=$$(python3 ../../tools/qccvm.py $(BUILD)/operators.opt.ir); \
	 test "$$before" = "$$after"
	@echo 'qost tests: OK'

clean:
	rm -rf $(BUILD)
