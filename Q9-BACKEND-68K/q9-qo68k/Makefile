#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qo68k, the 68000 peephole optimizer.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-11| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| File header added                                                        | cla
#---------+-----+--------------------------------------------------------------------------+------
CC ?= cc
CFLAGS ?= -std=c89 -O2 -Wall -Wextra
BUILD ?= build

.PHONY: all clean
all: $(BUILD)/qo68k

$(BUILD)/qo68k: src/main.c src/qo68.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/main.c

clean:
	rm -rf $(BUILD)
