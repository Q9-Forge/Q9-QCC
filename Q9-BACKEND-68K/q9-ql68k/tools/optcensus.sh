#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        optcensus.sh
#
# Description: Count which linker options the makefiles of the reference installation use: the
#              same dry run as tests/sdkdiff.sh, without linking. Bundled options (-abc) are
#              counted letter by letter.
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
q9_need_ref Q9_REF_MAKE Q9_REF_SYS
REFSYS="$Q9_REF_SYS"
REF="$Q9_REF_ROOT"

TMP=$(mktemp -d /tmp/ql68-cens.XXXXXX)
trap 'rm -rf "$TMP"' EXIT
: > "$TMP/opts"
: > "$TMP/lines"

n=0
while IFS= read -r mf; do
	case "$mf" in *"("*) continue;; esac
	d="$(dirname "$mf")"
	n=$((n + 1))
	printf '\r  %d directories' "$n" >&2
	q9_ref_run "$d" MWMAKEOPTS=-u "$Q9_REF_MAKE" "-nn -u" \
		2>/dev/null | tr -d '\r' | grep -E "^[[:space:]]*$Q9_REF_LINK([[:space:]]|\$)" >> "$TMP/lines" || true
done < <(find "$REFSYS" -name makefile -not -path "*/(*" | sort)
echo >&2

# Reduce every option to its base form: -x=value -> "-x=", -abc -> -a -b -c
while IFS= read -r line; do
	# shellcheck disable=SC2086
	set -- $line
	shift
	for a in "$@"; do
		case "$a" in
		">"*) break;;
		-*=*) printf '%s=\n' "${a%%=*}" >> "$TMP/opts";;
		-mt*) echo "-mt<x>" >> "$TMP/opts";;
		-?)   echo "$a" >> "$TMP/opts";;
		-*)   # bundle: count every letter on its own
		      s="${a#-}"
		      i=0
		      while [ $i -lt ${#s} ]; do
			      printf -- '-%s (from bundle %s)\n' "${s:$i:1}" "$a" >> "$TMP/opts"
			      i=$((i + 1))
		      done;;
		esac
	done
done < "$TMP/lines"

echo "=== linker calls in the installation: $(wc -l < "$TMP/lines" | tr -d ' ') ==="
echo
echo "=== options used, by frequency ==="
sort "$TMP/opts" | uniq -c | sort -rn
