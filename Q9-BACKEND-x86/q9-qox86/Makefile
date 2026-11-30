#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qox86, the early x86 assembler prototype.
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
# 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
#---------+-----+--------------------------------------------------------------------------+------
CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra
BUILD   ?= build
TARGET  := $(BUILD)/qox86
SOURCE  := src/qox86.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCE)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf $(BUILD)
