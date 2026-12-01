#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        multi.sh
#
# Description: Reference test with several psects in one module: the sources in tests/multi/ are
#              linked together; mmain.a is the root psect, msub.a a subroutine with its own data
#              and a global name. They are not in tests/ because difftest.sh links every file
#              there on its own.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-04| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QL68="$PWD/build/ql68k"
[ -x "$QL68" ] || { echo "ERROR: build/ql68k missing -- run 'make' first"; exit 2; }
q9_need_ref

TMP="${KEEP:-$(mktemp -d /tmp/ql68-multi.XXXXXX)}"
mkdir -p "$TMP/l" "$TMP/q"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

cp tests/multi/*.a "$TMP/"
rofs=()
for f in tests/multi/*.a; do
	b="$(basename "$f" .a)"
	q9_ref_run "$TMP" "$Q9_REF_ASM" "$b.a -o=$b.r -q" >/dev/null 2>&1
	[ -s "$TMP/$b.r" ] || { echo "  the reference assembler fails on $b"; exit 1; }
	rofs+=("$b")
done

# mmain first -- the root psect must be the first input.
order=(mmain)
for b in "${rofs[@]}"; do
	[ "$b" = "mmain" ] || order+=("$b")
done

wl=""; ql=()
for b in "${order[@]}"; do wl="$wl $b.r"; ql+=("$TMP/$b.r"); done

echo "=== ql68k reference test, several psects (${#order[@]}) ==="
q9_ref_run "$TMP" "$Q9_REF_LINK" "${wl# } -O=l\\multi" >/dev/null 2>&1
[ -s "$TMP/l/multi" ] || { echo "  the reference linker fails"; exit 1; }
if ! "$QL68" "${ql[@]}" "-O=$TMP/q/multi" > "$TMP/msg" 2>&1; then
	echo "  ql68k aborts:"; sed 's/^/      /' "$TMP/msg" | head -3; exit 1
fi
if cmp -s "$TMP/l/multi" "$TMP/q/multi"; then
	echo "  multi          equal ($(wc -c < "$TMP/l/multi" | tr -d ' ') bytes)"
	echo
	echo "  1 equal, 0 different"
	exit 0
fi
echo "  multi          DIFFERENT:"
python3 tools/modcmp.py "$TMP/l/multi" "$TMP/q/multi" | sed 's/^/      /'
exit 1
