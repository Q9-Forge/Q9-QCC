#!/usr/bin/env bash
#--------------------------------------------------------------------------------------------------
# File:        golden.sh
#
# Description: Golden-file regression test for the 68k qclib.
#              1. Builds qclib.l and q9_start.r in a scratch copy with a fixed object date and
#                 compares every library member, the library and the startup object byte for
#                 byte with tests/expect/lib/.
#              2. Compiles and links every tests/*.c with qcc -o (repository build of qclib) and
#                 compares each module byte for byte with tests/expect/<name>.
#              3. Links every tests/*.c once more with qcc --regabi against the same library
#                 (no golden file; the link must succeed, so both conventions find every name).
#              QCC_LIBDIR points qcc at the repository build, also when Q9SDK is set.
#              With --update the expected files are regenerated from the current build.
# Owner:       afoe / cla
# Version:     0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-30| 0.10| Initial version (replaces the runs on the emulated target)               | cla
# 26-12-02| 0.11| The library copy also takes ../common                                    | cla
# 26-12-06| 0.12| QCC_LIBDIR = repository build; link check of every test with --regabi   | ada
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
LIB="$PWD"
REPO="$(cd ../.. && pwd)"
QR68="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QCC="$REPO/Q9-QCC/build/qcc"
EXPECT="$LIB/tests/expect"
STAMP="126,11,30,0,0,0"
[ -x "$QR68" ] || { echo "ERROR: $QR68 missing -- run 'make' in q9-qr68k first"; exit 2; }
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }

update=0
[ "${1:-}" = "--update" ] && update=1
mkdir -p "$EXPECT/lib"
TMP="$(mktemp -d /tmp/qclib-golden.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

ok=0
bad=0
# compare <produced file> <expected file>
compare() {
	if [ $update -eq 1 ]; then
		cp "$1" "$2"; ok=$((ok + 1))
	elif cmp -s "$1" "$2"; then
		ok=$((ok + 1))
	else
		echo "  $(basename "$2"): differs from ${2#$LIB/}"
		cmp "$1" "$2" 2>&1 | head -1 | sed 's/^/      /'
		bad=$((bad + 1))
	fi
}

# 1. Library build with a fixed object date in a scratch copy.
printf '#!/bin/sh\nexec "%s" -fdate=%s "$@"\n' "$QR68" "$STAMP" > "$TMP/qr68fixed"
chmod +x "$TMP/qr68fixed"
mkdir -p "$TMP/lib"
cp -R Makefile src startup "$TMP/lib/"
cp -R ../common "$TMP/common"          # the shared C sources (../common from the copy)
if ! make -s -C "$TMP/lib" FORGE="$(dirname "$REPO")" QCC="$REPO" QR68="$TMP/qr68fixed" \
		> "$TMP/make.log" 2>&1; then
	echo "  library build failed:"; tail -5 "$TMP/make.log" | sed 's/^/      /'
	exit 1
fi
for f in "$TMP"/lib/build/*.r "$TMP/lib/build/qclib.l"; do
	compare "$f" "$EXPECT/lib/$(basename "$f")"
done

# 2. Test programs through the whole chain (qcc -o with the repository build of qclib).
make -s all > "$TMP/make2.log" 2>&1 || { echo "  repository qclib build failed"; exit 1; }
# with Q9SDK set, qcc would otherwise link against the staged library of the SDK
export QCC_LIBDIR="$LIB/build"
for c in tests/*.c; do
	name="$(basename "$c" .c)"
	case "$name" in ctime_ours|ctime_ref) continue ;; esac   # host-only tests (ctime_host.sh)
	mkdir -p "$TMP/mod"
	if ! (cd "$REPO/Q9-QCC" && "$QCC" -o "$TMP/mod/$name" "$LIB/$c") > "$TMP/$name.log" 2>&1; then
		echo "  $name: qcc -o failed:"; grep -v peephole "$TMP/$name.log" | head -3 | sed 's/^/      /'
		bad=$((bad + 1)); continue
	fi
	compare "$TMP/mod/$name" "$EXPECT/$name"
done

for c in tests/*.c; do
	name="$(basename "$c" .c)"
	case "$name" in ctime_ours|ctime_ref) continue ;; esac
	mkdir -p "$TMP/regabi"
	if (cd "$REPO/Q9-QCC" && "$QCC" --regabi -o "$TMP/regabi/$name" "$LIB/$c") > "$TMP/$name.regabi.log" 2>&1 &&
	   [ -s "$TMP/regabi/$name" ]; then
		ok=$((ok + 1))
	else
		echo "  $name: qcc --regabi -o failed:"; grep -v peephole "$TMP/$name.regabi.log" | head -3 | sed 's/^/      /'
		bad=$((bad + 1))
	fi
done

echo "qclib golden: $ok ok, $bad failed"
[ $bad -eq 0 ]
