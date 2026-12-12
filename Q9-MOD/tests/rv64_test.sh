#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        rv64_test.sh
#
# Description: Tests of the RV64 profile of qmod with modules built from tests/rv64_module.S:
#              a valid module, an AUIPC shared by a load and a store, two data windows, the
#              window end -2048 with an explicit bias, initialised pointers, and the refusal of
#              a separate constant section and of a file linked without --emit-relocs.
#              Usage: rv64_test.sh <qmod>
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
CC=${CC_RV64:-clang}
LD=${LD_RV64:-ld.lld}
if ! command -v "$CC" > /dev/null 2>&1 || ! command -v "$LD" > /dev/null 2>&1 ||
   ! "$CC" --target=riscv64-unknown-elf -c -x assembler /dev/null -o /dev/null 2> /dev/null; then
    echo "rv64_test: skipped ($CC with RISC-V or $LD not found)"
    exit 0
fi

work="${TMPDIR:-/tmp}/qmod-rv64-$$"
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
    "$CC" --target=riscv64-unknown-elf -march=rv64ima -mabi=lp64 -mno-relax $defines \
        -c "$here/rv64_module.S" -o "$work/$name.o"
    # shellcheck disable=SC2086
    "$LD" -m elf64lriscv -static --no-relax $keep -T "$here/rv64.ld" -o "$work/$name.elf" \
        "$work/$name.o"
}

pass() { echo "ok    $1"; }
fail() { echo "FAIL  $1"; failures=$((failures + 1)); }

# word MODULE OFFSET: little-endian 32-bit word of a module, in hexadecimal
word() {
    od -An -tx4 -j "$2" -N 4 "$1" | tr -d ' \n'
}

# convert NAME [qmod options]: qmod must accept the module
convert() {
    name=$1
    shift
    if "$qmod" -q "$@" -o "$work/$name.mod" "$work/$name.elf" 2> "$work/err" &&
       "$qmod" -q --check "$work/$name.mod"; then
        return 0
    fi
    fail "$name converts ($(cat "$work/err"))"
    return 1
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

# addi rd,s11,0 = (27 << 15) | (rd << 7) | 0x13
ADDI_A1_S11=000d8593
ADDI_A2_S11=000d8613
ADDI_A2_GP=00018613

build good
if convert good; then
    [ "$(word "$work/good.mod" 0 | cut -c5-8)" = 5652 ] && [ "$(word "$work/good.mod" 88)" = $ADDI_A1_S11 ] &&
        pass "valid module: sync \$5652, AUIPC -> addi a1,s11,0" ||
        fail "valid module layout ($(word "$work/good.mod" 0) $(word "$work/good.mod" 88))"
fi

build shared -DSHARED
if convert shared; then
    [ "$(word "$work/shared.mod" 88)" = $ADDI_A1_S11 ] && pass "AUIPC shared by load and store is rewritten once" ||
        fail "shared AUIPC ($(word "$work/shared.mod" 88))"
fi

build far -DFAR
if convert far; then
    [ "$(word "$work/far.mod" 72)" = 00001000 ] && [ "$(word "$work/far.mod" 96)" = $ADDI_A2_GP ] &&
        pass "two data windows: second bias \$1000 through gp" ||
        fail "two windows (bias2 $(word "$work/far.mod" 72), insn $(word "$work/far.mod" 96))"
fi
if convert far --data-bias 6144; then
    # lw a3,-2048(a2): the immediate is bits 31..20 = $800
    imm=$(word "$work/far.mod" 100 | cut -c1-3)
    [ "$(word "$work/far.mod" 96)" = $ADDI_A2_S11 ] && [ "$imm" = 800 ] &&
        pass "explicit bias reaches the window end -2048" ||
        fail "window end -2048 (insn $(word "$work/far.mod" 96), imm $imm)"
fi

build pointer -DPOINTER
if convert pointer; then
    idata=$(( 0x$(word "$work/pointer.mod" 52) ))
    idref=$(( 0x$(word "$work/pointer.mod" 56) ))
    code=$(word "$work/pointer.mod" $((idata + 16)))
    lists=$(od -An -tx2 -j "$idref" -N 20 "$work/pointer.mod" | tr -s ' \n' ' ' | sed 's/^ //;s/ $//')
    [ "$code" = 00000058 ] && [ "$lists" = "0000 0001 0008 0000 0000 0000 0001 0010 0000 0000" ] &&
        pass "initialised pointers: code offset \$58, reference lists" ||
        fail "initialised pointers (code $code, lists $lists)"
fi

if "$qmod" --name rvname --type driver --edition 3 --entry q9a_program_entry --data 64 \
        -o "$work/options.mod" "$work/good.elf" > "$work/summary" 2> "$work/err" &&
   grep -q '^rvname .*type 0e/01  exec 0058' "$work/summary"; then
    pass "header options: --name --type --edition --entry --data"
else
    fail "header options ($(cat "$work/err" "$work/summary"))"
fi
if "$qmod" -q --data 4 -o "$work/out" "$work/good.elf" 2> "$work/err"; then
    fail "--data below the private data refused (accepted)"
else
    grep -q "smaller than the private data" "$work/err" && pass "--data below the private data refused" ||
        fail "--data below the private data refused ($(cat "$work/err"))"
fi

build rodata -DRODATA
expect_refused rodata "unsupported allocated section"
build norelocs --no-relocs
expect_refused norelocs "no relocations"

if [ "$failures" -ne 0 ]; then
    echo "rv64_test: $failures check(s) failed"
    exit 1
fi
echo "rv64_test: all checks passed"
