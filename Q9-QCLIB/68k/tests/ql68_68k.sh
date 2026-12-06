#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        ql68_68k.sh
#
# Description: The linker ql68k on the 68030. ql68k is built with the own tool chain as a target
#              module (qclib only) and LINKS on the target in the Q9-Flux emulator: it gets the
#              same inputs as on the host (start-up code, the object of tests/target/hello.c,
#              qclib.l) and must deliver a BYTE-IDENTICAL module. The target build has small
#              buffers (QL_IN/QL_OUT, see the _Q9OS branch in ql68.c); the inputs together are
#              far below that.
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
QL68="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
[ -x "$QL68" ] || { echo "ERROR: $QL68 missing -- run 'make' in q9-ql68k first"; exit 2; }
[ -f "$LIB/build/q9_start.r" ] && [ -f "$LIB/build/qclib.l" ] ||
	{ echo "ERROR: build/q9_start.r or build/qclib.l missing -- run 'make' first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-ql68.XXXXXX)"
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

echo "== 1/5 build ql68k as a target module and the link inputs =="
(cd "$REPO/Q9-QCC" && "$QCC" --largedata --stack 512K --tmpdir "$WORK/tmp" \
	-o "$WORK/q9_ql68" "$REPO/Q9-BACKEND-68K/q9-ql68k/src/ql68.c") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o (ql68k) failed"; }
(cd "$REPO/Q9-QCC" && "$QCC" -c --tmpdir "$WORK/tmp" -o "$WORK/hello.r" "$LIB/tests/target/hello.c") \
	> "$WORK/build_hello.log" 2>&1 ||
	{ grep -v peephole "$WORK/build_hello.log" | head -5 | sed 's/^/    /'; die "qcc -c (hello.c) failed"; }
cp "$LIB/build/q9_start.r" "$LIB/build/qclib.l" "$WORK/"
echo "  ok ($(wc -c < "$WORK/q9_ql68" | tr -d ' ') bytes module, $(wc -c < "$WORK/hello.r" | tr -d ' ') bytes hello.r)"

echo "== 2/5 host run: the same link job on the host =="
# The same output name as on the target -- the MODULE NAME comes from -O=.
"$QL68" -a "$WORK/q9_start.r" "$WORK/hello.r" -l="$WORK/qclib.l" -M=8K "-O=$WORK/host/hmod" \
	> "$WORK/host.log" 2>&1 || die "host run failed"
echo "  $(wc -c < "$WORK/host/hmod" | tr -d ' ') bytes"

echo "== 3/5 put module and inputs into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_ql68" /CMDS/q9_ql68 || die "ToolShed copy failed"
for f in q9_start.r hello.r qclib.l; do
	"$Q9_TOOLSHED" copy -r "$WORK/$f" "$WORK/img.hda,/$f" >/dev/null 2>&1 || die "copy $f failed"
done
echo "  ok"

echo "== 4/5 run it in the emulator: ql68k links on the 68030 =="
# Do not wait for the prompt right after sending: it is still in the buffer from the login and
# would match before the module is even loaded. The end marker is the output of echo.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_ql68 -a /dd/q9_start.r /dd/hello.r -l=/dd/qclib.l -M=8K -O=/dd/hmod; echo ql68-end\r"
expect {
	-re {\nql68-end}      { }
	-re {Error #([0-9]+)} { send_log "\nTEST: SYSTEM ERROR $expect_out(1,string)\n" }
	-re {Stack Overflow}  { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}            { send_log "\nTEST: PMMU\n" }
	eof                   { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout               { send_log "\nTEST: TIMEOUT\n"; exit 1 }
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
"$Q9_TOOLSHED" copy -r "$WORK/img.hda,/hmod" "$WORK/target/hmod" >/dev/null 2>&1 ||
	die "cannot read hmod back from the image"
h=$(wc -c < "$WORK/host/hmod" | tr -d ' ')
t=$(wc -c < "$WORK/target/hmod" | tr -d ' ')
if cmp -s "$WORK/host/hmod" "$WORK/target/hmod"; then
	echo "  BYTE-IDENTICAL ($t bytes)"
	echo
	echo "ql68k links on the 68030 and delivers the same as on the host."
	rm -rf "$WORK"
	exit 0
fi
echo "  DIFFERENCE (host $h, target $t bytes)"
cmp -l "$WORK/host/hmod" "$WORK/target/hmod" | head -10 | sed 's/^/    /'
echo "  (work directory: $WORK)"
exit 1
