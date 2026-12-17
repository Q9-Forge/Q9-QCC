#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and smoke test of the qcc compiler driver.
# Owner:       afoe / cla
# Version:     0.32
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-11| 0.10| Initial version: host build and smoke test                                 | afoe
# 26-11-29| 0.30| Header layout as in all files                                              | cla
# 26-12-04| 0.31| Error locations: syntax and semantic errors name the source file and    | ada
#         |     | line, with one message each. Default module output.mod next to the C    |
#         |     | file, and -o=FILE                                                        |
# 26-12-17| 0.32| --cpu for the 68k: bsr.l from the 68020 on, unknown CPU rejected         | cla
#---------+-----+--------------------------------------------------------------------------+------
CC      ?= cc
CFLAGS  ?= -std=c89 -O2 -Wall -Wextra
BUILD   ?= build
TARGET  := $(BUILD)/qcc

.PHONY: all clean test

all: $(TARGET) ../Q9-BACKEND-68K/q9-qir68k/build/qir68k ../Q9-BACKEND-68K/q9-qo68k/build/qo68k

../Q9-BACKEND-68K/q9-qir68k/build/qir68k:
	make -C ../Q9-BACKEND-68K/q9-qir68k

../Q9-BACKEND-68K/q9-qo68k/build/qo68k:
	make -C ../Q9-BACKEND-68K/q9-qo68k

$(TARGET): src/qcc.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

#--- smoke test: options, configuration parser and every pipeline stop point -------------------
test: $(TARGET)
	@$(TARGET) --version | grep -q '^qcc '
	@$(TARGET) --help | grep -q 'Usage:'
	@$(TARGET) --dry-run main.c | grep -q 'qcpp -> .i'
	@$(TARGET) --print-config | grep -q '^backend=.*qir68k$$'
	@QCC_CONFIG=tests/config_parser.conf $(TARGET) --print-config | grep -q '^backend=config-test-backend$$'
	@QCC_CONFIG=tests/config_parser.conf $(TARGET) --print-config | grep -q '^libraries=config-test.l$$'
	@$(TARGET) --emit-ir --tmpdir build/qcc-tmp tests/smoke.c >/dev/null
	@grep -q '^FUNC main' build/qcc-tmp/output.ir
	@$(TARGET) --emit-ir --tmpdir build/qcc-test -o build/qcc-test/result.ir tests/smoke.c >/dev/null
	@grep -q '^PUSH 42' build/qcc-test/result.ir
	@TMP=build/qcc-env $(TARGET) --emit-ir tests/smoke.c | grep -q 'build/qcc-env/qcc/output.ir'
	@$(TARGET) -E -o build/qcc-test/result.i tests/smoke.c >/dev/null
	@grep -q 'putint' build/qcc-test/result.i
	@$(TARGET) --dry-run --no-optimizer main.c | grep -q '3. .*qir68k'
	@$(TARGET) -c -o build/qcc-test/result.r tests/smoke.c >/dev/null
	@test -s build/qcc-test/result.r
	@$(TARGET) -o build/qcc-test/result.mod tests/smoke.c >/dev/null
	@test -s build/qcc-test/result.mod
	@! $(TARGET) -o build/qcc-test/error.mod tests/syntax_error.c 2>build/qcc-test/syntax.err
	@grep -q '^tests/syntax_error.c:29: syntax error near .return 0;' build/qcc-test/syntax.err
	@test "$$(grep -c 'syntax error' build/qcc-test/syntax.err)" -eq 1
	@! $(TARGET) -o build/qcc-test/error.mod tests/semantic_error.c 2>build/qcc-test/semantic.err
	@grep -q "^tests/semantic_error.c:28:[0-9]*: unknown variable 'undefined_value'" build/qcc-test/semantic.err
	@test "$$(grep -c 'unknown variable' build/qcc-test/semantic.err)" -eq 1
	@rm -f tests/output.mod
	@$(TARGET) tests/smoke.c | grep -q '^tests/output.mod$$'
	@test -s tests/output.mod
	@rm -f tests/output.mod
	@$(TARGET) -o=build/qcc-test/equals.mod tests/smoke.c | grep -q '^build/qcc-test/equals.mod$$'
	@test -s build/qcc-test/equals.mod
	@$(TARGET) -S -o build/qcc-test/cpu000.s68k tests/cpu.c >/dev/null
	@grep -q '	bsr	ext_fn' build/qcc-test/cpu000.s68k
	@$(TARGET) --cpu 68030 -S -o build/qcc-test/cpu030.s68k tests/cpu.c >/dev/null
	@grep -q '	bsr.l	ext_fn' build/qcc-test/cpu030.s68k
	@$(TARGET) -mcpu=68020 -c -o build/qcc-test/cpu020.r tests/cpu.c >/dev/null
	@test -s build/qcc-test/cpu020.r
	@! $(TARGET) --cpu 68999 -S -o build/qcc-test/cpu999.s68k tests/cpu.c 2>/dev/null
	@echo 'qcc smoke test: OK'

clean:
	rm -rf $(BUILD)
