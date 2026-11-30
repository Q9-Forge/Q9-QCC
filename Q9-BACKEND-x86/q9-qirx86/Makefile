#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of qirx86, the x86-32 IR backend.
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
CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra
BUILD ?= build

.PHONY: all clean
all: $(BUILD)/qirx86

$(BUILD)/qirx86: src/qcc_backend_c.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf $(BUILD)
