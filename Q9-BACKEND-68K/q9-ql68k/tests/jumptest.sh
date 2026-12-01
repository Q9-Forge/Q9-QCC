#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        jumptest.sh
#
# Description: Reference test of the jump table (-a), where the reference linker computes it
#              exactly (plain ROF input; with libraries it overestimates and byte identity is
#              neither reachable nor wanted). tools/genjt.py builds the probes: the first psect
#              calls N targets in the second, 20000 filler words lie between them. Without -a the
#              link must fail.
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

TMP="${KEEP:-$(mktemp -d /tmp/ql68-jt.XXXXXX)}"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

echo "=== ql68k reference test, jump table (-a) ==="
ok=0
bad=0
for n in 1 2 3 5; do
	W="$TMP/n$n"
	python3 tools/genjt.py "$W" "$n" 20000 >/dev/null
	mkdir -p "$W/l" "$W/q"

	q9_ref_run "$W" "$Q9_REF_ASM" "ja.a -o=ja.r -q" >/dev/null 2>&1
	q9_ref_run "$W" "$Q9_REF_ASM" "jb.a -o=jb.r -q" >/dev/null 2>&1
	[ -s "$W/ja.r" ] && [ -s "$W/jb.r" ] ||
		{ echo "  N=$n: the reference assembler fails"; bad=$((bad + 1)); continue; }

	# The module name comes from -O=: both sides write the same base name.
	q9_ref_run "$W" "$Q9_REF_LINK" "-a ja.r jb.r -O=l\\jmod" >/dev/null 2>&1
	[ -s "$W/l/jmod" ] ||
		{ echo "  N=$n: the reference linker fails"; bad=$((bad + 1)); continue; }

	if ! "$QL68" -a "$W/ja.r" "$W/jb.r" "-O=$W/q/jmod" > "$W/msg" 2>&1; then
		echo "  N=$n: ql68k aborts:"
		sed 's/^/      /' "$W/msg" | head -2
		bad=$((bad + 1)); continue
	fi
	if cmp -s "$W/l/jmod" "$W/q/jmod"; then
		echo "  $(printf '%-16s' "N=$n ($n entries)") equal ($(wc -c < "$W/l/jmod" | tr -d ' ') bytes)"
		ok=$((ok + 1))
	else
		echo "  N=$n DIFFERENT"
		python3 tools/modcmp.py "$W/l/jmod" "$W/q/jmod" 2>/dev/null |
			sed 's/^/      /' | head -6
		bad=$((bad + 1))
	fi
done

# Without -a ql68k MUST abort -- a silently wrong displacement would be worse.
W="$TMP/n1"
if "$QL68" "$W/ja.r" "$W/jb.r" "-O=$W/q/without" >/dev/null 2>&1; then
	echo "  without -a: ql68k links WITHOUT complaint -- that would be wrong code"
	bad=$((bad + 1))
else
	echo "  without -a: aborts, like the reference linker"
	ok=$((ok + 1))
fi

echo
echo "  $ok equal, $bad different"
exit $([ "$bad" -eq 0 ] && echo 0 || echo 1)
