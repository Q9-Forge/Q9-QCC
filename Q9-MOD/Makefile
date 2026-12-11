#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Plain bootstrap Makefile of qmod for POSIX hosts; "test" runs the x86 tests.
# Owner:       afoe / cla
# Version:     0.30
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-11| 0.10| Initial version                                                          | cla
# 26-12-11| 0.20| ARM64 and RV64 sources                                                   | cla
# 26-12-11| 0.30| ESP32 source                                                             | cla
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c89 -pedantic -O2 -Wall -Wextra
BUILD ?= build
SOURCES = src/qmod.c src/elf.c src/module.c src/idata.c src/header.c src/target_x86.c src/target_arm64.c \
          src/target_rv64.c src/target_esp32.c
HEADERS = src/elf.h src/module.h src/idata.h src/header.h src/target.h
TARGET = $(BUILD)/qmod

.PHONY: all test clean
all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Isrc -o $@ $(SOURCES)

test: $(TARGET)
	sh tests/x86_test.sh $(TARGET)
	sh tests/rv64_test.sh $(TARGET)
	sh tests/esp32_test.sh $(TARGET)

clean:
	rm -rf $(BUILD)
