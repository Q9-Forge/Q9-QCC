#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        lineend68k.sh
#
# Description: MEASUREMENT, no pass/fail comparison: how does the reference C library split lines?
#              tests/target/lineend.c is compiled with the own tool chain and linked against the
#              reference C library with the reference linker (qclib had no fgets yet when this
#              was measured), then run on the 68030 of the Q9-Flux emulator on a copy of the
#              system image. The printed split is the specification for the fgets of qclib
#              (see tests/fgets68k.sh).
#              Exit code: 0 measurement printed (also when the run ended early; the log is kept
#              then), 2 setup error, 77 skipped.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-07| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
LIB="$PWD"
REPO="$(cd ../.. && pwd)"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
QCPP="$REPO/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR68K="$REPO/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QR68K="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
for t in "$QCPP" "$QCIR" "$QIR68K" "$QR68K"; do
	[ -x "$t" ] || { echo "ERROR: $t missing -- run 'make' there first"; exit 2; }
done
[ -f "$LIB/build/q9_start.r" ] || { echo "ERROR: build/q9_start.r missing -- run 'make' first"; exit 2; }
q9_need_target
q9_need_rom
q9_need_ref Q9_REF_CLIBS

WORK="$(mktemp -d /tmp/qclib-lineend68k.XXXXXX)"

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

#-------------------------------------------------------------------------------------------------
# Function:    build_obj
# Description: Compile a C source into a relocatable object with the single tools of the own
#              chain, large data model WITHOUT -remotedata (qcc --largedata would add it).
# Parameter:   src                                   C source
#              obj                                   object file to write
# Return:      0 on success, 1 otherwise (first error lines are printed)
#-------------------------------------------------------------------------------------------------
build_obj() {
	"$QCPP" -I"$REPO/Q9-FRONTEND-C/q9-qcpp/include" "$1" "$WORK/t.i" > "$WORK/qcpp.log" 2>&1 ||
		{ head -5 "$WORK/qcpp.log" | sed 's/^/    /'; return 1; }
	"$QCIR" "@$WORK/t.i" > "$WORK/t.ir" 2> "$WORK/qcir.err"
	[ "$(tail -1 "$WORK/t.ir")" = OK ] || { head -5 "$WORK/qcir.err" | sed 's/^/    /'; return 1; }
	"$QIR68K" "$WORK/t.ir" "$WORK/t.s68" -native -largedata > "$WORK/qir68k.log" 2>&1 ||
		{ head -5 "$WORK/qir68k.log" | sed 's/^/    /'; return 1; }
	"$QR68K" "$WORK/t.s68" "-o=$2" > "$WORK/qr68k.log" 2>&1 ||
		{ head -5 "$WORK/qr68k.log" | sed 's/^/    /'; return 1; }
}

echo "== 1/3 compile (own tool chain) and link against the reference C library =="
build_obj "$LIB/tests/target/lineend.c" "$WORK/le.r" || die "compiling lineend.c failed"
cp "$LIB/build/q9_start.r" "$WORK/"
# Q9_REF_CLIBS lists the libraries (Windows paths) in link order.
libs=""
for l in $Q9_REF_CLIBS; do
	libs="$libs -l=$l"
done
q9_ref_run "$WORK" "$Q9_REF_LINK" "-a q9_start.r le.r$libs -M=8K -o=q9_lineend" > "$WORK/link.log" 2>&1
[ -f "$WORK/q9_lineend" ] || { grep -iE "error|unresolved" "$WORK/link.log" | head -6 | sed 's/^/    /'; die "reference link failed"; }
echo "  ok ($(wc -c < "$WORK/q9_lineend" | tr -d ' ') bytes)"

echo "== 2/3 put it into a copy of the system image and run it =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_lineend" /CMDS/q9_lineend || die "ToolShed copy failed"
cat > "$WORK/body.exp" <<'EOF2'
send -s "/dd/CMDS/q9_lineend\r"
expect {
	-re {lines total}       { }
	-re {PMMU}              { send_log "\nTEST: PMMU\n" }
	timeout                 { send_log "\nTEST: TIMEOUT\n" }
}
expect -re $prompt
EOF2
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp"
[ -f "$WORK/run.log" ] || die "no emulator log"

echo "== 3/3 measured values =="
tr -d '\r' < "$WORK/run.log" | grep -E "^(written|line|lines) |TEST:" | sed 's/^/  /'
echo
if tr -d '\r' < "$WORK/run.log" | grep -q '^lines total'; then
	rm -rf "$WORK"
else
	echo "(run ended early, log: $WORK/run.log)"
fi
exit 0
