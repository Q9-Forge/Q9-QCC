#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        sdkdiff.sh
#
# Description: Reference test of ql68k over the whole reference installation, with the linker
#              calls its makefiles really use ("MWMAKEOPTS=-u <make> -nn -u" prints them). The
#              linker needs its inputs, so the assembler lines of the same dry run are replayed
#              first, then the linker lines; all outputs go to a temporary directory, nothing is
#              written into the installation. Usage: tests/sdkdiff.sh [dir ...]; KEEP=<dir>.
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
q9_need_ref Q9_REF_MAKE Q9_REF_SYS
REFSYS="$Q9_REF_SYS"
REF="$Q9_REF_ROOT"
[ -d "$REFSYS" ] || q9_skip "$REFSYS missing"

TMP="${KEEP:-$(mktemp -d /tmp/ql68-sdk.XXXXXX)}"
mkdir -p "$TMP"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

unwin() { printf '%s' "$1" | sed 's#\\#/#g'; }
TMPWIN="$(q9_winpath "$TMP")"

# A makefile path that would write into the tree is redirected into the temporary directory
# under its own name, so the linker line finds its inputs. Every directory gets its own
# sub-directory, otherwise all ports would map their "RELS\" onto the same target.
mapout() {                      # $1 = Windows path from the makefile
	printf '%s\\w\\%s\\%s' "$TMPWIN" "$ndirs" "$(printf '%s' "$1" | sed 's#^\.\.\\##g; s#^\.\\##')"
}
mapout_unix() {
	printf '%s/w/%s/%s' "$TMP" "$ndirs" "$(unwin "$(printf '%s' "$1" | sed 's#^\.\.\\##g; s#^\.\\##')")"
}

dirs=("$@")
if [ ${#dirs[@]} -eq 0 ]; then
	while IFS= read -r mf; do
		case "$mf" in *"("*) continue;; esac
		dirs+=("$(dirname "$mf")")
	done < <(find "$REFSYS" -name makefile -not -path "*/(*" | sort)
fi

echo "=== Reference installation test ql68k (${#dirs[@]} directories) ==="
ok=0; bad=0; skip=0; dup=0; ndirs=0; nl=0
: > "$TMP/different"
: > "$TMP/skipped"
: > "$TMP/duplicate"

for d in "${dirs[@]}"; do
	[ -f "$d/makefile" ] || continue
	ndirs=$((ndirs + 1))
	q9_ref_run "$d" MWMAKEOPTS=-u "$Q9_REF_MAKE" "-nn -u" \
		2>/dev/null | tr -d '\r' | grep -E "^[[:space:]]*($Q9_REF_ASM|$Q9_REF_LINK)([[:space:]]|\$)" > "$TMP/cmds" || true
	grep -qE "^[[:space:]]*$Q9_REF_LINK([[:space:]]|\$)" "$TMP/cmds" || continue

	while IFS= read -r line; do
		# shellcheck disable=SC2086
		set -- $line
		tool="$1"; shift

		if [ "$tool" = "$Q9_REF_ASM" ]; then
			# Produce the linker inputs, output redirected.
			args=(); out=""
			for a in "$@"; do
				case "$a" in
				-o=*|-O=*) out="${a#*=}";;
				*)         args+=("$a");;
				esac
			done
			[ -n "$out" ] || continue
			mkdir -p "$(dirname "$(mapout_unix "$out")")"
			q9_ref_run "$d" "$Q9_REF_ASM" "${args[*]+${args[*]}} -o=$(mapout "$out")" >/dev/null 2>&1
			continue
		fi

		nl=$((nl + 1))
		# Linker: inputs in RELS point to our copies.
		largs=(); qargs=(); out=""; bad_line=""
		for a in "$@"; do
			# From a shell redirection on, nothing belongs to the call.
			case "$a" in
			">"*) break;;
			esac
			case "$a" in
			-o=*|-O=*) out="${a#*=}";;
			-r=*)      bad_line="raw output (-r=)";;
			-g)        ;;   # symbol module -- does not change the module
			-*)        largs+=("$a"); qargs+=("$(unwin "$a")");;
			*)
				if [ -f "$(mapout_unix "$a")" ]; then
					largs+=("$(mapout "$a")")
					qargs+=("$(mapout_unix "$a")")
				else
					largs+=("$a")
					qargs+=("$(unwin "$a")")
				fi;;
			esac
		done
		if [ -n "$bad_line" ]; then
			echo "  - $bad_line: $line" >> "$TMP/skipped"
			skip=$((skip + 1)); continue
		fi
		[ -n "$out" ] || { skip=$((skip + 1)); continue; }
		# The module name comes from the output name: both sides write under the same name,
		# every directory has its own sub-directory.
		base="$(basename "$(unwin "$out")")"
		tag="$ndirs/$base"
		mkdir -p "$TMP/l/$ndirs" "$TMP/q/$ndirs"
		rm -f "$TMP/l/$tag" "$TMP/q/$tag"
		q9_ref_run "$d" "$Q9_REF_LINK" "${largs[*]+${largs[*]}} -O=$TMPWIN\\l\\$ndirs\\$base" \
			> "$TMP/l/$ndirs/$base.l68" 2>&1
		if [ ! -s "$TMP/l/$tag" ]; then
			# A missing input means the line comes from a sub-make, printed with its working
			# directory; that directory is visited by itself.
			missing=0
			for a in "${qargs[@]}"; do
				case "$a" in -*) continue;; esac
				case "$a" in *.r|*.l) [ -f "$a" ] || [ -f "$d/$a" ] || missing=1;; esac
			done
			if [ "$missing" = 1 ]; then
				echo "  = $base: from a sub-make, checked there ($d)" >> "$TMP/duplicate"
				dup=$((dup + 1))
			else
				echo "  - $base: the reference linker fails itself ($d)" >> "$TMP/skipped"
				skip=$((skip + 1))
			fi
			continue
		fi
		if ! (cd "$d" && "$QL68" ${qargs[@]+"${qargs[@]}"} \
			"-O=$TMP/q/$tag") > "$TMP/q/$ndirs/$base.msg" 2>&1; then
			{ echo "  x $base ($d)"; sed 's/^/      /' "$TMP/q/$ndirs/$base.msg" | head -2; } \
				>> "$TMP/different"
			bad=$((bad + 1)); continue
		fi
		if cmp -s "$TMP/l/$tag" "$TMP/q/$tag"; then
			ok=$((ok + 1))
		else
			{ echo "  x $base ($d) DIFFERENT:"
			  python3 "$TOOLS/modcmp.py" "$TMP/l/$tag" "$TMP/q/$tag" \
				| sed 's/^/      /' | head -6; } >> "$TMP/different"
			bad=$((bad + 1))
		fi
	done < "$TMP/cmds"
	printf '\r  %d directories, %d linker calls: %d equal, %d different, %d skipped, %d duplicate ' \
		"$ndirs" "$nl" "$ok" "$bad" "$skip" "$dup"
done
echo

if [ -s "$TMP/different" ]; then
	echo
	echo "=== Differences ==="
	cat "$TMP/different"
fi
echo
echo "  $ok equal, $bad different, $skip skipped, $dup duplicate (from $ndirs directories)"
echo "  (\"duplicate\" = lines from a sub-make whose directory is visited by itself;"
echo "   \"skipped\" is mostly -r= (raw output).)"
[ -n "${KEEP:-}" ] && echo "  intermediate files: $TMP"
exit $([ "$bad" -eq 0 ] && echo 0 || echo 1)
