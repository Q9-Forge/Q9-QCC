#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        qccb_68k.sh
#
# Description: The back end qir68k on the 68030. qcpp, the qcc parser, qr68k and ql68k were
#              already shown on the target; the back end was the only link of the chain that
#              had never run there (the way from IR to assembler source). It is built with the
#              own tool chain as a target module (qclib only), translates the IR of
#              tests/target/hello.c on the 68030 of the Q9-Flux emulator, and the assembler
#              source must be BYTE-IDENTICAL to the host run on the same IR.
#              The output NAME matters: with -native the back end derives the psect name from
#              it, so different names always give a difference. Both runs write "out.s68".
#              Input files are copied RAW, not with "copy -l": that writes target line ends
#              ($0d), and the fgets of qclib splits at $0a (see src/file.c).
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
# 26-09-07| 0.10| Initial version                                                          | afoe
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
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR68K="$REPO/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
for t in "$QCC" "$QCPP" "$QCIR" "$QIR68K"; do
	[ -x "$t" ] || { echo "ERROR: $t missing -- run 'make' first"; exit 2; }
done
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-qccb.XXXXXX)"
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

echo "== 1/5 build the back end as a target module and the IR input =="
# The module name comes from -o; the session below calls /dd/CMDS/q9_qccb.
(cd "$REPO/Q9-QCC" && "$QCC" --largedata --stack 64K --tmpdir "$WORK/tmp" \
	-o "$WORK/q9_qccb" "$REPO/Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
"$QCPP" -I"$REPO/Q9-DEFS/include" "$LIB/tests/target/hello.c" "$WORK/hello.i" ||
	die "qcpp on hello.c failed"
"$QCIR" "@$WORK/hello.i" > "$WORK/hello.ir" 2> "$WORK/hello.err"
[ "$(tail -1 "$WORK/hello.ir")" = OK ] || { head -5 "$WORK/hello.err"; die "qcir on hello.i failed"; }
echo "  ok ($(wc -c < "$WORK/q9_qccb" | tr -d ' ') bytes module, $(wc -l < "$WORK/hello.ir" | tr -d ' ') IR lines)"

echo "== 2/5 host run for comparison =="
cp "$WORK/hello.ir" "$WORK/host/in.ir"
(cd "$WORK/host" && "$QIR68K" in.ir out.s68 -native > ../host.log 2>&1) || die "host run failed"
echo "  $(wc -c < "$WORK/host/out.s68" | tr -d ' ') bytes"

echo "== 3/5 put module and IR into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_qccb" /CMDS/q9_qccb || die "ToolShed copy failed"
"$Q9_TOOLSHED" copy -r "$WORK/hello.ir" "$WORK/img.hda,/in.ir" >/dev/null 2>&1 || die "copy in.ir failed"
echo "  ok"

echo "== 4/5 run it in the emulator: the back end translates on the 68030 =="
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_qccb /dd/in.ir /dd/out.s68 -native; echo qccb-end\r"
expect {
	-re {\nqccb-end}      { }
	-re {Error #([0-9]+)} { send_log "\nTEST: SYSTEM ERROR $expect_out(1,string)\n" }
	-re {Stack Overflow}  { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}            { send_log "\nTEST: PMMU\n" }
	eof                   { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout               { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
expect -re $prompt
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 1200
[ -f "$WORK/run.log" ] || die "no emulator log"
if grep -q "TEST: " "$WORK/run.log"; then
	echo "  run did not end regularly:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	tr -d '\r' < "$WORK/run.log" | tail -12 | sed 's/^/    /'
	exit 1
fi
echo "  ok"

echo "== 5/5 compare the result =="
"$Q9_TOOLSHED" copy -r "$WORK/img.hda,/out.s68" "$WORK/target/out.s68" >/dev/null 2>&1 ||
	die "cannot read out.s68 back from the image"
h=$(wc -c < "$WORK/host/out.s68" | tr -d ' ')
t=$(wc -c < "$WORK/target/out.s68" | tr -d ' ')
if cmp -s "$WORK/host/out.s68" "$WORK/target/out.s68"; then
	echo "  BYTE-IDENTICAL ($t bytes)"
	echo
	echo "qir68k runs on the 68030 -- with it EVERY link of the chain is shown on the"
	echo "target: qcpp, qcc, qir68k, qr68k, ql68k."
	rm -rf "$WORK"
	exit 0
fi
echo "  DIFFERENCE (host $h, target $t bytes)"
cmp "$WORK/host/out.s68" "$WORK/target/out.s68" | head -2 | sed 's/^/    /'
diff "$WORK/host/out.s68" "$WORK/target/out.s68" | head -10 | sed 's/^/    /'
echo "  (work directory: $WORK)"
exit 1
