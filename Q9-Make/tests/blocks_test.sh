#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        blocks_test.sh
#
# Description: Tests for configurations composed from blocks: letters, wildcards, specificity,
#              conflicts, precedence of an explicit section, and the equivalence of
#              toolchains/qmake.blocks.conf with toolchains/qmake.conf.
# Owner:       afoe / cla
# Version:     0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-02| 0.10| Initial version                                                          | cla
# 26-12-04| 0.11| Q9 ARM64 configurations AQM, LQM, RQM, MQM in the equivalence check     | ada
#---------+-----+--------------------------------------------------------------------------+------

#-------------------------------------------------------------------------------------------------
# Function:    fail
# Description: Report a failed check and stop.
# Parameter:   $1                                      message
# Return:      does not return
#-------------------------------------------------------------------------------------------------
fail() { echo "blocks test FAILED: $1" >&2; exit 1; }

qmake=${1:-build/qmake}
case $qmake in /*) ;; *) qmake=$PWD/$qmake ;; esac
here=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/qmake-blocks.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
mkdir "$work/c"
printf '[global]\n' > "$work/q9makefile"
cd "$work" || exit 1

#-------------------------------------------------------------------------------------------------
# Function:    value
# Description: Print the value of one variable of a configuration loaded from the test directory c.
# Parameter:   $1                                      configuration name
#              $2                                      variable name
# Return:      the value on standard output
#-------------------------------------------------------------------------------------------------
value() { "$qmake" -C c --dump-config -P "$1" 2>&1 | sed -n "s/^$2 = //p"; }

cat > c/qmake.conf <<'EOF'
[letters: system]
A = macOS ARM64
Q = Q9 68K
[letters: compiler]
Q = QCC
[host: macOS ARM64]
HOST_CC = clang
[target: QCC * *]
TARGET_ABI = q9
[target: * Q9 68K]
TARGET_ARCH = 68k
[target: QCC Q9 68K]
TARGET_CPU = 68000
OUT = $(CONFIG)/out
EOF

# 1. letters and wildcards compose a configuration
[ "$(value AQQ HOST_CC)" = clang ]    || fail "host block not loaded"
[ "$(value AQQ TARGET_ABI)" = q9 ]    || fail "compiler wildcard block not loaded"
[ "$(value AQQ TARGET_ARCH)" = 68k ]  || fail "platform wildcard block not loaded"
[ "$(value AQQ TARGET_CPU)" = 68000 ] || fail "exact block not loaded"
[ "$(value AQQ OUT)" = AQQ/out ]      || fail "CONFIG not available in blocks"

# 2. two equally specific blocks that disagree are a conflict
printf '[host: macOS *]\nFROM = os\n[host: * ARM64]\nFROM = cpu\n' >> c/qmake.conf
out=$("$qmake" -C c --dump-config -P AQQ 2>&1)
case $out in *"conflicting values for FROM"*) ;; *) fail "conflict not reported" ;; esac

# 3. a more specific block resolves the conflict
printf '[host: macOS ARM64]\nFROM = exact\n' >> c/qmake.conf
[ "$(value AQQ FROM)" = exact ] || fail "conflict not resolved by a more specific block"

# 4. an explicit section with the name of the configuration disables the composition
printf '[AQQ]\nTARGET_ABI = explicit\n' >> c/qmake.conf
[ "$(value AQQ TARGET_ABI)" = explicit ] || fail "explicit section ignored"
[ -z "$(value AQQ TARGET_ARCH)" ]        || fail "explicit section was composed with blocks"

# 5. unknown letters leave the configuration empty instead of failing
[ -z "$(value ZZZ TARGET_ABI)" ] || fail "unknown letters produced values"

# 6. blocks equivalent to the explicit toolchain file, configuration by configuration
mkdir old new
cp "$here/toolchains/qmake.conf" old/qmake.conf
cp "$here/toolchains/qmake.blocks.conf" new/qmake.conf
export Q9SDK=/SDK EXT_CC=/ext/cc EXT_DEFS=/ext/defs EXT_LIBS=/ext/libs
checked=0
for name in ACA ACI ICI LGL RGR HGH WCW AQQ IQQ LQQ RQQ WQQ QQQ AQP LQP WQP PQP QQP LQV QMQ AQM LQM RQM MQM; do
    "$qmake" -C old --dump-config -P "$name" > "old_$name.txt" 2>&1 || fail "old $name"
    "$qmake" -C new --dump-config -P "$name" > "new_$name.txt" 2>&1 || fail "new $name"
    while IFS= read -r line; do
        grep -F -x -q -- "$line" "new_$name.txt" || fail "$name differs: $line"
    done < "old_$name.txt"
    checked=$((checked + 1))
done
[ "$checked" -eq 24 ] || fail "expected 24 equivalent configurations"
echo "qmake blocks test: OK ($checked configurations equivalent)"

