#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        qr68_68k.sh
#
# Description: Does the library carry a REAL tool? hello.c proves little: a few output lines and
#              a small file. The robust test is the assembler qr68k itself: it is built with the
#              own tool chain as a target module, linked only against qclib, assembles
#              q9-qr68k/tests/insn.a on the 68030 of the Q9-Flux emulator, and the object file
#              it writes there must be BYTE-IDENTICAL to the one the host build writes from the
#              same source. Everything except the library is the same on both sides, so a
#              difference can only come from the library.
#              Exit code: 0 identical, 1 difference or run error, 2 setup error, 77 skipped.
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-05| 0.10| Initial version                                                          | afoe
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
QR68="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
SRC="$REPO/Q9-BACKEND-68K/q9-qr68k/tests/insn.a"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
[ -x "$QR68" ] || { echo "ERROR: $QR68 missing -- run 'make' in q9-qr68k first"; exit 2; }
[ -f "$SRC" ] || { echo "ERROR: $SRC missing"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-qr68.XXXXXX)"
mkdir -p "$WORK/host" "$WORK/target"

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

echo "== 1/5 build qr68k as a target module (own tool chain, qclib only) =="
# The module is large: --largedata for the global state, 512K stack. The module name comes
# from -o; the session below calls /dd/CMDS/q9_qr68.
(cd "$REPO/Q9-QCC" && "$QCC" --largedata --stack 512K --tmpdir "$WORK/tmp" \
	-o "$WORK/q9_qr68" "$REPO/Q9-BACKEND-68K/q9-qr68k/src/qr68.c") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_qr68" | tr -d ' ') bytes)"
# The target build of qr68k has large tables (see the _Q9OS branch in qr68.c); the data size
# must fit into the free RAM of the target, else the shell cannot start the module.
"$Q9_TOOLSHED" ident "$WORK/q9_qr68" 2>/dev/null | grep -E 'Data size' | tr -s ' ' | sed 's/^/  /'

echo "== 2/5 put module and source into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_qr68" /CMDS/q9_qr68 || die "ToolShed copy failed"
# The source with "copy -l" (line ends of the target).
"$Q9_TOOLSHED" copy -l -r "$SRC" "$WORK/img.hda,/insn.a" >/dev/null 2>&1 || die "copy insn.a failed"
echo "  ok"

echo "== 3/5 host run for comparison =="
"$QR68" "$SRC" "$WORK/host/insn.r" > "$WORK/host.log" 2>&1 || die "host run failed"
echo "  $(wc -c < "$WORK/host/insn.r" | tr -d ' ') bytes"

echo "== 4/5 run it in the emulator =="
# After the "written" line wait for the prompt as well: only then is the file closed.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_qr68 -v /dd/insn.a /dd/insn.r\r"
expect {
	-re {written: ([0-9]+) bytes code} { send_log "\nTEST-OK: $expect_out(1,string) bytes of code\n" }
	-re {cannot execute binary file}   { send_log "\nTEST: MODULE NOT STARTED (data size beyond the free RAM?)\n" }
	-re {qr68k?: [^ \r\n]+:[0-9]+:}    { send_log "\nTEST: QR68K REPORTS AN ERROR\n" }
	-re {Error #([0-9]+)}              { send_log "\nTEST: SYSTEM ERROR $expect_out(1,string)\n" }
	-re {Stack Overflow}               { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}                         { send_log "\nTEST: PMMU\n" }
	eof                                { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout                            { send_log "\nTEST: TIMEOUT while loading/running\n"; exit 1 }
}
expect -re $prompt
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 900
[ -f "$WORK/run.log" ] || die "no emulator log"
if grep -q "TEST: " "$WORK/run.log"; then
	echo "  aborted in the emulator:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	echo "  (log: $WORK/run.log)"
	exit 1
fi
grep "TEST-OK: " "$WORK/run.log" | tr -d '\r' | sed 's/^TEST-OK: /  qr68k ran on the 68030, /'

echo "== 5/5 compare the result =="
"$Q9_TOOLSHED" copy -r "$WORK/img.hda,/insn.r" "$WORK/target/insn.r" >/dev/null 2>&1 ||
	die "cannot read insn.r back from the image"
h=$(wc -c < "$WORK/host/insn.r" | tr -d ' ')
t=$(wc -c < "$WORK/target/insn.r" | tr -d ' ')
if cmp -s "$WORK/host/insn.r" "$WORK/target/insn.r"; then
	echo "  BYTE-IDENTICAL ($t bytes)"
	echo
	echo "qr68k runs against qclib on the 68030 and delivers the same as on the host --"
	echo "the library carries a real tool."
	rm -rf "$WORK"
	exit 0
fi
echo "  DIFFERENCE (host $h, target $t bytes)"
cmp -l "$WORK/host/insn.r" "$WORK/target/insn.r" | head -10 | sed 's/^/    /'
echo "  (work directory: $WORK)"
exit 1
