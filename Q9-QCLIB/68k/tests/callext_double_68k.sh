#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        callext_double_68k.sh
#
# Description: CALLEXT/CALLEXTP with double arguments on a real 68030: checks the placement of
#              the reference calling convention (byte offset model with sticky spill, measured
#              against the reference compiler) against five mock stubs that read the raw bit
#              patterns in d0/d1/stack. The probe tests/target/callext_double_68k.c is compiled
#              with the own tool chain (qcc -c --largedata), the mocks
#              tests/target/callext_double_mocks.a are assembled with qr68k, both are linked
#              with ql68k against q9_start.r and qclib.l and run in the Q9-Flux emulator on a
#              copy of the system image. Modeled on double68k.sh.
#              Exit code: 0 all 5 cases right, 1 cases wrong or missing, 2 setup error,
#              77 skipped.
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-17| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
# 26-12-06| 0.21| QCC_LIBDIR = repository build (qcc linked the staged SDK library)        | ada
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
LIB="$PWD"
REPO="$(cd ../.. && pwd)"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
QCC="$REPO/Q9-QCC/build/qcc"
# qcc links the repository build of qclib, also when Q9SDK selects an installed SDK
export QCC_LIBDIR="$PWD/build"
QR68K="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL68K="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
[ -x "$QR68K" ] || { echo "ERROR: $QR68K missing -- run 'make' in q9-qr68k first"; exit 2; }
[ -x "$QL68K" ] || { echo "ERROR: $QL68K missing -- run 'make' in q9-ql68k first"; exit 2; }
[ -f "$LIB/build/qclib.l" ] && [ -f "$LIB/build/q9_start.r" ] ||
	{ echo "ERROR: build/qclib.l or build/q9_start.r missing -- run 'make' in q9-qclib first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-callext-double-68k.XXXXXX)"

#-------------------------------------------------------------------------------------------------
# Function:    die
# Description: Report a setup error and leave with exit code 2 (the work directory is kept).
# Parameter:   text                                  message
# Return:      does not return
#-------------------------------------------------------------------------------------------------
die() {
	echo "ERROR: $* (work directory: $WORK)" >&2
	exit 2
}

# qcc gets a private intermediate directory: its default build/qcc-tmp is shared, and parallel
# test runs would overwrite each other's files there.
echo "== 1/4 compile, assemble, link (own tool chain + mock stubs) =="
(cd "$REPO/Q9-QCC" && "$QCC" --tmpdir "$WORK/qcc" -c --largedata -o "$WORK/t.r" "$LIB/tests/target/callext_double_68k.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -10 | sed 's/^/    /'; die "qcc -c failed"; }
"$QR68K" "$LIB/tests/target/callext_double_mocks.a" -o="$WORK/mocks.r" > "$WORK/qr68k.log" 2>&1 ||
	{ head -10 "$WORK/qr68k.log" | sed 's/^/    /'; die "qr68k (mocks) failed"; }
cp "$LIB/build/q9_start.r" "$LIB/build/qclib.l" "$WORK/"
"$QL68K" -a "$WORK/q9_start.r" "$WORK/t.r" "$WORK/mocks.r" \
	-l="$WORK/qclib.l" -M=8K "-O=$WORK/q9_callext_dbl" > "$WORK/link.log" 2>&1
[ -f "$WORK/q9_callext_dbl" ] || { head -10 "$WORK/link.log" | sed 's/^/    /'; die "ql68k failed"; }
echo "  ok ($(wc -c < "$WORK/q9_callext_dbl" | tr -d ' ') bytes)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_callext_dbl" /CMDS/q9_callext_dbl || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker ("... wrong"), not for the prompt.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_callext_dbl\r"
expect {
	-re {wrong[\r\n]}    { }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 300
[ -f "$WORK/run.log" ] || die "no emulator log"
echo "  ok"

echo "== 4/4 check the output =="
tr -d '\r' < "$WORK/run.log" > "$WORK/out.txt"
grep -E '^(ok|WRONG) ' "$WORK/out.txt" | sed 's/^/  /'
if grep -qxF "callext_dbl_abi done: 0 of 5 wrong" "$WORK/out.txt" && ! grep -q "TEST: " "$WORK/out.txt"; then
	echo
	echo "CALLEXT double ABI correct -- all 5 cases right"
	rm -rf "$WORK"
	exit 0
fi
grep "TEST: " "$WORK/out.txt" | sed 's/^/  aborted in the emulator: /'
echo
echo "  FAILED -- excerpt:"
tail -20 "$WORK/out.txt" | sed 's/^/    /'
echo "  (log: $WORK/run.log)"
exit 1
