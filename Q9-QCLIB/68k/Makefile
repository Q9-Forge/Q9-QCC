#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qclib.l, the C library of the Q9 tool chain, and of the startup module
#              q9_start.r.
# Owner:       afoe / cla
# Version:     0.38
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
# 26-12-02| 0.22| qsort/bsearch from ../common/search.c with generated adapters            | cla
# 26-12-02| 0.23| ctype (and tolower/toupper) from ../common/ctype.c                       | cla
# 26-12-02| 0.24| strtol/strtoul from ../common/stdlib.c                                   | cla
# 26-12-02| 0.25| string functions from ../common/string.c (str.a/str.c removed)           | cla
# 26-12-02| 0.26| inet functions from ../common/inet.c (new on 68k)                        | cla
# 26-12-02| 0.27| XDR memory streams from ../common/xdr.c (new on 68k)                     | cla
# 26-12-02| 0.28| time conversions from ../common/time.c                                   | cla
# 26-12-03| 0.29| _os_getstat/_os_setstat (extra_getstat.a, picked up by the wildcard)     | cla
# 26-12-03| 0.29| Target test tests/callback.c: library calls inside qsort/bsearch callbacks| ada
# 26-12-03| 0.30| socket calls from ../common/net_socket.c (new on 68k)                    | cla
# 26-12-03| 0.31| host/service/protocol database from ../common/net_netdb.c (new on 68k)   | ada
# 26-12-06| 0.32| ../common built with -regabi: adapters.list, gen_adapters.py and the    | ada
#         |     | nine src/adp_*.a removed                                                 |
# 26-12-06| 0.33| src/*.c built with -regabi too: the frame functions have ordinary       | ada
#         |     | prototypes, file.a, mem.a, printf.a and ten extra_*.a adapters removed   |
# 26-12-06| 0.34| No -regabi any more: the register convention is the only mode of qir68k | cla
# 26-12-06| 0.35| assert failure handler from ../common/assert.c; _os_getime, _os_setcrc,  | cla
#         |     | _os_gs_fdaddr, sethostname (extra_*.a via the wildcard, net_netdb.c)     |
# 26-12-07| 0.36| Add the bounded formatting target test                                | lucy
# 26-12-07| 0.37| Target test tests/c99.c: C99 additions against the host libc            | ada
# 26-12-08| 0.38| Target test tests/c99init.c: C99 initializers and enums against the host | ada
#---------+-----+--------------------------------------------------------------------------+------
#
#   make        build qclib.l and q9_start.r with qcpp, qcir, qir68k and qr68k
#   make test   golden-file regression test (library members and linked test programs)
#   make clean
#
# Member order is part of the library build. The linker scans a simple
# library once, so callers precede their providers: printf_c.r calls qf_out
# and therefore precedes file_c.r.

QCC   ?= $(abspath ../..)
QR68  ?= $(QCC)/Q9-BACKEND-68K/q9-qr68k/build/qr68k
QCPP  ?= $(QCC)/Q9-FRONTEND-C/q9-qcpp/build/qcpp
QCCP  ?= $(QCC)/Q9-FRONTEND-C/q9-qcir/build/qcir
QCCB  ?= $(QCC)/Q9-BACKEND-68K/q9-qir68k/build/qir68k

# This list is the linker scan order. Keep leaf modules last: q9call.r
# has no dependencies, and mem_c.r must precede its _os_srqmem provider.
ROFS = $(patsubst src/extra_%.a,build/extra_%.r,$(sort $(wildcard src/extra_*.a))) \
       build/extra_file_c.r \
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
       build/common_assert.r \
       build/common_search.r \
       build/common_ctype.r \
       build/common_stdlib.r \
       build/common_string.r \
       build/common_inet.r \
       build/common_xdr.r \
       build/common_time.r \
       build/common_net_socket.r \
       build/common_net_netdb.r \
       build/printf_c.r build/file_c.r build/mem_c.r \
       build/iob.r build/q9call.r

all: build/qclib.l build/q9_start.r

build/qclib.l: $(ROFS)
	cat $(ROFS) > $@
	@echo "  $@: $$(wc -c < $@ | tr -d ' ') Byte"

# Build each library C module through qcpp, qcc, the backend in -part mode
# and qr68. Each source becomes a separate psect and ROF member. qir68k enters
# every function with the register convention of the library (its only mode
# since step 8 of docs/PLAN_REGISTER_ABI.md): the public functions (fopen,
# printf, malloc, ...) are defined in C under their own names and need no
# adapter.
build/%_c.r: src/%.c | build
	$(QCPP) -I$(QCC)/Q9-DEFS/include $< build/$*.i
	$(QCCP) "@build/$*.i" > build/$*.ir 2> build/$*.err
	@test "$$(tail -1 build/$*.ir)" = OK || { head -5 build/$*.err; exit 1; }
	$(QCCB) build/$*.ir build/$*.s68 -native -remotedata -part
	$(QR68) build/$*.s68 -o=$@

# The C files shared by all CPUs (../common) are built the same way: every function is entered
# with the register convention of the library (d0:d1 window, the rest on the stack) under its own
# name, so programs and the C files of src/ call it directly (docs/ABI_68K.md).
# QCLIB_ASM_ATOI_ABS keeps atoi/atol/abs/labs of ../common/stdlib.c out: src/extra_*.a define them.
build/common_%.r: ../common/%.c | build
	$(QCPP) -I$(QCC)/Q9-DEFS/include -DQCLIB_ASM_ATOI_ABS $< build/common_$*.i
	$(QCCP) "@build/common_$*.i" > build/common_$*.ir 2> build/common_$*.err
	@test "$$(tail -1 build/common_$*.ir)" = OK || { head -5 build/common_$*.err; exit 1; }
	$(QCCB) build/common_$*.ir build/common_$*.s68 -native -remotedata -part
	$(QR68) build/common_$*.s68 -o=$@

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
	python3 tools/gen_q9makefile_block.py --check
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
	tests/ptrtab68k.sh tests/libc68k.sh+tests/memcmp.c tests/libc68k.sh+tests/strpbrk.c tests/libc68k.sh+tests/callback.c \
	tests/libc68k.sh+tests/snprintf.c tests/libc68k.sh+tests/c99.c tests/libc68k.sh+tests/c99init.c \
	tests/qcpp_68k.sh tests/ql68_68k.sh tests/qccb_68k.sh tests/parsec_68k.sh tests/qr68_68k.sh \
	tests/kette_68k.sh tests/clibgaps68k.sh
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
