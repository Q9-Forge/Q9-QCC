#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qr68k, the 68k assembler of the Q9 tool chain (ROF object output).
#                make           build the host version (build/qr68k)
#                make test      golden-file regression test
#                make clean     remove the build directory
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-03| 0.10| Initial version                                                          | afoe
# 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
# 26-12-05| 0.21| Disable host builtins for the QCC-compatible libc declarations            | luc
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
# -std=c89 keeps qr68 within the subset readable by QCC.
# -Wno-builtin-requires-header: libc prototypes are intentionally simplified
# in the source instead of being supplied by a header (see README).
CFLAGS ?= -std=c89 -Wall -Wextra -Wno-builtin-requires-header -O2

.PHONY: all test clean
all: build/qr68k

build/qr68k: src/qr68.c
	@mkdir -p build
	$(CC) $(CFLAGS) -fno-builtin -o $@ $<

# Assemble tests/*.a and compare every ROF object byte for byte with tests/expect/.
# "tests/golden.sh --update" regenerates the expected objects.
test: build/qr68k
	./tests/golden.sh

clean:
	rm -rf build

# Reference and target tests (need the local configuration of tools/target_env.sh; a test
# whose parts are missing reports SKIP with exit code 77, which does not fail the target).
# An entry "script+arg" passes arg to the script.
REFTESTS = tests/difftest.sh tests/insndiff.sh tests/usetest.sh tests/remotetest.sh \
	tests/refsrc.sh tests/handwritten.sh tests/backend.sh tests/sdkdiff.sh
TARGETTESTS = tools/test_68k.sh

reftest: build/qr68k
	@fail=0; for t in $(REFTESTS); do echo "== $$t"; ./$${t%%+*} $$(echo "$$t" | sed -n 's/^[^+]*+//p'); \
		rc=$$?; [ $$rc -eq 0 ] || [ $$rc -eq 77 ] || fail=1; done; exit $$fail

targettest: build/qr68k
	@fail=0; for t in $(TARGETTESTS); do echo "== $$t"; ./$${t%%+*} $$(echo "$$t" | sed -n 's/^[^+]*+//p'); \
		rc=$$?; [ $$rc -eq 0 ] || [ $$rc -eq 77 ] || fail=1; done; exit $$fail

.PHONY: reftest targettest
