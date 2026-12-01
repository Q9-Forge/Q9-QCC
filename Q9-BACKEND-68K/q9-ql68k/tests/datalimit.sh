#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        datalimit.sh
#
# Description: The 64 KB limit of non-remote data, checked against the reference linker. A
#              non-remote vsect is addressed through d16(a6); with the $8000 bias a 16-bit
#              displacement covers offsets 0..65535, beyond that the code cannot reach its data
#              and the link must fail. Checked at the limit: 65536 must link byte-identically,
#              65540 (the next multiple of 4) must fail on both sides; reserved and initialized
#              data count together.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-07| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$PWD"
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QR68="${QR68:-$REPO/../q9-qr68k/build/qr68k}"
QL68="${QL68:-$REPO/build/ql68k}"

die() { echo "ERROR: $*" >&2; exit 2; }
[ -x "$QR68" ] || die "qr68k missing: $QR68"
[ -x "$QL68" ] || die "ql68k missing: $QL68"
q9_need_ref

WORK="$(mktemp -d /tmp/ql68-datalimit.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/l" "$WORK/q"

same=0; diff=0

# source <reserved bytes> <initialized bytes>
source_() {
	{
		printf '         psect   dlim,(1<<8)!1,($80<<8)!1,1,256,start\n'
		printf 'start:\n'
		printf '         moveq   #0,d0\n'
		printf '         rts\n'
		if [ "$2" -gt 0 ]; then
			printf '         vsect\n         dc.b    '
			i=0
			while [ "$i" -lt "$2" ]; do
				[ "$i" -gt 0 ] && printf ','
				printf '1'
				i=$((i + 1))
			done
			printf '\n         ends\n'
		fi
		if [ "$1" -gt 0 ]; then
			printf '         vsect\nublock:  ds.b    %d\n         ends\n' "$1"
		fi
		printf '         ends\n'
	} > "$WORK/p.a"
}

# case <reserved> <initialized> <module|abort>
case_() {
	source_ "$1" "$2"
	"$QR68" "$WORK/p.a" "-o=$WORK/p.r" >/dev/null 2>&1 || die "qr68k (${1}/${2})"
	rm -f "$WORK/l/out" "$WORK/q/out"
	# Same base name in different directories: the module name comes from the output name.
	q9_ref_run "$WORK" "$Q9_REF_LINK" "$(q9_winpath "$WORK/p.r") -O=$(q9_winpath "$WORK/l/out")" \
		> "$WORK/l68.log" 2>&1
	"$QL68" "$WORK/p.r" "-O=$WORK/q/out" > "$WORK/ql68.log" 2>&1
	lhas=no; [ -f "$WORK/l/out" ] && lhas=yes
	qhas=no; [ -f "$WORK/q/out" ] && qhas=yes

	if [ "$3" = abort ]; then
		if [ "$lhas" = no ] && [ "$qhas" = no ]; then
			printf '  %6d + %-4d  both abort\n' "$1" "$2"
			printf '                  ref:   %s\n' "$(sed -n 's/.*fatal - //p' "$WORK/l68.log" | head -1)"
			printf '                  ql68k: %s\n' "$(sed -n 's/^ql68: //p' "$WORK/ql68.log" | head -1)"
			same=$((same + 1))
		else
			printf '  %6d + %-4d  DIFFERENT: reference file=%s, ql68k file=%s\n' "$1" "$2" "$lhas" "$qhas"
			[ "$qhas" = yes ] && printf '                  ql68k linked where the reference aborts\n'
			diff=$((diff + 1))
		fi
		return
	fi

	if [ "$lhas" = no ] || [ "$qhas" = no ]; then
		printf '  %6d + %-4d  DIFFERENT: reference file=%s, ql68k file=%s\n' "$1" "$2" "$lhas" "$qhas"
		sed 's/^/                  /' "$WORK/l68.log" "$WORK/ql68.log" | head -4
		diff=$((diff + 1))
		return
	fi
	if cmp -s "$WORK/l/out" "$WORK/q/out"; then
		printf '  %6d + %-4d  module byte-identical (%s bytes)\n' "$1" "$2" \
			"$(wc -c < "$WORK/q/out" | tr -d ' ')"
		same=$((same + 1))
	else
		printf '  %6d + %-4d  DIFFERENT module bytes\n' "$1" "$2"
		cmp "$WORK/l/out" "$WORK/q/out" | head -1 | sed 's/^/                  /'
		diff=$((diff + 1))
	fi
}

echo "=== at the limit (reserved data only) ==="
case_ 65536 0 module
case_ 65540 0 abort
echo
echo "=== the sum rule: reserved AND initialized data count together ==="
case_ 65000 400 module
case_ 65400 400 abort
echo
echo "=== far beyond ==="
case_ 200000 0 abort

echo
echo "  $same equal, $diff different"
[ "$diff" -eq 0 ]
