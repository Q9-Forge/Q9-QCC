#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Plain bootstrap Makefile of qmake for POSIX and Windows hosts; also runs the smoke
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
# 26-09-29| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| Header layout as in all files                                            | cla
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c89 -pedantic -O2 -Wall -Wextra
BUILD ?= build
PLATFORM ?= posix
ifeq ($(PLATFORM),windows)
PLATFORM_SOURCE = src/platform_windows.c
else ifeq ($(PLATFORM),posix)
PLATFORM_SOURCE = src/platform_posix.c
else
$(error unsupported PLATFORM '$(PLATFORM)'; choose posix or windows)
endif
SOURCES = src/qmake.c $(PLATFORM_SOURCE)
TARGET = $(BUILD)/qmake

.PHONY: all test
all: $(TARGET)

$(TARGET): $(SOURCES) src/platform.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -o $@ $(SOURCES)

test: $(TARGET)
	sh tests/smoke.sh $(TARGET)
	sh tests/blocks_test.sh $(TARGET)
