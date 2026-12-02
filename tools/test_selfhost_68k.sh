#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        test_selfhost_68k.sh
#
# Description: SELF-HOST TEST: QCC builds itself and translates itself on the real 68k (68030 of
#              the Q9-Flux emulator). No foreign tool chain is involved: the 68k module is made
#              from QCC's own IR with the own back end, assembler and linker against qclib. The
#              test passes when the IR produced on the 68030 is BYTE-IDENTICAL to the IR the host
#              compiler produces from the same source -- a fixed point, not just "runs through".
#                Step 1   qcpp (own headers) preprocesses q9-qcir/data/qcc_p.c   -> selfhost_src.c
#                Step 2   host qcir  @selfhost_src.c                             -> stage1.ir
#                Step 3   stage1.ir -> qir68k -> qr68k -> ql68k (qclib)          -> 68k module
#                Step 5   the module in the emulator  @selfhost_src.c            -> stage2.ir
#                Check    stage2.ir == stage1.ir (byte by byte)
#              First green on 2026-09-01, after the eight struct emission sites had been repaired
#              (struct copy on the real 68k); before, this run reported ~9700 semantic errors.
#              The emulator session itself is test/expect/selfhost_68k.exp (shared, so that other
#              link variants run exactly the same session).
#              Usage: tools/test_selfhost_68k.sh [-k]   (-k keeps the work directory)
#              STACK_KB (environment, default 1024) sets the module stack in KB.
#              Exit code: 0 fixed point reached, 1 different/failed, 2 setup error, 77 skipped.
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-01| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
# 26-12-02| 0.21| Library path Q9-QCLIB/68k (moved from Q9-BACKEND-68K/q9-qclib)           | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$PWD"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
KEEP=0
[ "${1:-}" = "-k" ] && KEEP=1
STACK_KB="${STACK_KB:-1024}"
QCPP="$REPO/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
INC="$REPO/Q9-DEFS/include"
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR68K="$REPO/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QR68K="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL68K="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
LIBB="$REPO/Q9-QCLIB/68k/build"
PARSER="$REPO/Q9-FRONTEND-C/q9-qcir/data/qcc_p.c"
PROBE="$REPO/test/bootstrap_probe.c"
EXP="$REPO/test/expect/selfhost_68k.exp"
for f in "$QCPP" "$QCIR" "$QIR68K" "$QR68K" "$QL68K" "$LIBB/q9_start.r" "$LIBB/qclib.l"; do
	[ -e "$f" ] || { echo "ERROR: $f missing -- run 'make' first"; exit 2; }
done
for f in "$PARSER" "$PROBE" "$EXP"; do
	[ -f "$f" ] || { echo "ERROR: $f missing"; exit 2; }
done
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qcc-selfhost.XXXXXX)"
# Work on a COPY of the image. ToolShed writes past the emulator directly into the image file --
# if an emulator runs on the same image at the same time, the file system can get damaged.
IMG="$WORK/img.hda"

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

echo "== 1/6 host: QCC translates its own parser =="
"$QCPP" -I"$INC" "$PARSER" "$WORK/selfhost_src.c" > "$WORK/qcpp.log" 2>&1 ||
	{ head -5 "$WORK/qcpp.log"; die "qcpp on the parser source"; }
"$QCIR" "@$WORK/selfhost_src.c" > "$WORK/stage1.ir" 2> "$WORK/stage1.err"
rc=$?
if [ $rc -ne 0 ] || [ "$(tail -1 "$WORK/stage1.ir")" != "OK" ]; then
	echo "  rc=$rc final word=$(tail -1 "$WORK/stage1.ir")"; head -5 "$WORK/stage1.err"
	die "cannot be translated even on the host -- that is the finding itself"
fi
echo "  ok ($(wc -l < "$WORK/stage1.ir" | tr -d ' ') IR lines, $(wc -c < "$WORK/stage1.ir" | tr -d ' ') bytes)"

# -largedata is mandatory: the parser has far more than 32 KB of global state; without the
# indirection table the assembler reports "value out of range".
echo "== 2/6 back end (-native -largedata -remotedata) =="
"$QIR68K" "$WORK/stage1.ir" "$WORK/stage2.s68k" -native -largedata -remotedata > "$WORK/qir.log" 2>&1 ||
	{ tail -3 "$WORK/qir.log"; die "qir68k"; }
echo "  ok ($(wc -l < "$WORK/stage2.s68k" | tr -d ' ') assembler lines)"

