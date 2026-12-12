#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        x86_test.sh
#
# Description: qmod tests for Q9/x86: a valid module converts and checks, and every input that
#              would not be a loadable module is refused (absolute address, private data, no
#              kept relocations, object file, not ELF, damaged module). Needs clang and ld.lld;
#              skipped without them.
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
[ -d /opt/homebrew/opt/llvm/bin ] && PATH="/opt/homebrew/opt/llvm/bin:$PATH"
CC=${CC_X86:-clang}
LD=${LD_X86:-ld.lld}
if ! command -v "$CC" > /dev/null 2>&1 || ! command -v "$LD" > /dev/null 2>&1; then
    echo "x86_test: skipped ($CC or $LD not found)"
    exit 0
fi

work="${TMPDIR:-/tmp}/qmod-x86-$$"
mkdir "$work"
trap 'rm -rf "$work"' EXIT HUP INT TERM
failures=0

# build NAME [defines...] [--no-relocs]: assemble and link the test module
build() {
    name=$1
    shift
    keep="--emit-relocs"
    defines=""
    for arg in "$@"; do
        if [ "$arg" = --no-relocs ]; then keep=""; else defines="$defines $arg"; fi
    done
    # shellcheck disable=SC2086
    "$CC" --target=i386-unknown-none-elf -march=i386 $defines -c "$here/x86_module.S" \
        -o "$work/$name.o"
    # shellcheck disable=SC2086
    "$LD" -m elf_i386 -static $keep --image-base=0 -Ttext=0 -e mod_start \
        -o "$work/$name.elf" "$work/$name.o"
}

pass() { echo "ok    $1"; }
fail() { echo "FAIL  $1"; failures=$((failures + 1)); }

# expect_refused NAME INPUT PATTERN: qmod must fail and name the reason
expect_refused() {
    if "$qmod" -q -o "$work/out" "$2" 2> "$work/err"; then
        fail "$1 (accepted)"
    elif grep -q "$3" "$work/err"; then
        pass "$1"
    else
        fail "$1 (message: $(cat "$work/err"))"
    fi
}

build good
if "$qmod" -o "$work/good.mod" "$work/good.elf" > "$work/summary"; then
    grep -q '^qmodtest .*type 01/01' "$work/summary" && pass "valid module converts" ||
        fail "valid module summary: $(cat "$work/summary")"
else
    fail "valid module converts"
fi
"$qmod" -q --check "$work/good.mod" && pass "--check accepts the module" ||
    fail "--check accepts the module"
OBJCOPY=${OBJCOPY_X86:-llvm-objcopy}
if command -v "$OBJCOPY" > /dev/null 2>&1; then
    "$OBJCOPY" -O binary --only-section=.text "$work/good.elf" "$work/good.text"
    text=$(wc -c < "$work/good.text" | tr -d ' ')
    size=$(wc -c < "$work/good.mod" | tr -d ' ')
    head -c "$text" "$work/good.mod" > "$work/good.head"
    # Everything after the header is .text unchanged; the module adds only the 4-byte trailer.
    if [ "$size" -eq $((text + 4)) ] && cmp -s "$work/good.head" "$work/good.text" 88 88; then
        pass "module is .text plus trailer"
    else
        fail "module is .text plus trailer (text $text, module $size)"
    fi
fi

build absolute -DBAD_ABSOLUTE
expect_refused "absolute address refused" "$work/absolute.elf" "R_386_32"
build data -DBAD_DATA
expect_refused "private data section refused" "$work/data.elf" "allocated section .data"
build norelocs --no-relocs
expect_refused "missing --emit-relocs refused" "$work/norelocs.elf" "emit-relocs"
expect_refused "object file refused" "$work/good.o" "not an object file"
expect_refused "non-ELF input refused" "$here/x86_module.S" "not an ELF file"

# Header from options: a reserved head plus options gives the same module as the header macros.
build reserved -DNOHEADER
if "$qmod" -q --entry mod_entry --data 256 --stack 4096 -o "$work/reserved.mod" \
        "$work/reserved.elf" 2> "$work/err" && cmp -s "$work/reserved.mod" "$work/good.mod"; then
    pass "reserved head + options = module of the header macros"
else
    fail "reserved head + options ($(cat "$work/err"))"
fi
expect_refused "reserved head without entry refused" "$work/reserved.elf" "give --entry"
build noname -DNOHEADER -DNONAME
if "$qmod" --name appended --entry mod_entry -o "$work/noname.mod" "$work/noname.elf" \
        > "$work/summary" 2> "$work/err" &&
   grep -q '^appended .*type 01/01' "$work/summary"; then
    pass "--name appends the name"
else
    fail "--name appends the name ($(cat "$work/err" "$work/summary"))"
fi
expect_refused "reserved head without name refused" "$work/noname.elf" "give --name"
if "$qmod" --type driver --lang object --attr 0xa0 --rev 2 --edition 7 --data 64 \
        -o "$work/fields.mod" "$work/good.elf" > "$work/summary" 2> "$work/err" &&
   grep -q 'type 0e/01' "$work/summary" &&
   [ "$(od -An -tx1 -j 20 -N 4 "$work/fields.mod" | tr -d ' \n')" = 02a00700 ] &&
   [ "$(od -An -tu4 -j 44 -N 4 "$work/fields.mod" | tr -d ' \n')" = 64 ]; then
    pass "--type --lang --attr --rev --edition --data set their fields"
else
    fail "header fields ($(cat "$work/err" "$work/summary"))"
fi

# Damage one byte of the code: the CRC must catch it.
cp "$work/good.mod" "$work/bad.mod"
printf '\377' | dd of="$work/bad.mod" bs=1 seek=100 conv=notrunc 2> /dev/null
if "$qmod" -q --check "$work/bad.mod" 2> "$work/err"; then
    fail "damaged module refused (accepted)"
else
    grep -q "CRC wrong" "$work/err" && pass "damaged module refused" ||
        fail "damaged module refused (message: $(cat "$work/err"))"
fi

if [ "$failures" -ne 0 ]; then
    echo "x86_test: $failures failure(s)"
    exit 1
fi
echo "x86_test: all checks passed"
