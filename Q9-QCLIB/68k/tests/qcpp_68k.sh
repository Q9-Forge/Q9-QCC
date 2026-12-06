#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        qcpp_68k.sh
#
# Description: The second real tool against qclib: the preprocessor qcpp. qr68k is the case of a
#              tool that only prints; qcpp passes its whole output through fwrite. qcpp is built
#              with the own tool chain as a target module (qclib only), preprocesses
#              q9-qcpp/tests/qcpptest.c on the 68030 of the Q9-Flux emulator, and the result
#              must be BYTE-IDENTICAL to the host run on the same source.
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
QCPP="$REPO/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
SRC="$REPO/Q9-FRONTEND-C/q9-qcpp/tests/qcpptest.c"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
[ -x "$QCPP" ] || { echo "ERROR: $QCPP missing -- run 'make' in q9-qcpp first"; exit 2; }
[ -f "$SRC" ] || { echo "ERROR: $SRC missing"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-qcpp.XXXXXX)"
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

echo "== 1/5 build qcpp as a target module (own tool chain, qclib only) =="
# The module name comes from -o; the session below calls /dd/CMDS/q9_qcpp.
(cd "$REPO/Q9-QCC" && "$QCC" --largedata --stack 512K --tmpdir "$WORK/tmp" \
	-o "$WORK/q9_qcpp" "$REPO/Q9-FRONTEND-C/q9-qcpp/src/qcpp.c") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_qcpp" | tr -d ' ') bytes)"

echo "== 2/5 put module and source into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_qcpp" /CMDS/q9_qcpp || die "ToolShed copy failed"
# The source with "copy -l" (line ends of the target), the module raw.
"$Q9_TOOLSHED" copy -l -r "$SRC" "$WORK/img.hda,/qcpptest.c" >/dev/null 2>&1 ||
	die "copy qcpptest.c failed"
echo "  ok"

echo "== 3/5 host run for comparison =="
"$QCPP" "$SRC" "$WORK/host/qcpptest.i" > "$WORK/host.log" 2>&1 || die "host run failed"
echo "  $(wc -c < "$WORK/host/qcpptest.i" | tr -d ' ') bytes"

echo "== 4/5 run it in the emulator =="
# Do not wait for the prompt right after sending: it is still in the buffer from the login
# and would match at once. The end marker is the prompt after the echo command.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_qcpp /dd/qcpptest.c /dd/qcpptest.i; echo qcpp-end\r"
expect {
	-re {\nqcpp-end}    { }
	-re {qcpp: [^\r\n]*} { send_log "\nTEST: QCPP REPORTS AN ERROR\n" }
	-re {Error #([0-9]+)} { send_log "\nTEST: SYSTEM ERROR $expect_out(1,string)\n" }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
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
echo "  ok"

echo "== 5/5 compare the result =="
"$Q9_TOOLSHED" copy -l "$WORK/img.hda,/qcpptest.i" "$WORK/target/qcpptest.i" >/dev/null 2>&1 ||
	die "cannot read qcpptest.i back from the image"
h=$(wc -c < "$WORK/host/qcpptest.i" | tr -d ' ')
t=$(wc -c < "$WORK/target/qcpptest.i" | tr -d ' ')
if cmp -s "$WORK/host/qcpptest.i" "$WORK/target/qcpptest.i"; then
	echo "  BYTE-IDENTICAL ($t bytes)"
	echo
	echo "qcpp runs against qclib on the 68030 and delivers the same as on the host."
	rm -rf "$WORK"
	exit 0
fi
echo "  DIFFERENCE (host $h, target $t bytes)"
diff "$WORK/host/qcpptest.i" "$WORK/target/qcpptest.i" | head -10 | sed 's/^/    /'
echo "  (work directory: $WORK)"
exit 1