echo "== 3/6 qr68k + ql68k (qclib) =="
"$QR68K" "$WORK/stage2.s68k" -o="$WORK/stage2.r" > "$WORK/qr.log" 2>&1
[ -s "$WORK/stage2.r" ] || { grep -iE "error|out of range" "$WORK/qr.log" | head -10; die "qr68k on stage2.s68k"; }
cp "$LIBB/q9_start.r" "$LIBB/qclib.l" "$WORK/"
# -M=1024K: the parser descends recursively. With the default stack the smoke test already
# stops with "**** Stack Overflow ****".
"$QL68K" -a "$WORK/q9_start.r" "$WORK/stage2.r" -l="$WORK/qclib.l" -M="${STACK_KB}K" \
	-O="$WORK/q9_qcc_stage2" > "$WORK/ql.log" 2>&1
[ -f "$WORK/q9_qcc_stage2" ] || { grep -iE "error|unresolved" "$WORK/ql.log" | head -20; die "ql68k"; }
echo "  ok ($(wc -c < "$WORK/q9_qcc_stage2" | tr -d ' ') bytes module)"

# Better stop here than be puzzled after the emulator run.
if "$Q9_TOOLSHED" ident "$WORK/q9_qcc_stage2" | grep -q 'Stack size: *\$C00\b'; then
	die "stack size is the default value -- -M= did not take effect"
fi

echo "== 4/6 prepare the image copy =="
q9_image_copy "$IMG" || die "image copy failed"
q9_image_put "$IMG" "$WORK/q9_qcc_stage2" /CMDS/q9_qcc_stage2 || die "ToolShed copy of the module"
"$Q9_TOOLSHED" copy -l -r "$WORK/selfhost_src.c" "$IMG,/selfhost_src.c" >/dev/null 2>&1 ||
	die "ToolShed copy of the source"
"$Q9_TOOLSHED" copy -l -r "$PROBE" "$IMG,/bootstrap_probe.c" >/dev/null 2>&1 ||
	die "ToolShed copy of the smoke test"
echo "  ok"

echo "== 5/6 in the emulator: smoke test, then the own parser =="
# The emulator session lives in its own file (test/expect/selfhost_68k.exp), see the header.
QCC_IMAGE="$IMG" QCC_MODULE=q9_qcc_stage2 QCC_PROBE=/dd/bootstrap_probe.c \
	QCC_SRC=/dd/selfhost_src.c QCC_OUT=/dd/stage2.ir QCC_LOG="$WORK/run.log" \
	expect -f "$EXP" > "$WORK/expect.out" 2>&1
[ -f "$WORK/run.log" ] || { cat "$WORK/expect.out"; die "no emulator log -- did the emulator run?"; }

grep -q 'SELFHOST: SMOKE OK' "$WORK/run.log" ||
	{ echo "  smoke test red"; tr -d '\r' < "$WORK/run.log" | tail -20; echo "TEST RED (work directory: $WORK)"; exit 1; }
grep -q 'SELFHOST: RUN FINISHED' "$WORK/run.log" || {
	echo "  run did not end regularly:"; grep 'SELFHOST:' "$WORK/run.log"
	echo "TEST RED (work directory: $WORK)"; exit 1; }
echo "  ok"

echo "== 6/6 evaluation =="
# The emulator must be gone before ToolShed reads the same image.
pkill -f "q9.exe.*$IMG" 2>/dev/null
sleep 2
"$Q9_TOOLSHED" copy -l -r "$IMG,/stage2.ir" "$WORK/stage2.ir" >/dev/null 2>&1 ||
	die "stage2.ir cannot be read from the image"

errs=$(tr -d '\r' < "$WORK/run.log" | grep -cE 'qcc: |SEMERR' || true)
last=$(tail -1 "$WORK/stage2.ir")
printf '  error messages in the run: %s\n' "$errs"
printf '  final word:                %s\n' "$last"
printf '  IR lines 68k / host:       %s / %s\n' \
	"$(wc -l < "$WORK/stage2.ir" | tr -d ' ')" "$(wc -l < "$WORK/stage1.ir" | tr -d ' ')"

fail=0
[ "$last" = "OK" ] || { echo "  -> final word is not OK"; fail=1; }
[ "$errs" -eq 0 ]  || { echo "  -> there were semantic errors"; fail=1; }
if cmp -s "$WORK/stage2.ir" "$WORK/stage1.ir"; then
	echo "  -> IR byte-identical to the host run"
else
	echo "  -> IR DIFFERS:"; cmp "$WORK/stage2.ir" "$WORK/stage1.ir" | head -3
	diff "$WORK/stage2.ir" "$WORK/stage1.ir" | head -10
	fail=1
fi

echo
if [ $fail -eq 0 ]; then
	echo "SELF-HOST GREEN -- fixed point reached on the real 68030"
	if [ $KEEP -eq 1 ]; then echo "work directory: $WORK"; else rm -rf "$WORK"; fi
	exit 0
fi
echo "SELF-HOST RED (work directory: $WORK)"
exit 1
