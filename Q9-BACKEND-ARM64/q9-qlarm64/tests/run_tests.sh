#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        run_tests.sh
#
# Description: End-to-end linker verification suite for qlarm64:
#              - Links multi-file C modules + concatenated ROF64 library (-l) through the full
#                Q9 ARM64 pipeline: qcir -> qirarm64 (-target=q9 -mcpu=cortex-a72) -> qrarm64 -> qlarm64.
#              - Validates the generated 88-byte Q9-OS ARM64 module binary against the exact
#                Q9-OS/kernel/kernel_arm64 container spec (sync 0xff79, rev 2, XOR parity 0xffff,
#                CRC-24 residue 0x800fe3, 16-byte alignment, Q9A64ABI 0xa647 prefix, m_idata,
#                m_idref 64-bit fixup tables, branch relocation patching).
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-03| 0.10| Initial qlarm64 verification suite                                       | agy
#---------+-----+--------------------------------------------------------------------------+------
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
QLARM64="$SCRIPT_DIR/../build/qlarm64"
QRARM64="$ROOT_DIR/Q9-BACKEND-ARM64/q9-qrarm64/build/qrarm64"
QIRARM64="$ROOT_DIR/Q9-BACKEND-ARM64/q9-qirarm64/build/qirarm64"
QCIR="$ROOT_DIR/Q9-FRONTEND-C/q9-qcir/build/qcir"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/qlarm64_tests.XXXXXX")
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

echo "=== qlarm64 regression tests ==="

# 1. Full Q9 ARM64 multi-file + library link test (C -> qcir -> qirarm64 -> qrarm64 -> qlarm64)
cat > "$TMP/main.c" <<'EOF'
int helper_add(int a, int b);
const char *names[2] = { "alpha", "beta" };
int g_val = 41;
int main(void) {
	return helper_add(g_val, 1);
}
EOF

cat > "$TMP/helper.c" <<'EOF'
int helper_add(int a, int b) {
	return a + b;
}
EOF

cat > "$TMP/unused_lib.c" <<'EOF'
int never_called(int x) {
	return x * 99;
}
EOF

"$QCIR" "$(cat "$TMP/main.c")" > "$TMP/main.ir"
"$QCIR" "$(cat "$TMP/helper.c")" > "$TMP/helper.ir"
"$QCIR" "$(cat "$TMP/unused_lib.c")" > "$TMP/unused.ir"

"$QIRARM64" "$TMP/main.ir" "$TMP/main.s" -target=q9 -mcpu=cortex-a72
"$QIRARM64" "$TMP/helper.ir" "$TMP/helper.s" -target=q9 -mcpu=cortex-a72 -part
"$QIRARM64" "$TMP/unused.ir" "$TMP/unused.s" -target=q9 -mcpu=cortex-a72 -part

"$QRARM64" "$TMP/main.s" "$TMP/main.r" -mcpu=cortex-a72
"$QRARM64" "$TMP/helper.s" "$TMP/helper.r" -mcpu=cortex-a72
"$QRARM64" "$TMP/unused.s" "$TMP/unused.r" -mcpu=cortex-a72

# Build a concatenated ROF64 library containing both helper.r and unused.r
cat "$TMP/helper.r" "$TMP/unused.r" > "$TMP/libtest.l"

if "$QLARM64" -o "$TMP/demo.mod" -n demo -s 8192 -l "$TMP/libtest.l" --stats "$TMP/main.r" 2>"$TMP/link.stats" && \
   python3 - "$TMP/demo.mod" <<'PY'
import struct, sys

def crc24(data, acc=0xffffff):
    for b in data:
        acc ^= b << 16
        for _ in range(8):
            acc = ((acc << 1) ^ (0x800063 if acc & 0x800000 else 0)) & 0xffffff
    return acc

mod = open(sys.argv[1], "rb").read()
assert len(mod) >= 92 and len(mod) % 16 == 0, f"bad module alignment/size: {len(mod)}"

