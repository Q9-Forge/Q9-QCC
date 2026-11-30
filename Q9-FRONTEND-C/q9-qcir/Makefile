#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and smoke test of qcir, the Q9 C-to-IR frontend.
# Owner:       afoe / cla
# Version:     0.30
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-11| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| File header added                                                        | cla
# 26-11-30| 0.30| Smoke cases: ++/-- in the for init, "* const", static local array lists  | cla
#---------+-----+--------------------------------------------------------------------------+------
CC      ?= cc
CFLAGS  ?= -std=c89 -O2 -Wall -Wextra
BUILD   ?= build
TARGET  := $(BUILD)/qcir
SOURCE  := data/qcc_p.c

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(SOURCE)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

test: $(TARGET)
	@$(TARGET) 'int main(){ putint(42); }' > $(BUILD)/smoke.ir
	@test -s $(BUILD)/smoke.ir
	@grep -q '^FUNC main' $(BUILD)/smoke.ir
	@$(TARGET) 'int main(){ long x=42UL; return x; }' > $(BUILD)/integer-suffix.ir
	@grep -q '^PUSH 42$$' $(BUILD)/integer-suffix.ir
	@$(TARGET) 'typedef int Count; int main(){ Count x=3; return x; }' > $(BUILD)/typedef.ir
	@grep -q '^FUNC main' $(BUILD)/typedef.ir
	@$(TARGET) 'typedef struct { int x; } Point; int main(){ Point p; p.x=1; return p.x; }' > $(BUILD)/typedef-struct.ir
	@grep -q '^FUNC main' $(BUILD)/typedef-struct.ir
	@$(TARGET) 'enum Color { RED, GREEN, BLUE }; int main(){ enum Color c; c=GREEN; return c; }' > $(BUILD)/enum.ir
	@grep -q '^PUSH 1$$' $(BUILD)/enum.ir
	@$(TARGET) 'int main(){ return sizeof("abc"); }' > $(BUILD)/sizeof-string.ir
	@grep -q '^PUSH 4$$' $(BUILD)/sizeof-string.ir
	@! grep -q '^GARRAY ' $(BUILD)/sizeof-string.ir
	@$(TARGET) 'int main(){ return sizeof("ab" "c"); }' > $(BUILD)/sizeof-concat.ir
	@grep -q '^PUSH 4$$' $(BUILD)/sizeof-concat.ir
	@$(TARGET) 'int main(){ return sizeof("a\n"); }' > $(BUILD)/sizeof-escape.ir
	@grep -q '^PUSH 3$$' $(BUILD)/sizeof-escape.ir
	@$(TARGET) 'modul interrupt int f(int n, ...){ return n; } int main(){ return f(1,2); }' > $(BUILD)/func-attrs.ir
	@grep -q '^FUNC f 1 0 3$$' $(BUILD)/func-attrs.ir
	@grep -q '^FUNC main 0 0 0$$' $(BUILD)/func-attrs.ir
	@$(TARGET) 'int main(){ int i; i=5; for (i++; i < 7; ++i) putint(i); return 0; }' > $(BUILD)/for-init-incdec.ir
	@awk '/^DROP$$/{d=NR} /^LABEL L0$$/{if(d==NR-1)f=1} END{exit !f}' $(BUILD)/for-init-incdec.ir
	@grep -q '^OK$$' $(BUILD)/for-init-incdec.ir
	@$(TARGET) 'static const char* const g[2] = { "a", "b" }; char * const * pp; int main(){ char* const p = 0; return p == 0; }' > $(BUILD)/ptr-const.ir
	@grep -q '^GINITADDR g 1 __str1$$' $(BUILD)/ptr-const.ir
	@grep -q '^GLOBAL pp 0 p 0$$' $(BUILD)/ptr-const.ir
	@grep -q '^STOREP 0$$' $(BUILD)/ptr-const.ir
	@grep -q '^OK$$' $(BUILD)/ptr-const.ir
	@$(TARGET) 'int f(void){ static int a[2] = {1, -2}; static const char* s[] = { "x", "y" }; return a[1]; } int main(){ return f(); }' > $(BUILD)/static-local-list.ir
	@grep -q '^GINIT a 1 -2$$' $(BUILD)/static-local-list.ir
	@grep -q '^GARRAY s p 2 1$$' $(BUILD)/static-local-list.ir
	@grep -q '^GINITADDR s 1 __str1$$' $(BUILD)/static-local-list.ir
	@! grep -q '__static_init_' $(BUILD)/static-local-list.ir
	@grep -q '^OK$$' $(BUILD)/static-local-list.ir
	@if $(TARGET) 'int main(){ return (1; }' > $(BUILD)/invalid.ir 2> $(BUILD)/invalid.err; then exit 1; fi
	@grep -q '^FAIL$$' $(BUILD)/invalid.ir
	@echo 'qcir smoke test: OK'

clean:
	rm -rf $(BUILD)
