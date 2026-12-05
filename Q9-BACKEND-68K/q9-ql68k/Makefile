#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of ql68k, the ROF linker of the Q9 tool chain.
#                make        build the host version (build/ql68k)
#                make test   golden-file regression test (needs ../q9-qr68k/build/qr68k)
#                make clean  remove the build directory
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-04| 0.10| Initial version                                                          | afoe
# 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
# 26-12-05| 0.21| Disable malloc builtin for the QCC-compatible declaration               | luc
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
# -std=c89 because ql68 must stay within the subset that QCC can read.
CFLAGS ?= -std=c89 -Wall -Wextra -Wno-builtin-requires-header -O2 -fno-builtin

all: build/ql68k

build/ql68k: src/ql68.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $<

../q9-qr68k/build/qr68k:
	$(MAKE) -C ../q9-qr68k

# Assemble the test sources with qr68k, link them with a set of option combinations and compare
# every module byte for byte with tests/expect/. "tests/golden.sh --update" regenerates them.
test: build/ql68k ../q9-qr68k/build/qr68k
	./tests/golden.sh

clean:
	rm -rf build

.PHONY: all test clean

# Reference and target tests (need the local configuration of tools/target_env.sh; a test
# whose parts are missing reports SKIP with exit code 77, which does not fail the target).
# An entry "script+arg" passes arg to the script.
REFTESTS = tests/difftest.sh tests/datalimit.sh tests/descs.sh tests/jumptest.sh tests/multi.sh \
	tests/optstest.sh tests/rawtest.sh tests/remotetest.sh tests/sdkdiff.sh

reftest: build/ql68k ../q9-qr68k/build/qr68k
	@fail=0; for t in $(REFTESTS); do echo "== $$t"; ./$${t%%+*} $$(echo "$$t" | sed -n 's/^[^+]*+//p'); \
		rc=$$?; [ $$rc -eq 0 ] || [ $$rc -eq 77 ] || fail=1; done; exit $$fail

.PHONY: reftest
