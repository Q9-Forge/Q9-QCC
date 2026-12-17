#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         test_cpu.sh
#
# Description:  Option -cpu of qir68k: a system module of three parts, where the second part puts
#               about 48 KB of data between the calls and their targets in the third part. With
#               -cpu=68000 the link must fail (word distance too far, no data area for -a); with
#               -cpu=68030 the calls become bsr.l and the addresses (name,pc), assembled with
#               qr68k -m3, and the link must succeed. Without -cpu the output must be the same as
#               with -cpu=68000. Needs the frontend (QCC_P, default Q9-FRONTEND-C/q9-qcir/build/
#               qcir) and the builds of qr68k and ql68k; without them the test reports SKIP (77).
#               Overrides: QCC_P, QR68K, QL68K.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-17| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
set -u
here=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
repo=$(CDPATH= cd -- "$here/../.." && pwd)
QCC_P=${QCC_P:-$repo/Q9-FRONTEND-C/q9-qcir/build/qcir}
QR68K=${QR68K:-$here/../q9-qr68k/build/qr68k}
QL68K=${QL68K:-$here/../q9-ql68k/build/ql68k}
QIR=$here/build/qir68k
SKIP=77
for need in "$QCC_P" "$QR68K" "$QL68K" "$QIR"; do
	if [ ! -x "$need" ]; then echo "SKIP  cpu: $need missing"; exit $SKIP; fi
done
tmp=$(mktemp -d "${TMPDIR:-/tmp}/qir68k-cpu.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
fail() { echo "FAIL  cpu: $*"; exit 1; }

# root: a system module entry that calls into the C parts, and the console output the runtime
# anchor of qir68k references (never called here)
cat > "$tmp/root.a" <<'ASM'
        psect   cputest,$0c01,$8000,1,0,entry
entry:  bsr.w   near_main
        rts
_os_write:
        moveq   #-1,d0
        rts
        ends
ASM
cat > "$tmp/near.c" <<'C'
extern int far_fn(int x);
extern int far_val;
typedef int (*fp_t)(int);
static const int pad[12000] = { 1, 2, 3, 4 };
fp_t pick(void) { return far_fn; }
int near_main(void) { fp_t p = pick(); return far_fn(far_val) + p(pad[3]); }
C
cat > "$tmp/far.c" <<'C'
int far_val = 5;
int far_fn(int x) { return x * 3 + far_val; }
C
for f in near far; do
	"$QCC_P" "@$tmp/$f.c" > "$tmp/$f.ir" || fail "qcir $f"
	grep -q '^FAIL' "$tmp/$f.ir" && fail "qcir $f"
done

# build <cpu option or empty> <assembler option or empty> <tag>: 0 = linked. Each variant gets its
# own directory: the psect name follows the output file name.
build() {
	d="$tmp/$3"
	mkdir -p "$d"
	rt=-runtime
	for f in near far; do
		"$QIR" "$tmp/$f.ir" "$d/$f.s68" -native -part $rt $1 > /dev/null 2>&1 || fail "qir68k $f $1"
		"$QR68K" $2 "$d/$f.s68" "$d/$f.r" > /dev/null || fail "qr68k $f $2"
		rt=
	done
	"$QR68K" -m3 "$tmp/root.a" "$d/root.r" > /dev/null || fail "qr68k root"
	"$QL68K" "$d/root.r" "$d/near.r" "$d/far.r" -O="$d/mod" > "$d/link.log" 2>&1
}

build "" "" none && fail "link without -cpu succeeded although the distance is too far"
grep -q "too far" "$tmp/none/link.log" || fail "link without -cpu: unexpected message $(cat "$tmp/none/link.log")"
build -cpu=68000 "" c000 && fail "link with -cpu=68000 succeeded"
for f in near far; do
	cmp -s "$tmp/none/$f.s68" "$tmp/c000/$f.s68" || fail "-cpu=68000 changes the output of $f"
done
build -cpu=68030 -m3 c030 || fail "link with -cpu=68030: $(cat "$tmp/c030/link.log")"
grep -q 'bsr\.l	far_fn' "$tmp/c030/near.s68" || fail "no bsr.l to far_fn"
grep -q '(far_fn,pc)' "$tmp/c030/near.s68" || fail "no (far_fn,pc) for the function address"
grep -q '(tc_g_far_val,pc)' "$tmp/c030/near.s68" || fail "no (tc_g_far_val,pc) for the global"
grep -q 'bsr\.l	pick' "$tmp/c030/near.s68" && fail "call inside the file became bsr.l"
python3 - "$tmp/c030/mod" <<'PY' || fail "module check"
import sys
d = open(sys.argv[1], 'rb').read()
assert d[:2] == b'\x4a\xfc', 'no module'
assert d.count(b'\x61\xff') >= 1, 'no bsr.l in the module'
PY
echo "ok    cpu: -cpu=68030 links across 48 KB, -cpu=68000 and default unchanged"
