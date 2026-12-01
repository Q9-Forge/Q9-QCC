#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        descs.sh
#
# Description: Reference test on the device descriptors of the reference installation, the
#              simplest real modules: no own code, but the full device header extension, a
#              library (sys.l) and about two dozen external references each. Linked as the
#              installation's makefile does: <desc>.r -l=<sys.l> -gu=0.0 -p=577 -O=<module>.
#              Usage: tests/descs.sh [name ...]; PORTDIR, DESCDIR, KEEP.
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
TOOLS="$PWD/tools"
[ -x "$QL68" ] || { echo "ERROR: build/ql68k missing -- run 'make' first"; exit 2; }
q9_need_ref Q9_REF_SYS
REFSYS="$Q9_REF_SYS"
REF="$Q9_REF_ROOT"
: "${PORTDIR:=$REFSYS/68060/PORTS/MVME172/SCF}"
: "${DESCDIR:=$REFSYS/SRC/IO/SCF/DESC}"
[ -d "$DESCDIR" ] || q9_skip "$DESCDIR missing"

TMP="${KEEP:-$(mktemp -d /tmp/ql68-desc.XXXXXX)}"
mkdir -p "$TMP/l" "$TMP/q"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

TMPWIN="$(q9_winpath "$TMP")"
DESCWIN="$(q9_winpath "$DESCDIR")"
DEFSWIN="$(q9_winpath "$REFSYS/SRC/DEFS")"
LIB="$REFSYS/68000/LIB/sys.l"
LIBWIN="$(q9_winpath "$LIB")"

names=("$@")
if [ ${#names[@]} -eq 0 ]; then
	for f in "$DESCDIR"/*.a; do
		case "$f" in *"("*) continue;; esac
		names+=("$(basename "$f" .a)")
	done
fi

echo "=== ql68k reference test, device descriptors (${#names[@]}) ==="
ok=0; bad=0; skip=0
for d in "${names[@]}"; do
	rm -f "$TMP/$d.r" "$TMP/l/$d" "$TMP/q/$d"
	q9_ref_run "$PORTDIR" "$Q9_REF_ASM" "$DESCWIN\\$d.a -o=$TMPWIN\\$d.r -q -u=. -u=$DEFSWIN" >/dev/null 2>&1
	if [ ! -s "$TMP/$d.r" ]; then
		skip=$((skip + 1)); continue
	fi
	q9_ref_run "$TMP" "$Q9_REF_LINK" "$d.r -l=$LIBWIN -gu=0.0 -p=577 -O=l\\$d" >/dev/null 2>&1
	if [ ! -s "$TMP/l/$d" ]; then
		skip=$((skip + 1)); continue
	fi
	if ! "$QL68" "$TMP/$d.r" "-l=$LIB" -gu=0.0 -p=577 "-O=$TMP/q/$d" > "$TMP/$d.msg" 2>&1; then
		echo "  $(printf '%-12s' "$d") ql68k aborts:"
		sed 's/^/      /' "$TMP/$d.msg" | head -2
		bad=$((bad + 1)); continue
	fi
	if cmp -s "$TMP/l/$d" "$TMP/q/$d"; then
		ok=$((ok + 1))
	else
		echo "  $(printf '%-12s' "$d") DIFFERENT:"
		python3 "$TOOLS/modcmp.py" "$TMP/l/$d" "$TMP/q/$d" | sed 's/^/      /' | head -6
		bad=$((bad + 1))
	fi
done
echo
echo "  $ok equal, $bad different, $skip skipped"
[ -n "${KEEP:-}" ] && echo "  intermediate files: $TMP"
exit $([ "$bad" -eq 0 ] && echo 0 || echo 1)
