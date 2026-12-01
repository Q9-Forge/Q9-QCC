#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        sdkdiff.sh
#
# Description: Reference test over the whole reference installation, with the assembler calls
#              its makefiles really use. "<make> -nn -u" prints the commands instead of running
#              them and descends into sub-makes; MWMAKEOPTS=-u makes those rebuild everything.
#              Every assembler line is replayed with its own flags, search directories and -a
#              definitions, the output goes to a temporary directory; nothing is written into the
#              installation. Usage: tests/sdkdiff.sh [dir ...]; KEEP=<dir> keeps the files,
#              HUNKS=<n> sets the number of differences shown.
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
QR68="$PWD/build/qr68k"
TOOLS="$PWD/tools"
[ -x "$QR68" ] || { echo "ERROR: build/qr68k missing -- run 'make' first"; exit 2; }
q9_need_ref Q9_REF_MAKE Q9_REF_SYS
REFSYS="$Q9_REF_SYS"
REF="$Q9_REF_ROOT"
[ -d "$REFSYS" ] || q9_skip "$REFSYS missing"

TMP="${KEEP:-$(mktemp -d /tmp/qr68-sdk.XXXXXX)}"
mkdir -p "$TMP"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

# Windows path from a makefile -> Unix, for qr68k.
unwin() { printf '%s' "$1" | sed 's#\\#/#g'; }

dirs=("$@")
if [ ${#dirs[@]} -eq 0 ]; then
	while IFS= read -r mf; do
		case "$mf" in *"("*) continue;; esac
		dirs+=("$(dirname "$mf")")
	done < <(find "$REFSYS" -name makefile -not -path "*/(*" | sort)
	# Two directories only have "*.make" files and no "makefile"; without them half of the
	# clock group would be missing.
	while IFS= read -r mk; do
		md="$(dirname "$mk")"
		[ -f "$md/makefile" ] && continue
		case " ${dirs[*]} " in *" $md "*) continue;; esac
		dirs+=("$md")
	done < <(find "$REFSYS" -name "*.make" -not -path "*/(*" \
		-not -name "*(*" | sort)
fi

echo "=== Reference installation test, calls from the makefiles (${#dirs[@]} directories) ==="

ok=0; bad=0; skip=0; dup=0; ndirs=0; ncmd=0
: > "$TMP/different"
: > "$TMP/skipped"
: > "$TMP/duplicate"
: > "$TMP/checked"