# 88-byte Portable OS-9 Header checks
sync, sysrev, msize, owner, mname = struct.unpack_from("<HHIII", mod, 0)
access, tylan, attrev, edit = struct.unpack_from("<HHHH", mod, 16)
mexec, mexcpt, mdata, mstack, midata, midref = struct.unpack_from("<IIIIII", mod, 0x24)

assert sync == 0xff79, f"bad sync {sync:#x}"
assert sysrev == 2, f"bad sysrev {sysrev}"
assert msize == len(mod), f"m_size {msize} != file len {len(mod)}"
assert tylan == 0x0101, f"bad tylan {tylan:#x}"
assert mexec == 0x58, f"bad m_exec {mexec:#x}"
assert mstack == 8192, f"bad m_stack {mstack}"

# Header XOR parity over all 44 halfwords must be 0xffff
xor = 0
for w, in struct.iter_unpack("<H", mod[:88]):
    xor ^= w
assert xor == 0xffff, f"bad header parity XOR: {xor:#x}"

# CRC-24 residue over complete module must be 0x800fe3
assert mod[-4] == 0, "trailer lead byte must be 0"
assert crc24(mod) == 0x800fe3, f"bad CRC-24 residue: {crc24(mod):#x}"

# Q9A64ABI execution prefix at 0x58
br, zero_w = struct.unpack_from("<II", mod, 0x58)
marker = mod[0x60:0x68]
abi_tag, = struct.unpack_from("<Q", mod, 0x68)
assert (br & 0xfc000000) == 0x14000000, f"expected B instruction at 0x58, got {br:#x}"
assert zero_w == 0, "expected zero word at 0x5c"
assert marker == b"Q9A64ABI", f"bad ABI marker {marker!r}"
assert abi_tag == 0xa647, f"bad ABI tag {abi_tag:#x}"

# Module name
name_end = mod.index(b"\0", mname)
assert mod[mname:name_end] == b"demo", f"bad module name {mod[mname:name_end]!r}"

# m_idata header + m_idref (must contain 2 data_refs for names[0] and names[1])
id_off, id_len = struct.unpack_from("<II", mod, midata)
assert id_off == 0 and id_len > 0
# First list (code_refs) should terminate immediately with 0x00000000
c_term, = struct.unpack_from("<I", mod, midref)
assert c_term == 0, f"expected 0 code_refs, got {c_term:#x}"
# Second list (data_refs) should have high=0, count=2
d_hi, d_cnt = struct.unpack_from("<HH", mod, midref + 4)
assert d_hi == 0 and d_cnt == 2, f"expected 2 data_refs, got hi={d_hi} cnt={d_cnt}"
print(f"verified Q9-OS ARM64 module ({len(mod)} bytes, sync=0xff79, parity=0xffff, crc=0x800fe3, 2 idrefs)")
PY
then
	ok "01_multifile_lib_and_q9_module_format"
else
	cat "$TMP/link.stats" >&2
	fail "01_multifile_lib_and_q9_module_format" "Q9 ARM64 module validation failed"
fi

# 2. Verify Q9-OS kernel_arm64/module_format.py directly if sibling repo is present
Q9OS_MODFMT="$ROOT_DIR/../Q9-OS/kernel/kernel_arm64/module_format.py"
if [ -f "$Q9OS_MODFMT" ]; then
	if python3 - "$Q9OS_MODFMT" "$TMP/demo.mod" <<'PY'
import importlib.util, sys
spec = importlib.util.spec_from_file_location("module_format", sys.argv[1])
mf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mf)
raw = open(sys.argv[2], "rb").read()
assert mf.crc24(raw) == mf.CRC_RESIDUE
assert raw == bytes(mf.seal(raw)), "seal() changed bytes -- module was not canonically sealed!"
print("verified byte-identical against Q9-OS/kernel/kernel_arm64/module_format.py")
PY
	then
		ok "02_canonical_match_q9os_module_format_py"
	else
		fail "02_canonical_match_q9os_module_format_py" "mismatch vs Q9-OS module_format.py"
	fi
fi

echo "=== Result: $PASS passed, $FAIL failed ==="
[ "$FAIL" -eq 0 ]
