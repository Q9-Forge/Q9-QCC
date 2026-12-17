#!/usr/bin/env bash
#--------------------------------------------------------------------------------------------------
# File:        golden.sh
#
# Description: Golden-file regression test for ql68k. Assembles the test sources with qr68k (fixed
#              object date), links them with a set of option combinations and compares each module
#              byte for byte with tests/expect/<case>. With --update the expected modules are
#              regenerated from the current build.
# Owner:       afoe / cla
# Version:     0.13
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-30| 0.10| Initial version (replaces the comparison runs against external tools)    | cla
# 26-12-17| 0.11| Raw binaries also at FE000000 (CB030 ROM; a base of $80000000 or more    | cla
#         |     | used to give a module)                                                   |
# 26-12-17| 0.12| trap: trap library (type 11), name after the code                        | cla
# 26-12-17| 0.13| multi_map.txt: link map (-s=) of a module with two psects                | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
QL68="$PWD/build/ql68k"
QR68="${QR68:-$PWD/../q9-qr68k/build/qr68k}"
EXPECT="$PWD/tests/expect"
STAMP="126,11,30,0,0,0"
[ -x "$QL68" ] || { echo "ERROR: $QL68 missing -- run 'make' first"; exit 2; }
[ -x "$QR68" ] || { echo "ERROR: $QR68 missing -- run 'make' in ../q9-qr68k first"; exit 2; }

update=0
[ "${1:-}" = "--update" ] && update=1
mkdir -p "$EXPECT"
TMP="$(mktemp -d /tmp/ql68-golden.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

ok=0
bad=0

# Assemble every test source once: tests/x.a -> $TMP/x.r, tests/raw/x.a -> $TMP/raw_x.r, ...
for f in tests/*.a tests/raw/*.a tests/multi/*.a tests/opt/*.a; do
	rel="${f#tests/}"
	key="$(printf '%s' "${rel%.a}" | tr '/' '_')"
	if ! "$QR68" "-fdate=$STAMP" "$f" "$TMP/$key.r" > "$TMP/$key.amsg" 2>&1; then
		echo "  assembling $f failed:"
		sed 's/^/      /' "$TMP/$key.amsg" | head -3
		exit 1
	fi
done

# check <case name> <ql68k options and inputs...>
check() {
	local name="$1"; shift
	mkdir -p "$TMP/out"
	if ! (cd "$TMP" && "$QL68" "$@" "-O=$TMP/out/$name") > "$TMP/$name.msg" 2>&1; then
		echo "  $name: ql68k failed:"
		sed 's/^/      /' "$TMP/$name.msg" | head -3
		bad=$((bad + 1)); return
	fi
	if [ $update -eq 1 ]; then
		cp "$TMP/out/$name" "$EXPECT/$name"
		ok=$((ok + 1))
	elif cmp -s "$TMP/out/$name" "$EXPECT/$name"; then
		ok=$((ok + 1))
	else
		echo "  $name ($*): differs from tests/expect/$name"
		cmp "$TMP/out/$name" "$EXPECT/$name" 2>&1 | head -1 | sed 's/^/      /'
		bad=$((bad + 1))
	fi
}

# Single objects.
for b in dat ref tiny trap; do
	check "$b" "$b.r"
done

# Raw binaries at three load bases; FE000000 is the CB030 ROM at the top of the address space.
for f in tests/raw/*.a; do
	b="$(basename "$f" .a)"
	for base in 0 1000 FE000000; do
		check "raw_$b$base" "-r=$base" "raw_$b.r"
	done
done

# Several psects; the root psect (mmain) must come first.
check multi multi_mmain.r multi_msub.r

# Link map (-s=): relative paths, so the title and the file names are the same on every run.
if (cd "$TMP" && "$QL68" multi_mmain.r multi_msub.r -O=mapmod -s=multi.map) > "$TMP/map.msg" 2>&1; then
	if [ $update -eq 1 ]; then
		cp "$TMP/multi.map" "$EXPECT/multi_map.txt"; ok=$((ok + 1))
	elif cmp -s "$TMP/multi.map" "$EXPECT/multi_map.txt"; then
		ok=$((ok + 1))
	else
		echo "  multi.map: differs from tests/expect/multi_map.txt"; bad=$((bad + 1))
	fi
else
	echo "  multi.map: ql68k failed"; sed 's/^/      /' "$TMP/map.msg" | head -3; bad=$((bad + 1))
fi

# Option combinations (input objects | options).
CASES="
od|
od|-M=1
od|-M=1K
od|-M=100
od|-M=100K
od|-b=2
od|-b=4
od|-b=8
od|-b=16
od|-x=2
od|-x=4
od|-x=8
od|-x=16
od|-S
od|-R=5
od|-R=255
od|-S -R=17
od|-b=8 -x=16
od|-M=4K -b=4 -S
od|-e=7
od|-t=os9_68k
oa ob|
oa ob|-b=2
oa ob|-b=4
oa ob|-b=8
oa ob|-b=16
oa ob|-x=8
oa ob|-M=2K
oa ob|-S -R=3
oa ob oc|
oa ob oc|-b=4
oa ob oc|-b=16
oa ob oc|-x=16
oa ob oc|-b=8 -x=8
"
n=0
while IFS='|' read -r rofs sw; do
	[ -n "$rofs" ] || continue
	n=$((n + 1))
	inputs=()
	for b in $rofs; do inputs+=("opt_$b.r"); done
	# shellcheck disable=SC2086
	check "opt$(printf '%02d' $n)" $sw "${inputs[@]}"
done <<< "$CASES"

echo "ql68k golden: $ok ok, $bad failed"
[ $bad -eq 0 ]
