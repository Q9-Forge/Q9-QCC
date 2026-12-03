#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        run_tests.sh
#
# Description: Bit-exact instruction encoding verification and ROF64 format tests for qrarm64.
#              Compares qrarm64's generated .text bytes instruction-for-instruction against
#              clang -arch arm64 -c (via llvm-objdump / otool), validates ROF64 headers, symbols,
#              and relocations, and tests the full qcir -> qirarm64 (-target=q9) -> qrarm64 chain.
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-03| 0.10| Initial qrarm64 verification suite                                       | agy
#---------+-----+--------------------------------------------------------------------------+------
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
QRARM64="$SCRIPT_DIR/../build/qrarm64"
QIRARM64="$ROOT_DIR/Q9-BACKEND-ARM64/q9-qirarm64/build/qirarm64"
QCIR="$ROOT_DIR/Q9-FRONTEND-C/q9-qcir/build/qcir"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/qrarm64_tests.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

PASS=0
FAIL=0

ok() {
	PASS=$((PASS + 1))
	printf "  [PASS] %s\n" "$1"
}

fail() {
	FAIL=$((FAIL + 1))
	printf "  [FAIL] %s: %s\n" "$1" "$2" >&2
}

echo "=== qrarm64 regression tests ==="

# 1. Bit-exact AArch64 encoding comparison against clang -arch arm64 -c
cat > "$TMP/insns.s" <<'EOF'
	.text
	.p2align 2
	.globl test_all
