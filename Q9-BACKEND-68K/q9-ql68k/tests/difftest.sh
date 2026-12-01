#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        difftest.sh
#
# Description: Reference test of ql68k: every probe is assembled with the reference assembler,
#              linked by the reference linker and by ql68k, and the modules are compared byte for
#              byte. A module holds no date, so no timestamp handling is needed; the module name
#              comes from the output name, so both sides write the same base name.
#              Usage: tests/difftest.sh [probe.a ...]; KEEP=<dir> keeps the files.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-02| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck disable=SC1091
. ../../tools/target_env.sh
q9_need_ref
QL68="$PWD/build/ql68k"
[ -x "$QL68" ] || { echo "ERROR: build/ql68k missing -- run 'make' first"; exit 2; }

if [ -n "${KEEP:-}" ]; then
	mkdir -p "$KEEP" || exit 2
	TMP="$(mktemp -d "$KEEP/ql68-diff.XXXXXX")" || exit 2
else
	TMP="$(mktemp -d /tmp/ql68-diff.XXXXXX)" || exit 2
fi
mkdir -p "$TMP/l" "$TMP/q" || exit 2
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

files=("$@")
[ ${#files[@]} -gt 0 ] || files=(tests/*.a)

echo "=== ql68k reference test (${#files[@]} probes) ==="
ok=0
bad=0
errors=0
for f in "${files[@]}"; do
	base="$(basename "$f" .a)"
	if ! cp "$f" "$TMP/$base.a"; then
		errors=$((errors + 1))
		continue
	fi
	if ! q9_ref_run "$TMP" "$Q9_REF_ASM" "$base.a -o=$base.r -q" > "$TMP/$base.r68" 2>&1 ||
	   [ ! -s "$TMP/$base.r" ]; then
		echo "  $(printf '%-14s' "$base") the reference assembler failed"
		sed 's/^/      /' "$TMP/$base.r68" | head -3
		errors=$((errors + 1))
		continue
	fi
	if ! q9_ref_run "$TMP" "$Q9_REF_LINK" "$base.r -O=l\\$base" 2>&1 | tr -d '\r' > "$TMP/$base.l68" ||
	   [ ! -s "$TMP/l/$base" ]; then
		echo "  $(printf '%-14s' "$base") the reference linker fails:"
		sed 's/^/      /' "$TMP/$base.l68" | head -3
		errors=$((errors + 1))
		continue
	fi
	if ! "$QL68" "$TMP/$base.r" "-O=$TMP/q/$base" > "$TMP/$base.msg" 2>&1; then
		echo "  $(printf '%-14s' "$base") ql68k aborts:"
		sed 's/^/      /' "$TMP/$base.msg" | head -3
		bad=$((bad + 1))
		continue
	fi
	if cmp -s "$TMP/l/$base" "$TMP/q/$base"; then
		echo "  $(printf '%-14s' "$base") equal ($(wc -c < "$TMP/l/$base" | tr -d ' ') bytes)"
		ok=$((ok + 1))
	else
		echo "  $(printf '%-14s' "$base") DIFFERENT:"
		cmp "$TMP/l/$base" "$TMP/q/$base" | sed 's/^/      /'
		bad=$((bad + 1))
	fi
done
echo
echo "  $ok equal, $bad different, $errors reference or input errors"
[ -n "${KEEP:-}" ] && echo "  intermediate files: $TMP"
[ "$ok" -gt 0 ] && [ "$bad" -eq 0 ] && [ "$errors" -eq 0 ]
