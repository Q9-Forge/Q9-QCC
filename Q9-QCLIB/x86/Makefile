#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build of the x86 C library with QCC (--target Q9-x86): every source becomes
#              one relocatable PSECT, build/qclib.r is their concatenation for the qlx86 linker
#              (an indexed library format for x86 does not exist yet). Needs
#              src/format_adapters.sx86, which is not yet written.
# Owner:       afoe / cla
# Version:     0.27
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-26| 0.10| Initial version                                                          | afoe
# 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
# 26-12-02| 0.21| qsort/bsearch from ../common/search.c                                    | cla
# 26-12-02| 0.22| ctype from ../common/ctype.c                                             | cla
# 26-12-02| 0.23| stdlib from ../common/stdlib.c                                           | cla
# 26-12-02| 0.24| string functions from ../common/string.c and string_more.c               | cla
# 26-12-02| 0.25| inet functions from ../common/inet.c                                     | cla
# 26-12-02| 0.26| XDR from ../common/xdr.c                                                 | cla
# 26-12-02| 0.27| time conversions from ../common/time.c (calendar.c removed)              | cla
#---------+-----+--------------------------------------------------------------------------+------

ROOT       := $(abspath ../..)
QCC_RUN    := $(ROOT)/Q9-QCC
QCC        := $(QCC_RUN)/build/qcc
QLX86      := $(ROOT)/Q9-BACKEND-x86/q9-qlx86/build/qlx86
BUILD      := build
QIRX86     := $(ROOT)/Q9-BACKEND-x86/q9-qirx86/build/qirx86
QRX86      := $(ROOT)/Q9-BACKEND-x86/q9-qrx86/build/qrx86
QCIR       := $(ROOT)/Q9-FRONTEND-C/q9-qcir/build/qcir
QCPP       := $(ROOT)/Q9-FRONTEND-C/q9-qcpp/build/qcpp
COMPILERS  := $(QCC) $(QIRX86) $(QRX86) $(QCIR) $(QCPP) $(QCC_RUN)/config/qcc.conf
HEADERS    := $(wildcard $(ROOT)/Q9-DEFS/include/*.h) \
              $(wildcard $(ROOT)/Q9-DEFS/include/*/*.h) \
              $(wildcard $(ROOT)/Q9-DEFS/include/*/*/*.h) \
              $(wildcard $(ROOT)/Q9-DEFS/include/*/*/*/*.h)
SOURCES    := strerror memory file format
COMMON     := search ctype stdlib string string_more inet xdr time
ROFS       := $(addprefix $(BUILD)/,$(addsuffix .r,$(SOURCES))) \
              $(addprefix $(BUILD)/common_,$(addsuffix .r,$(COMMON))) $(BUILD)/format_adapters.r

.PHONY: all inspect clean

all: $(BUILD)/qclib.r

$(BUILD):
	mkdir -p $@

$(BUILD)/%.r: src/%.c src/q9_x86_svc.h $(COMPILERS) $(HEADERS) | $(BUILD)
	cd $(QCC_RUN) && ./build/qcc --target Q9-x86 -c \
		--tmpdir $(abspath $(BUILD))/tmp-$* -o $(abspath $@) $(abspath $<)

# C shared by all CPUs (../common); called directly, no adapters on x86.
$(BUILD)/common_%.r: ../common/%.c $(COMPILERS) $(HEADERS) | $(BUILD)
	cd $(QCC_RUN) && ./build/qcc --target Q9-x86 -c \
		--tmpdir $(abspath $(BUILD))/tmp-common-$* -o $(abspath $@) $(abspath $<)

$(BUILD)/format_adapters.r: src/format_adapters.sx86 $(QRX86) | $(BUILD)
	$(ROOT)/Q9-BACKEND-x86/q9-qrx86/build/qrx86 $< $@

$(BUILD)/qclib.r: $(ROFS)
	cat $(ROFS) > $@

inspect: $(BUILD)/qclib.r
	$(QLX86) --inspect $(BUILD)/qclib.r

clean:
	rm -rf $(BUILD)

# Experimental system service layer (*_native.c), kept apart from the portable qclib.r.
# Needs src/q9_trap.sx86 (not yet written).
.PHONY: runtime-candidate
runtime-candidate: $(BUILD)/qclib-native-candidate.r
$(BUILD)/q9_trap.r: src/q9_trap.sx86 $(QRX86) | $(BUILD)
	$(ROOT)/Q9-BACKEND-x86/q9-qrx86/build/qrx86 $< $@
$(BUILD)/qclib-native-candidate.r: $(BUILD)/qclib.r $(BUILD)/path_native.r $(BUILD)/syscalls_native.r $(BUILD)/process_native.r $(BUILD)/time_native.r $(BUILD)/fd_native.r $(BUILD)/q9_trap.r
	cat $^ > $@
