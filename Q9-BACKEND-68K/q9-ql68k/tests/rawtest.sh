#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        rawtest.sh
#
# Description: Reference test of the raw binary output (-r=<base>). The probes in tests/raw/
#              cover the cases the pointer lists depend on: no pointers, only code, only data,
#              both kinds, one to three of them; the base is 0 and $1000, which shows that it
#              acts on code references in code only.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-05| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QL68="$PWD/build/ql68k"
[ -x "$QL68" ] || { echo "ERROR: build/ql68k missing -- run 'make' first"; exit 2; }
q9_need_ref

TMP="${KEEP:-$(mktemp -d /tmp/ql68-raw.XXXXXX)}"
mkdir -p "$TMP/l" "$TMP/q"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

echo "=== ql68k reference test, raw binary output ==="
ok=0
bad=0
for f in tests/raw/*.a; do
	b="$(basename "$f" .a)"
	cp "$f" "$TMP/"
	q9_ref_run "$TMP" "$Q9_REF_ASM" "$b.a -o=$b.r -q" >/dev/null 2>&1
	[ -s "$TMP/$b.r" ] || { echo "  $b: the reference assembler fails"; bad=$((bad + 1)); continue; }
	for base in 0 1000; do
		q9_ref_run "$TMP" "$Q9_REF_LINK" "-r=$base $b.r -O=l\\$b$base" >/dev/null 2>&1
		if [ ! -s "$TMP/l/$b$base" ]; then
			echo "  $b -r=$base: the reference linker fails"
			bad=$((bad + 1)); continue
		fi
		if ! "$QL68" "-r=$base" "$TMP/$b.r" "-O=$TMP/q/$b$base" > "$TMP/$b.msg" 2>&1; then
			echo "  $(printf '%-8s' "$b -r=$base") ql68k aborts:"
			sed 's/^/      /' "$TMP/$b.msg" | head -2
			bad=$((bad + 1)); continue
		fi
		if cmp -s "$TMP/l/$b$base" "$TMP/q/$b$base"; then
			ok=$((ok + 1))
		else
			echo "  $(printf '%-14s' "$b -r=$base") DIFFERENT"
			echo "      ref: $(xxd -p "$TMP/l/$b$base" | tr -d '\n')"
			echo "      own: $(xxd -p "$TMP/q/$b$base" | tr -d '\n')"
			bad=$((bad + 1))
		fi
	done
done
echo
echo "  $ok equal, $bad different"
exit $([ "$bad" -eq 0 ] && echo 0 || echo 1)
