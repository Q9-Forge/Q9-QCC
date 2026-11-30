#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and regression test of qcpp.
#              make        build the host version (build/qcpp)
#              make test   run the regression suite (finishes in under a second)
#              make clean  remove the build directory
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-08-30| 0.10| Initial version                                                            | afoe
# 26-11-29| 0.20| Header layout as in all files; targets that need the external vendor     | cla
#         |     | toolchain removed                                                        |
#---------+-----+--------------------------------------------------------------------------+------

CC ?= cc
# -std=c89 because qcpp itself stays within the subset that QCC can read.
# -Wno-builtin-requires-header: some library prototypes are declared in the
# source in simplified form instead of through headers (see README).
CFLAGS ?= -std=c89 -Wall -Wextra -Wno-builtin-requires-header -O2

all: build/qcpp

build/qcpp: src/qcpp.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $<

test: build/qcpp
	./tests/run_tests.sh

check: test

clean:
	rm -rf build

.PHONY: all test check clean
