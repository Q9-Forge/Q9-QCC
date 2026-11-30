#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qirv32.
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
# 26-11-29| 0.20| File header added                                                        | cla
#---------+-----+--------------------------------------------------------------------------+------
CC = gcc
CFLAGS = -O2 -Wall -Wextra

all: build/qirv32

build/qirv32: src/qcc_backend_riscv.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -rf build/qirv32

.PHONY: all clean
