#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Plain bootstrap Makefile of qmod for POSIX hosts; "test" runs the x86 tests.
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-11| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c89 -pedantic -O2 -Wall -Wextra
BUILD ?= build
SOURCES = src/qmod.c src/elf.c src/module.c src/target_x86.c
HEADERS = src/elf.h src/module.h src/target.h
TARGET = $(BUILD)/qmod

.PHONY: all test clean
all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -o $@ $(SOURCES)

test: $(TARGET)
	sh tests/x86_test.sh $(TARGET)

clean:
	rm -rf $(BUILD)