test_all:
	stp	x29,x30,[sp,#-16]!
	mov	x29,sp
	sub	sp,sp,#64
	mov	w0,#42
	mov	w1,#-1
	movz	w2,#0x1234
	movk	w2,#0x5678,lsl #16
	mov	x3,x29
	mvn	w4,w0
	add	w0,w0,w1
	sub	x5,x29,#16
	add	x9,x9,w1,sxtw #2
	add	sp,sp,x10
	sub	sp,sp,x10
	cmp	w0,#0
	cmp	x0,x1
	neg	w0,w0
	mul	w0,w0,w1
	sdiv	w2,w0,w1
	udiv	w2,w0,w1
	msub	w0,w2,w1,w0
	and	w0,w0,#255
	and	w0,w0,#65535
	and	w0,w0,w1
	orr	w0,w0,w1
	eor	w0,w0,w1
	lslv	w0,w0,w1
	asrv	w0,w0,w1
	lsrv	w0,w0,w1
	asr	x0,x0,#3
	ubfx	w0,w0,#4,#5
	sbfx	w0,w0,#4,#5
	bfi	w0,w1,#4,#5
	uxtb	w0,w0
	uxth	w0,w0
	sxtw	x0,w0
	rev16	w0,w0
	rev	w0,w0
	cset	w0,eq
	cset	w0,lt
	cset	w0,lo
	csel	x9,x9,x10,lt
	str	w0,[sp,#-16]!
	ldr	w0,[sp]
	add	sp,sp,#16
	stur	x0,[x29,#-32]
	ldur	x0,[x29,#-32]
	sturb	w0,[x29,#-1]
	ldurb	w0,[x29,#-1]
	sturh	w0,[x29,#-2]
	ldurh	w0,[x29,#-2]
	ldr	x9,[sp,x10]
	fmov	d0,x0
	fmov	d1,x1
	fadd	d0,d0,d1
	fsub	d0,d0,d1
	fmul	d0,d0,d1
	fdiv	d0,d0,d1
	fneg	d0,d0
	fcmp	d0,d1
	scvtf	d0,w0
	scvtf	d0,x0
	fcvtzs	w0,d0
	fcvtzs	x0,d0
	fmov	x0,d0
	cbz	w0,Ldone
	cbnz	w0,Ldone
	b.ge	Ldone
	b	Ldone
Ldone:
	bl	test_all
	blr	x9
	svc	#0
	nop
	mov	sp,x29
	ldp	x29,x30,[sp],#16
	ret
EOF

if "$QRARM64" "$TMP/insns.s" "$TMP/insns.r" -mcpu=cortex-a72 && \
   clang -arch arm64 -c -o "$TMP/insns_clang.o" "$TMP/insns.s" && \
   python3 - "$TMP/insns.r" "$TMP/insns_clang.o" <<'PY'
import re, struct, subprocess, sys

rof = open(sys.argv[1], "rb").read()
magic, ver, arch, cpu, tylan, attrev, edit, code_sz, data_sz, bss_sz, stack_sz, entry_off, sym_n, rel_n, str_sz = struct.unpack_from("<IHHHHHHIIIIIIIII", rof, 0)[:15]
assert magic == 0x36464F52, f"bad magic {magic:#x}"
assert ver == 1 and arch == 4 and cpu == 0
qr_words = list(struct.unpack_from(f"<{code_sz // 4}I", rof, 64))

# Extract reference 32-bit words from clang object via objdump
out = subprocess.check_output(["objdump", "-d", sys.argv[2]], text=True)
ref_words = []
for line in out.splitlines():
    m = re.match(r"^\s*[0-9a-fA-F]+:\s+([0-9a-fA-F]{8})\b", line)
    if m:
        ref_words.append(int(m.group(1), 16))

assert len(qr_words) == len(ref_words), f"word count mismatch: qr={len(qr_words)} clang={len(ref_words)}"
mismatches = []
for i, (q, r) in enumerate(zip(qr_words, ref_words)):
    if q != r:
        mismatches.append(f"insn[{i}] @0x{i*4:x}: qr={q:08x} vs clang={r:08x}")
if mismatches:
    print("\n".join(mismatches), file=sys.stderr)
    sys.exit(1)
print(f"verified {len(qr_words)} AArch64 instructions bit-exact against clang")
PY
then
	ok "01_bitexact_vs_clang"
else
	fail "01_bitexact_vs_clang" "instruction encoding mismatch vs clang"
fi

# 2. ROF64 relocations and symbols (.data .quad sym, external bl, adrp/:lo12:, x28 :lo12:)
cat > "$TMP/relocs.s" <<'EOF'
// MODHEADER name=demo type=PROGRAM attr=0xa0 edition=3 stack=8192
// ENTRY main
	.text
	.p2align 2
	.globl tc_main
tc_main:
	adrp	x0,ext_fn
	add	x0,x0,:lo12:ext_fn
	add	x1,x28,:lo12:ext_glob
	bl	ext_fn
	ret
	.data
	.p2align 3
	.globl tc_g_ptr
tc_g_ptr:
	.quad	tc_g_val
	.globl tc_g_val
tc_g_val:
	.long	1234
	.bss
	.p2align 2
	.globl tc_g_bss
tc_g_bss:
	.zero	32
EOF

if "$QRARM64" "$TMP/relocs.s" "$TMP/relocs.r" -mcpu=cortex-a72 && \
   python3 - "$TMP/relocs.r" <<'PY'
import struct, sys
rof = open(sys.argv[1], "rb").read()
magic, ver, arch, cpu, tylan, attrev, edit, code_sz, data_sz, bss_sz, stack_sz, entry_off, sym_n, rel_n, str_sz = struct.unpack_from("<IHHHHHHIIIIIIIII", rof, 0)[:15]
assert magic == 0x36464F52
assert edit == 3 and stack_sz == 8192 and entry_off == 0
assert code_sz == 20 and data_sz == 12 and bss_sz == 32
assert rel_n == 5, f"expected 5 relocs, got {rel_n}"
rel_off = 64 + code_sz + data_sz + sym_n * 20
rtypes = []
for i in range(rel_n):
    sec, rtype, _, off, sidx, addend = struct.unpack_from("<BBHIIq", rof, rel_off + i * 20)
    rtypes.append((sec, rtype, off))
# Expect: ADRP(3), ADD_LO12(4), X28_LO12(5), CALL26(1), ABS64(6 in data)
assert rtypes == [(1, 3, 0), (1, 4, 4), (1, 5, 8), (1, 1, 12), (2, 6, 0)], f"unexpected relocs: {rtypes}"
PY
then
	ok "02_rof64_relocs_and_meta"
else
	fail "02_rof64_relocs_and_meta" "ROF64 metadata/relocation check failed"
fi

# 3. Full pipeline test: C -> qcir -> qirarm64 (-target=q9 -mcpu=cortex-a72) -> qrarm64 -> ROF64
cat > "$TMP/prog.c" <<'EOF'
int g = 10;
int add_g(int x) { return x + g; }
int main(void) {
	int s = add_g(32);
	return s;
}
EOF
if "$QCIR" "$(cat "$TMP/prog.c")" > "$TMP/prog.ir" && \
   "$QIRARM64" "$TMP/prog.ir" "$TMP/prog.s" -target=q9 -mcpu=cortex-a72 && \
   "$QRARM64" "$TMP/prog.s" "$TMP/prog.r" -mcpu=cortex-a72 --stats 2>"$TMP/prog.stats"; then
	ok "03_pipeline_qcir_qirarm64_qrarm64"
else
	fail "03_pipeline_qcir_qirarm64_qrarm64" "full Q9 ARM64 pipeline failed"
fi

echo "=== Result: $PASS passed, $FAIL failed ==="
[ "$FAIL" -eq 0 ]
