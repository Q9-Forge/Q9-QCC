#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        blocks_test.sh
#
# Description: Tests for configurations composed from blocks: letters, wildcards, specificity,
#              conflicts, precedence of an explicit section, the equivalence of the block form
#              toolchains/qmake.conf with the former explicit sections (tests/qmake.explicit.conf),
#              and [target: COMPILER OS CPU] sections in a q9makefile.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-02| 0.10| Initial version                                                          | cla
# 26-12-04| 0.11| Q9 ARM64 configurations AQM, LQM, RQM, MQM in the equivalence check     | ada
# 26-12-11| 0.20| qmake.conf is the block form; AXQ, LXQ, WXQ checked as well; tests of    | cla
#         |     | [target: ...] sections in q9makefiles                                    |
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
cp "$here/tests/qmake.explicit.conf" old/qmake.conf
cp "$here/toolchains/qmake.conf" new/qmake.conf
export Q9SDK=/SDK EXT_CC=/ext/cc EXT_DEFS=/ext/defs EXT_LIBS=/ext/libs
checked=0
for name in ACA ACI ICI LGL RGR HGH WCW AQQ IQQ LQQ RQQ WQQ QQQ AQP LQP WQP PQP QQP LQV QMQ AQM LQM RQM MQM AXQ LXQ WXQ; do
    "$qmake" -C old --dump-config -P "$name" > "old_$name.txt" 2>&1 || fail "old $name"
    "$qmake" -C new --dump-config -P "$name" > "new_$name.txt" 2>&1 || fail "new $name"
    while IFS= read -r line; do
        # The former sections of the reference cross compiler set no host values (HOST_CC
        # stayed the default cc); the blocks take them from the workstation. Not used there.
        case "$name:$line" in ?XQ:HOST_CC\ =*|?XQ:HOST_CFLAGS\ =*) continue ;; esac
        grep -F -x -q -- "$line" "new_$name.txt" || fail "$name differs: $line"
    done < "old_$name.txt"
    checked=$((checked + 1))
done
[ "$checked" -eq 27 ] || fail "expected 27 equivalent configurations"

# 7. [target: COMPILER OS CPU] sections in a q9makefile
mkdir proj
cp "$here/toolchains/qmake.conf" proj/qmake.conf
cd proj || exit 1
cat > q9makefile <<'MAKEFILE'
[global]
APP = tool

[target: QCC Q9 68K]
all: out68k
out68k:
	echo 68k $(TARGET_ARCH)

[target: QCC Q9 X86]
all: outx86
outx86:
	echo x86 $(TARGET_ARCH)

[AQQ]
all: exact
exact:
	echo exact
MAKEFILE
rules() { "$qmake" -C . --dump-rules -P "$1" 2>&1; }
rules LQQ | grep -q '^out68k:' || fail "pattern section not selected for LQQ"
rules LQQ | grep -q 'echo 68k 68k' || fail "toolchain values not expanded in a pattern section"
rules LQQ | grep -q '# section \[target: QCC Q9 68K\]' || fail "selected section not reported"
rules AQP | grep -q 'echo x86 x86' || fail "pattern section of another target system not selected"
rules AQQ | grep -q '^exact:' || fail "exact section does not take precedence"
rules AQQ | grep -q '^out68k:' && fail "pattern loaded beside the exact section"
rules AQM | grep -q '^out' && fail "pattern applied to a target system it does not name"
configs=$("$qmake" -C . --list-configs)
for name in AQQ IQQ LQQ RQQ WQQ QQQ AQP LQP WQP PQP QQP; do
    printf '%s\n' "$configs" | grep -q -x "$name" || fail "configuration $name not generated"
done
printf '%s\n' "$configs" | grep -q -x AQM && fail "AQM generated without a matching section"
printf '%s\n' "$configs" | grep -q -x AGE && fail "AGE generated without a compiler block"
printf '[target: QCC Q9 *]\nwide:\n\techo wide\n' >> q9makefile
rules LQQ | grep -q '^out68k:' || fail "the more specific section must win"
rules AQM | grep -q '^wide:' || fail "wildcard section not selected for AQM"
printf '[target: QCC * ARM64]\nother:\n\techo other\n' >> q9makefile
rules AQM | grep -q 'both apply' || fail "two equally specific sections not reported"
cd .. || exit 1
echo "qmake blocks test: OK ($checked configurations equivalent, target sections)"

