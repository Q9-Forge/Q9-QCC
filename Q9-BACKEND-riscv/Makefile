#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Builds the three RISC-V-32 tools (qirv32, qov32, qlv32) and runs a small pipeline
#              test.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-17| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| File header added, pipeline test uses relative paths and its own test IR | cla
#---------+-----+--------------------------------------------------------------------------+------
HOST_MAKE ?= /usr/bin/make

all:
	cd q9-qirv32 && $(HOST_MAKE)
	cd q9-qov32 && $(HOST_MAKE)
	cd q9-qlv32 && $(HOST_MAKE)

clean:
	rm -rf build
	cd q9-qirv32 && $(HOST_MAKE) clean
	cd q9-qov32 && $(HOST_MAKE) clean
	cd q9-qlv32 && $(HOST_MAKE) clean

test: all
	@echo "Testing RISC-V backend pipeline..."
	@mkdir -p build
	@printf 'FUNC\tmain\t0\n\tPUSH\t5\n\tPUSH\t10\n\tADD\n\tRET\nENDFUNC\n' > build/test_add.ir
	@q9-qirv32/build/qirv32 build/test_add.ir build/test_add.srv32 2>&1
	@q9-qov32/build/qov32 build/test_add.srv32 build/test_add.r 2>&1 | grep "Generated"
	@q9-qlv32/build/qlv32 build/test_add.r -O=build/test_add.module 2>&1 | grep "OK"
	@echo "Pipeline test passed"

.PHONY: all clean test
