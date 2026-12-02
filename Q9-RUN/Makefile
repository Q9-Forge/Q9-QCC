#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Build and test the stack IR interpreter.
# Owner:       Q9-Forge
# Version:     0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-29| 0.10| Document build and run the heap-bound regression                          | codex
# 26-12-01| 0.11| Run the line-ending regression                                           | cla
# 26-12-02| 0.12| Run the examples against qccvm                                           | cla
#---------+-----+--------------------------------------------------------------------------+------
CC ?= clang
CFLAGS = -std=c99 -Wall -Wextra -O2 -D_POSIX_C_SOURCE=200809L
LDFLAGS = 

BUILD_DIR = build
SOURCE_DIR = src
TEST_DIR = tests

SOURCES = $(filter-out $(SOURCE_DIR)/qrun_all.c,$(wildcard $(SOURCE_DIR)/*.c))
HEADERS = $(wildcard $(SOURCE_DIR)/*.h)
OBJECTS = $(SOURCES:$(SOURCE_DIR)/%.c=$(BUILD_DIR)/%.o)

TESTS = $(wildcard $(TEST_DIR)/*.c)
TEST_EXES = $(TESTS:$(TEST_DIR)/%.c=$(BUILD_DIR)/test_%)

TARGET = $(BUILD_DIR)/qrun

.PHONY: all clean test help

all: $(TARGET)

$(BUILD_DIR):
	@mkdir -p $@

$(BUILD_DIR)/%.o: $(SOURCE_DIR)/%.c $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJECTS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(OBJECTS) $(LDFLAGS) -o $@
	@echo "✓ Built: $@"

$(BUILD_DIR)/test_%: $(TEST_DIR)/test_%.c $(OBJECTS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(TEST_DIR)/test_$*.c $(filter-out $(BUILD_DIR)/qrun_main.o,$(OBJECTS)) -o $@

test: $(TARGET) $(TEST_EXES)
	@echo "Running tests..."
	@for test in $(TEST_EXES); do \
		echo "  $$test"; \
		$$test || exit 1; \
	done
	@sh tests/heap_bounds.sh $(TARGET)
	@sh tests/line_endings.sh $(TARGET) examples/04_structs.ir
	@sh tests/examples.sh $(TARGET)
	@echo "✓ All tests passed"

clean:
	rm -rf $(BUILD_DIR)
	@echo "✓ Cleaned"

help:
	@echo "Q9-Run IR Interpreter"
	@echo "Targets:"
	@echo "  all    - Build qrun binary"
	@echo "  test   - Run unit tests"
	@echo "  clean  - Remove build output"
	@echo "  help   - Show this message"
