#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qclib.l, the C library of the Q9 tool chain, and of the startup module
#              q9_start.r.
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-05| 0.10| Initial version                                                          | afoe
# 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
# 26-12-02| 0.21| extra_dir_c.r (directory stream)                                         | cla
#---------+-----+--------------------------------------------------------------------------+------
#
#   make        build qclib.l and q9_start.r with qcpp, qcir, qir68k and qr68k
#   make test   golden-file regression test (library members and linked test programs)
#   make clean
#
# Member order is part of the library build. The linker scans a simple
# library once, so callers precede their providers. printf.r calls
# tc_printf_a and therefore precedes printf_c.r.

QCC   ?= $(abspath ../..)
QR68  ?= $(QCC)/Q9-BACKEND-68K/q9-qr68k/build/qr68k
QCPP  ?= $(QCC)/Q9-FRONTEND-C/q9-qcpp/build/qcpp
QCCP  ?= $(QCC)/Q9-FRONTEND-C/q9-qcir/build/qcir
QCCB  ?= $(QCC)/Q9-BACKEND-68K/q9-qir68k/build/qir68k

# This list is the linker scan order. Keep leaf modules last: q9call.r
# has no dependencies, and mem_c.r must precede its _os_srqmem provider.
ROFS = $(patsubst src/extra_%.a,build/extra_%.r,$(sort $(wildcard src/extra_*.a))) \
       build/extra_file_c.r \
       build/extra_bsearch_c.r \
       build/extra_qsort_c.r \
       build/extra_chown_c.r \
       build/extra_chmod_c.r \
       build/extra_stat_c.r \
       build/extra_ctime_c.r \
       build/extra_rename_c.r \
       build/extra_env_c.r \
       build/extra_math_c.r \
       build/extra_errno_c.r \
       build/extra_scanf_c.r \
       build/extra_dir_c.r \
       build/printf.r build/printf_c.r build/file.r build/file_c.r \
       build/str.r build/str_c.r build/ctype.r build/ctype_c.r \
       build/mem.r build/mem_c.r \
       build/iob.r build/q9call.r

all: build/qclib.l build/q9_start.r

build/qclib.l: $(ROFS)
	cat $(ROFS) > $@
	@echo "  $@: $$(wc -c < $@ | tr -d ' ') Byte"

# Build each library C module through qcpp, qcc, the backend in -part mode
# and qr68. Each source becomes a separate psect and ROF member.
build/%_c.r: src/%.c | build
	$(QCPP) -I$(QCC)/Q9-DEFS/include $< build/$*.i
	$(QCCP) "@build/$*.i" > build/$*.ir 2> build/$*.err
	@test "$$(tail -1 build/$*.ir)" = OK || { head -5 build/$*.err; exit 1; }
	$(QCCB) build/$*.ir build/$*.s68 -native -remotedata -part
	$(QR68) build/$*.s68 -o=$@

build/%.r: src/%.a | build
	$(QR68) $< -o=$@

# The startup source resolves q9sys.d from the current directory, so copy
# both files into build/ before assembling it.
build/q9_start.r: startup/q9_start.a $(QCC)/Q9-DEFS/q9sys.d | build
	cp startup/q9_start.a $(QCC)/Q9-DEFS/q9sys.d build/
	cd build && $(abspath $(QR68)) q9_start.a -o=q9_start.r

build:
	mkdir -p build

# Rebuild the library with a fixed object date and link every tests/*.c with qcc -o; compare
# all results byte for byte with tests/expect/. "tests/golden.sh --update" regenerates them.
test: all
	./tests/golden.sh

clean:
	rm -rf build

.PHONY: all test clean

# Reference and target tests (need the local configuration of tools/target_env.sh; a test
# whose parts are missing reports SKIP with exit code 77, which does not fail the target).
# An entry "script+arg" passes arg to the script.
REFTESTS = tests/vsclib.sh tests/lineend68k.sh
TARGETTESTS = tests/hello68k.sh tests/fgets68k.sh tests/fprun68k.sh tests/longlong68k.sh tests/mem68k.sh \
	tests/double68k.sh tests/printf_float_68k.sh tests/callext_double_68k.sh tests/dec2ieee68k.sh \
	tests/ptrtab68k.sh tests/libc68k.sh+tests/memcmp.c tests/libc68k.sh+tests/strpbrk.c \
	tests/qcpp_68k.sh tests/ql68_68k.sh tests/qccb_68k.sh tests/parsec_68k.sh tests/qr68_68k.sh \
	tests/kette_68k.sh
LONGTESTS = tests/qcc_68k.sh

reftest: all
	@fail=0; for t in $(REFTESTS); do echo "== $$t"; ./$${t%%+*} $$(echo "$$t" | sed -n 's/^[^+]*+//p'); \
		rc=$$?; [ $$rc -eq 0 ] || [ $$rc -eq 77 ] || fail=1; done; exit $$fail

targettest: all
	@fail=0; for t in $(TARGETTESTS); do echo "== $$t"; ./$${t%%+*} $$(echo "$$t" | sed -n 's/^[^+]*+//p'); \
		rc=$$?; [ $$rc -eq 0 ] || [ $$rc -eq 77 ] || fail=1; done; exit $$fail

# Runs for hours on the emulated target.
targettest-long: all
	@fail=0; for t in $(LONGTESTS); do echo "== $$t"; ./$${t%%+*} $$(echo "$$t" | sed -n 's/^[^+]*+//p'); \
		rc=$$?; [ $$rc -eq 0 ] || [ $$rc -eq 77 ] || fail=1; done; exit $$fail

.PHONY: reftest targettest targettest-long
