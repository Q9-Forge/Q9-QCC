#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        esp32_test.sh
#
# Description: Tests of the ESP32 profile of qmod with modules built from tests/esp32_module.S:
#              a loadable module (QXR1 table with a code and a constant pointer, a label
#              difference in the header), the same module as resident module, and the refusal of
#              a .data section and of a file linked without --emit-relocs.
#              Usage: esp32_test.sh <qmod>   (compiler: Q9E_CC, else xtensa-esp32-elf-gcc)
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
set -eu

qmod=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
here=$(cd "$(dirname "$0")" && pwd)
CC=${Q9E_CC:-xtensa-esp32-elf-gcc}
if ! command -v "$CC" > /dev/null 2>&1; then
    echo "esp32_test: skipped ($CC not found; set Q9E_CC)"
    exit 0
fi

work="${TMPDIR:-/tmp}/qmod-esp32-$$"
mkdir "$work"
trap 'rm -rf "$work"' EXIT HUP INT TERM
failures=0

# build NAME [defines...] [--no-relocs]: assemble and link the test module
build() {
    name=$1
    shift
    keep="-Wl,--emit-relocs"
    defines=""
    for arg in "$@"; do
        if [ "$arg" = --no-relocs ]; then keep=""; else defines="$defines $arg"; fi
    done
    # shellcheck disable=SC2086
    "$CC" $defines -c "$here/esp32_module.S" -o "$work/$name.o"
    "$CC" -nostdlib $keep -T "$here/esp32.ld" -o "$work/$name.elf" "$work/$name.o"
}

pass() { echo "ok    $1"; }
fail() { echo "FAIL  $1"; failures=$((failures + 1)); }

# word MODULE OFFSET: little-endian 32-bit word of a module, in hexadecimal
word() {
    od -An -tx4 -j "$2" -N 4 "$1" | tr -d ' \n'
}

# expect_refused NAME PATTERN: qmod must refuse NAME.elf and name the reason
expect_refused() {
    if "$qmod" -q -o "$work/out" "$work/$1.elf" 2> "$work/err"; then
        fail "$1 refused (accepted)"
    elif grep -q "$2" "$work/err"; then
        pass "$1 refused"
    else
        fail "$1 refused (message: $(cat "$work/err"))"
    fi
}

build good
if "$qmod" -q -o "$work/good.mod" "$work/good.elf" 2> "$work/err" &&
   "$qmod" -q --check "$work/good.mod"; then
    m=$work/good.mod
    text=$(( 0x$(word "$m" 76) ))
    table=$(( 0x$(word "$m" 80) ))
    entry=$(( 0x$(word "$m" 36) ))
    pairs="$(word "$m" $table) $(word "$m" $((table + 4))) $(word "$m" $((table + 8)))"
    pairs="$pairs $(word "$m" $((table + 12))) $(word "$m" $((table + 16)))"
    expect=$(printf '00000002 %08x %08x %08x 00000008' "$text" $((0x80000000 + entry)) $((text + 4)))
    size=$(wc -c < "$m" | tr -d ' ')
    if [ "$(word "$m" 72)" = 31525851 ] && [ "$pairs" = "$expect" ] &&
       [ "$size" -eq $((table + 4 + 16 + 4)) ]; then
        pass "loadable module: QXR1 table with code and constant pointer, trailer after it"
    else
        fail "loadable module (marker $(word "$m" 72), pairs $pairs, expected $expect, size $size)"
    fi
else
    fail "loadable module converts ($(cat "$work/err"))"
fi

if "$qmod" -q --resident -o "$work/resident.mod" "$work/good.elf" 2> "$work/err" &&
   "$qmod" -q --check "$work/resident.mod"; then
    [ "$(word "$work/resident.mod" 72)" = 3f400000 ] && pass "resident module: no QXR1 table, data-bus address kept" ||
        fail "resident module ($(word "$work/resident.mod" 72))"
else
    fail "resident module converts ($(cat "$work/err"))"
fi

# Header from options: the ELF entry, q9a_module_name and the defaults (data 256, stack 4096,
# resident: data-bus address from .rodata) give the same modules as the written header.
build reserved -DNOHEADER
if "$qmod" -q -o "$work/reserved.mod" "$work/reserved.elf" 2> "$work/err" &&
   cmp -s "$work/reserved.mod" "$work/good.mod" &&
   "$qmod" -q --resident -o "$work/reserved_resident.mod" "$work/reserved.elf" 2>> "$work/err" &&
   cmp -s "$work/reserved_resident.mod" "$work/resident.mod"; then
    pass "reserved head = written header (loadable and resident)"
else
    fail "reserved head ($(cat "$work/err"))"
fi
if "$qmod" -q --name named -o "$work/named.mod" "$work/good.elf" 2> "$work/err" &&
   "$qmod" --check "$work/named.mod" | grep -q '^named ' &&
   [ $(( 0x$(word "$work/named.mod" 12) )) -lt $(( 0x$(word "$work/named.mod" 80) )) ]; then
    pass "--name lies in the constants, before the QXR1 table"
else
    fail "--name before the table ($(cat "$work/err"))"
fi

build data -DDATA
expect_refused data "allocated section .data"
build norelocs --no-relocs
expect_refused norelocs "no relocations"

if [ "$failures" -ne 0 ]; then
    echo "esp32_test: $failures check(s) failed"
    exit 1
fi
echo "esp32_test: all checks passed"
