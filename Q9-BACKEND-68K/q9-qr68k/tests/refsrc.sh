#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        refsrc.sh
#
# Description: Reference test on the driver sources of the reference installation: includes,
#              macros, conditional assembly, branch sizing and expressions with several external
#              terms. Assembles like the installation's makefiles do, from a port directory that
#              holds "defsfile", with -qb -u=. -u=<DEFS> -u=<MACROS>.
#              Usage: tests/refsrc.sh [file.a ...]; PORTDIR, DRVDIR, UEXTRA (extra search
#              directories), KEEP (keep files), HUNKS (differences shown).
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-03| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QR68="$PWD/build/qr68k"
TOOLS="$PWD/tools"
[ -x "$QR68" ] || { echo "ERROR: build/qr68k missing -- run 'make' first"; exit 2; }
q9_need_ref Q9_REF_SYS
REFSYS="$Q9_REF_SYS"
REF="$Q9_REF_ROOT"
: "${PORTDIR:=$REFSYS/68060/PORTS/MVME172/SCF}"
: "${DRVDIR:=$REFSYS/SRC/IO/SCF/DRVR}"

[ -f "$PORTDIR/defsfile" ] && [ -d "$DRVDIR" ] || q9_skip "$PORTDIR/defsfile or $DRVDIR missing"

TMP="${KEEP:-$(mktemp -d /tmp/qr68-refsrc.XXXXXX)}"
mkdir -p "$TMP"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

files=("$@")
if [ ${#files[@]} -eq 0 ]; then
	for f in "$DRVDIR"/*.a; do
		# Skip the "(2)" duplicates of the installation.
		case "$f" in *"("*) continue;; esac
		files+=("$f")
	done
fi

# Search paths must use the reference drive: with a Z: path the reference assembler falls back
# to its built-in DEFS directory.
UDEFS="$(q9_winpath "$REFSYS/SRC/DEFS")"
UMACS="$(q9_winpath "$REFSYS/SRC/MACROS")"
TMPWIN="$(q9_winpath "$TMP")"

# Extra search directories, once for the reference (Wine) and once for qr68k (Unix).
RXTRA=""
QXTRA=()
for d in ${UEXTRA:-}; do
	RXTRA="$RXTRA -u=$(q9_winpath "$d")"
	QXTRA+=("-u=$d")
done

echo "=== Reference drivers ($(printf '%d' ${#files[@]}) sources) ==="
ok=0
bad=0
skip=0
for f in "${files[@]}"; do
	base="$(basename "$f" .a)"
	src="$(q9_winpath "$f")"
	q9_ref_run "$PORTDIR" "$Q9_REF_ASM" "$src -o=$TMPWIN\\$base.r -qb -u=. -u=$UDEFS -u=$UMACS$RXTRA -aNODATAPORT" \
		> "$TMP/$base.r68" 2>&1
	if [ ! -f "$TMP/$base.r" ]; then
		echo "  $(printf '%-20s' "$base") the reference assembler fails itself -- skipped"
		skip=$((skip + 1))
		continue
	fi
	stamp="$(q9_rof_stamp "$TMP/$base.r")"
	if [ -z "$stamp" ]; then
		# The file exists but is empty: the reference assembler did not assemble it.
		echo "  $(printf '%-20s' "$base") the reference assembler fails itself: $(grep -m1 -o 'fatal:.*' "$TMP/$base.r68" | head -1)"
		skip=$((skip + 1))
		continue
	fi
	if ! (cd "$PORTDIR" && "$QR68" -qb -u=. "-u=$REFSYS/SRC/DEFS" \
		"-u=$REFSYS/SRC/MACROS" \
		${QXTRA[@]+"${QXTRA[@]}"} -aNODATAPORT "-fdate=$stamp" \
		"$f" "$TMP/$base.q") > "$TMP/$base.msg" 2>&1; then
		echo "  $(printf '%-20s' "$base") qr68k aborts:"
		sed 's/^/      /' "$TMP/$base.msg" | head -2
		bad=$((bad + 1))
		continue
	fi
	if python3 "$TOOLS/rofcmp.py" "$base:$TMP/$base.r:$TMP/$base.q" \
		| grep -q "equal ("; then
		ok=$((ok + 1))
	else
		echo "  $(printf '%-20s' "$base") DIFFERENT:"
		python3 "$TOOLS/rofhunks.py" "$TMP/$base.r" "$TMP/$base.q" \
			"${HUNKS:-4}" | sed 's/^/    /'
		bad=$((bad + 1))
	fi
done

echo
echo "  $ok equal, $bad different, $skip skipped"
exit $([ "$bad" -eq 0 ] && echo 0 || echo 1)