for d in "${dirs[@]}"; do
	# Without a "makefile", run the single "*.make" files.
	mkfiles=("")
	if [ ! -f "$d/makefile" ]; then
		mkfiles=()
		for mk in "$d"/*.make; do
			[ -f "$mk" ] || continue
			case "$mk" in *"("*) continue;; esac
			mkfiles+=("-f=$(basename "$mk")")
		done
		[ ${#mkfiles[@]} -gt 0 ] || continue
	fi
	ndirs=$((ndirs + 1))
	# Collect the commands; errors of the dry run do not matter, only the assembler lines.
	: > "$TMP/cmds"
	for mkf in "${mkfiles[@]}"; do
		q9_ref_run "$d" MWMAKEOPTS=-u "$Q9_REF_MAKE" "-nn -u $mkf" \
			2>/dev/null | tr -d '\r' | grep -E "^[[:space:]]*$Q9_REF_ASM([[:space:]]|\$)" >> "$TMP/cmds" || true
	done
	[ -s "$TMP/cmds" ] || continue
	# The same line may come from several "*.make" files.
	sort -u "$TMP/cmds" -o "$TMP/cmds"

	while IFS= read -r line; do
		ncmd=$((ncmd + 1))
		# shellcheck disable=SC2086
		set -- $line
		shift                       # the assembler name itself
		rargs=(); qargs=(); src=""; out=""
		for a in "$@"; do
			case "$a" in
			-o=*|-O=*) out="${a#*=}";;
			-u=*)      rargs+=("$a"); qargs+=("-u=$(unwin "${a#-u=}")");;
			-*)        rargs+=("$a"); qargs+=("$a");;
			*)         if [ -z "$src" ]; then src="$a"; else src="BROKEN"; fi;;
			esac
		done
		if [ -z "$src" ] || [ "$src" = "BROKEN" ] || [ -z "$out" ]; then
			echo "  ? line not usable: $line" >> "$TMP/skipped"
			skip=$((skip + 1)); continue
		fi
		base="$(basename "$(unwin "$out")" .r)"
		tag="$ncmd-$base"
		usrc="$(unwin "$src")"
		if [ ! -f "$d/$usrc" ]; then
			# "<make> -nn" prints the commands of sub-makes with THEIR working directory.
			# Each directory with a makefile is visited by itself, so this is a duplicate,
			# not a gap -- shown by finding the source relative to a sub-directory.
			found=""
			for sub in "$d"/*/; do
				[ -f "$sub$usrc" ] && { found="$sub"; break; }
			done
			if [ -n "$found" ]; then
				echo "  = $base: from a sub-make ($found), checked there" >> "$TMP/duplicate"
				dup=$((dup + 1))
			else
				echo "  ? source not found: $d/$usrc" >> "$TMP/skipped"
				skip=$((skip + 1))
			fi
			continue
		fi

		# Reference assembler with the original flags; only the output is redirected.
		q9_ref_run "$d" "$Q9_REF_ASM" "${rargs[*]+${rargs[*]}} $src -o=$(q9_winpath "$TMP")\\$tag.r" \
			> "$TMP/$tag.r68" 2>&1
		if [ ! -s "$TMP/$tag.r" ]; then
			echo "  - $base: the reference assembler fails itself ($d)" >> "$TMP/skipped"
			skip=$((skip + 1)); continue
		fi
		stamp="$(q9_rof_stamp "$TMP/$tag.r")"

		if ! (cd "$d" && "$QR68" ${qargs[@]+"${qargs[@]}"} "-fdate=$stamp" \
			"$usrc" "$TMP/$tag.q") > "$TMP/$tag.msg" 2>&1; then
			{ echo "  x $base ($d)"; sed 's/^/      /' "$TMP/$tag.msg" | head -2; } \
				>> "$TMP/different"
			bad=$((bad + 1)); continue
		fi
		if python3 "$TOOLS/rofcmp.py" "$base:$TMP/$tag.r:$TMP/$tag.q" | grep -q "equal ("; then
			ok=$((ok + 1))
			# One call is a source PLUS its flags; record the source files as well,
			# the paths are normalized at the end.
			printf '%s\n' "$d/$usrc" >> "$TMP/checked"
		else
			{ echo "  x $base ($d) DIFFERENT:"
			  python3 "$TOOLS/rofhunks.py" "$TMP/$tag.r" "$TMP/$tag.q" \
				"${HUNKS:-3}" | sed 's/^/      /'; } >> "$TMP/different"
			bad=$((bad + 1))
		fi
	done < "$TMP/cmds"
	printf '\r  %d directories, %d calls: %d equal, %d different, %d skipped, %d duplicate ' \
		"$ndirs" "$ncmd" "$ok" "$bad" "$skip" "$dup"
done
echo

if [ -s "$TMP/different" ]; then
	echo
	echo "=== Differences ==="
	cat "$TMP/different"
fi
echo
echo "  $ok equal, $bad different, $skip skipped, $dup duplicate (from $ndirs directories)"
nsrc=$(python3 - "$TMP/checked" <<'PYEOF'
import os, sys
print(len({os.path.realpath(l.strip()) for l in open(sys.argv[1]) if l.strip()}))
PYEOF
)
echo "  $nsrc distinct source files (one call = source plus flags)"
echo "  (\"duplicate\" = commands printed by the make tool from a sub-make;"
echo "   their directory is visited by itself and counted there.)"
[ -n "${KEEP:-}" ] && echo "  intermediate files: $TMP"
exit $([ "$bad" -eq 0 ] && echo 0 || echo 1)
