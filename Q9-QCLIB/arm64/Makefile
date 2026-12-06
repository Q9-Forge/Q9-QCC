#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Build Q9-QCLIB/arm64: q9_start.r (startup trampoline) and qclib.l (ARM64 runtime
#              + CPU-neutral Q9-QCLIB/common modules), using the Q9-ARM64 toolchain (qcc, qrarm64).
# Owner:       afoe / cla
# Version:     0.13
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-03| 0.10| Initial Q9-QCLIB/arm64 build                                             | agy
# 26-12-03| 0.11| scanf_arm64 (sscanf, fscanf, scanf)                                      | ada
# 26-12-04| 0.12| common_time (gmtime, localtime, mktime, asctime, ctime, strftime)        | ada
# 26-12-06| 0.13| common_assert (failure handler of the assert macro)                      | cla
#---------+-----+--------------------------------------------------------------------------+------
ROOT    := ../..
QCC     := $(ROOT)/Q9-QCC/build/qcc
QRARM64 := $(ROOT)/Q9-BACKEND-ARM64/q9-qrarm64/build/qrarm64
CPU     ?= cortex-a72
BUILD   := build

ARM64_C_OBJS := \
	$(BUILD)/start_c.r \
	$(BUILD)/stdio_arm64.r \
	$(BUILD)/mem_arm64.r \
	$(BUILD)/os9_arm64.r \
	$(BUILD)/scanf_arm64.r

COMMON_C_OBJS := \
	$(BUILD)/common_assert.r \
	$(BUILD)/common_ctype.r \
	$(BUILD)/common_string.r \
	$(BUILD)/common_string_more.r \
	$(BUILD)/common_stdlib.r \
	$(BUILD)/common_search.r \
	$(BUILD)/common_time.r

.PHONY: all clean
all: $(BUILD)/q9_start.r $(BUILD)/qclib.l

$(BUILD):
	@mkdir -p $(BUILD)

$(BUILD)/q9_start.r: src/q9_start.s | $(BUILD)
	$(QRARM64) $< $@ -mcpu=$(CPU)

$(BUILD)/q9_syscall.r: src/q9_syscall.s | $(BUILD)
	$(QRARM64) $< $@ -mcpu=$(CPU)

$(BUILD)/%.r: src/%.c | $(BUILD)
	(cd $(ROOT)/Q9-QCC && ./build/qcc --target Q9-ARM64 -mcpu=$(CPU) -c -o ../Q9-QCLIB/arm64/$@ ../Q9-QCLIB/arm64/$<)

$(BUILD)/common_%.r: ../common/%.c | $(BUILD)
	(cd $(ROOT)/Q9-QCC && ./build/qcc --target Q9-ARM64 -mcpu=$(CPU) -c -o ../Q9-QCLIB/arm64/$@ ../Q9-QCLIB/common/$*.c)

$(BUILD)/qclib.l: $(BUILD)/q9_syscall.r $(ARM64_C_OBJS) $(COMMON_C_OBJS)
	cat $^ > $@

clean:
	rm -rf $(BUILD)
