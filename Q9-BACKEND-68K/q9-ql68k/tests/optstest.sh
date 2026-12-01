#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        optstest.sh
#
# Description: Reference test of the linker options. Part 1: options that change the module --
#              ql68k must produce the reference bytes, and each case is also compared with the
#              reference run without the option; a case without any effect proves nothing and is
#              counted separately ("no effect"). Part 2: options that must NOT change the module.
#              Part 3: -r without a base and the response file -z=. The probes in tests/opt/ have
#              odd data sizes on purpose so that -b= shows; oc has no data at all. The module name
#              comes from -O=, so both sides write the same base name.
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

TMP="${KEEP:-$(mktemp -d /tmp/ql68-opt.XXXXXX)}"
mkdir -p "$TMP/l" "$TMP/q" "$TMP/base"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$TMP"' EXIT

# reference linker in the work directory
rl() { q9_ref_run "$TMP" "$Q9_REF_LINK" "$*" >/dev/null 2>&1; }

# --- assemble the probes once ---
for f in tests/opt/*.a; do
	b="$(basename "$f" .a)"
	cp "$f" "$TMP/"
	q9_ref_run "$TMP" "$Q9_REF_ASM" "$b.a -o=$b.r -q" >/dev/null 2>&1
	[ -s "$TMP/$b.r" ] || { echo "ERROR: the reference assembler fails on $b.a"; exit 2; }
done

# --- the cases: <inputs>|<options> ---
# Inputs are names from tests/opt/ without extension; oa holds the root psect and comes first.
CASES="
od|
od|-M=1
od|-M=1K
od|-M=100
od|-M=100K
od|-b=2
od|-b=4
od|-b=8
od|-b=16
od|-x=2
od|-x=4
od|-x=8
od|-x=16
od|-S
od|-R=5
od|-R=255
od|-S -R=17
od|-b=8 -x=16
od|-M=4K -b=4 -S
od|-e=7
od|-t=os9_68k
oa ob|
oa ob|-b=2
oa ob|-b=4
oa ob|-b=8
oa ob|-b=16
oa ob|-x=8
oa ob|-M=2K
oa ob|-S -R=3
oa ob oc|
oa ob oc|-b=4
oa ob oc|-b=16
oa ob oc|-x=16
oa ob oc|-b=8 -x=8
"

echo "=== ql68k reference test, options that change the module ==="
ok=0
bad=0
inert=0
lfail=0

while IFS='|' read -r rofs sw; do
	[ -n "$rofs" ] || continue

	lin=""
	qin=""
	for b in $rofs; do
		lin="$lin $b.r"
		qin="$qin $TMP/$b.r"
	done
	key="$(printf '%s' "$rofs" | tr -d ' ')"
	label="$(printf '%-12s %s' "$rofs" "${sw:-(none)}")"

	rl "$sw $lin -O=l\\omod"
	if [ ! -s "$TMP/l/omod" ]; then
		echo "  $label   the reference linker fails"
		lfail=$((lfail + 1))
		continue
	fi

	# Effect check: the run of the same inputs without options.
	if [ -z "$sw" ]; then
		cp "$TMP/l/omod" "$TMP/base/$key"
	fi

	if ! "$QL68" $sw $qin "-O=$TMP/q/omod" > "$TMP/msg" 2>&1; then
		echo "  $label   ql68k aborts:"
		sed 's/^/      /' "$TMP/msg" | head -3
		bad=$((bad + 1))
		continue
	fi

	if ! cmp -s "$TMP/l/omod" "$TMP/q/omod"; then
		echo "  $label   DIFFERENT"
		python3 tools/modcmp.py "$TMP/l/omod" "$TMP/q/omod" 2>/dev/null |
			sed 's/^/      /' | head -6
		bad=$((bad + 1))
		continue
	fi

	# Equal -- but does the option have an effect?
	if [ -n "$sw" ] && [ -s "$TMP/base/$key" ] &&
	   cmp -s "$TMP/l/omod" "$TMP/base/$key"; then
		echo "  $label   equal, but NO EFFECT (same as without the option)"
		inert=$((inert + 1))
		continue
	fi
	ok=$((ok + 1))
done <<< "$CASES"

echo
echo "  $ok equal, $bad different, $inert without effect, $lfail refused by the reference linker"

# --- part 2: options that must NOT change the module ---
# ql68k accepts and ignores them. Reversed expectation: the reference linker must produce the
# same bytes as without the option, and ql68k must manage the same run.
INERT="
-a
-c
-i
-g
-j
-v
-w
-m
-s
-q
-f=pr
-mte
-mtw
-mtq
-swam
-gwj
"

echo
echo "=== options that must not change the module ==="
iok=0
ieffect=0
ibad=0

rl "od.r -O=base\\omod"
if [ ! -s "$TMP/base/omod" ]; then
	echo "  ERROR: the base run itself fails"
	exit 2
fi

while IFS= read -r sw; do
	[ -n "$sw" ] || continue
	label="$(printf '%-8s' "$sw")"

	rl "$sw od.r -O=l\\omod"
	if [ ! -s "$TMP/l/omod" ]; then
		echo "  $label   the reference linker fails with it"
		ibad=$((ibad + 1))
		continue
	fi
	if ! cmp -s "$TMP/l/omod" "$TMP/base/omod"; then
		echo "  $label   HAS AN EFFECT -- the reference linker produces other bytes than without"
		ieffect=$((ieffect + 1))
		continue
	fi
	if ! "$QL68" $sw "$TMP/od.r" "-O=$TMP/q/omod" > "$TMP/msg" 2>&1; then
		echo "  $label   ql68k aborts:"
		sed 's/^/      /' "$TMP/msg" | head -2
		ibad=$((ibad + 1))
		continue
	fi
	if ! cmp -s "$TMP/l/omod" "$TMP/q/omod"; then
		echo "  $label   DIFFERENT from the reference"
		ibad=$((ibad + 1))
		continue
	fi
	iok=$((iok + 1))
done <<< "$INERT"

echo
echo "  $iok without effect as expected, $ieffect have an effect after all, $ibad errors"

# --- part 3: -r without a base and the response file -z= ---
echo
echo "=== -r without a base and -z= (response file) ==="
printf 'od.r\n'          > "$TMP/z1.txt"
printf 'od.r\n-M=8K\n'   > "$TMP/z2.txt"
printf -- '-M=8K\nod.r\n' > "$TMP/z3.txt"

zok=0
zbad=0
zcase() {
	label="$1"
	shift
	rm -f "$TMP/l/omod" "$TMP/q/omod"
	rl "$* -O=l\\omod"
	if [ ! -s "$TMP/l/omod" ]; then
		echo "  $(printf '%-22s' "$label") the reference linker fails"
		zbad=$((zbad + 1))
		return
	fi
	if ! (cd "$TMP" && "$QL68" $* "-O=$TMP/q/omod") > "$TMP/msg" 2>&1; then
		echo "  $(printf '%-22s' "$label") ql68k aborts:"
		sed 's/^/      /' "$TMP/msg" | head -2
		zbad=$((zbad + 1))
		return
	fi
	if cmp -s "$TMP/l/omod" "$TMP/q/omod"; then
		echo "  $(printf '%-22s' "$label") equal ($(wc -c < "$TMP/l/omod" | tr -d ' ') bytes)"
		zok=$((zok + 1))
	else
		echo "  $(printf '%-22s' "$label") DIFFERENT"
		zbad=$((zbad + 1))
	fi
}

# "-r" must be the same as "-r=0".
zcase "-r (default 0)"        -r od.r
zcase "-r=0"                  -r=0 od.r
zcase "-z= file only"         -z=z1.txt
zcase "-z= file + option"     -z=z2.txt
zcase "-z= option first"      -z=z3.txt

# Effect check: the option FROM the response file must arrive; otherwise the -z= cases would be
# green only because both linkers ignore the file.
rm -f "$TMP/q/za" "$TMP/q/zb"
(cd "$TMP" && "$QL68" -z=z1.txt "-O=$TMP/q/za") >/dev/null 2>&1
(cd "$TMP" && "$QL68" -z=z2.txt "-O=$TMP/q/zb") >/dev/null 2>&1
if cmp -s "$TMP/q/za" "$TMP/q/zb"; then
	echo "  -M=8K from the response file: NO EFFECT -- the file is not read"
	zbad=$((zbad + 1))
else
	echo "  -M=8K from the response file: has an effect (stack \$64 -> \$2064)"
	zok=$((zok + 1))
fi

echo
echo "  $zok equal, $zbad different"

exit $([ "$bad" -eq 0 ] && [ "$lfail" -eq 0 ] &&
       [ "$ieffect" -eq 0 ] && [ "$ibad" -eq 0 ] &&
       [ "$zbad" -eq 0 ] && echo 0 || echo 1)
