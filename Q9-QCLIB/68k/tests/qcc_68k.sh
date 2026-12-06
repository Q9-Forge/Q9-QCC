#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        qcc_68k.sh
#
# Description: The qcc parser itself against qclib, on the 68030. qr68k, qcpp and ql68k are
#              shown on the target already; the parser (q9-qcir/data/qcc_p.c) is the big one.
#              It is built with the own tool chain as a target module (qclib only) and
#              translates its OWN preprocessed source on the 68030 of the Q9-Flux emulator.
#              What is checked is a FIXED POINT, not "runs through": the IR produced on the
#              68030 must be BYTE-IDENTICAL to the IR the host parser produces from the same
#              source. A library error in fread, in number formatting or in realloc shows up
#              this way -- tens of thousands of IR lines give no wrong byte any cover.
#              Before the big run a smoke test translates a one-line program.
#              Input files are copied RAW, not with "copy -l": that writes target line ends
#              ($0d), and the fgets of qclib splits at $0a (see src/file.c).
#              The big run takes hours on the emulated 68030 (26-12-01: about 24,000 of
#              150,000 IR lines per hour); on a timeout the partial IR is checked as a prefix.
#              Variables: STACK_KB     stack of the module in KB (default 1024)
#                         RUN_TIMEOUT  seconds for the big run (default 28800)
#              Exit code: 0 fixed point reached, 1 difference or run error, 2 setup error,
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
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
SRC="$REPO/Q9-FRONTEND-C/q9-qcir/data/qcc_p.c"
: "${STACK_KB:=1024}"
: "${RUN_TIMEOUT:=28800}"
for t in "$QCC" "$QCIR"; do
	[ -x "$t" ] || { echo "ERROR: $t missing -- run 'make' first"; exit 2; }
done
[ -f "$SRC" ] || { echo "ERROR: $SRC missing"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-qcc.XXXXXX)"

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
# Function:    partial_ir
# Description: After an aborted run, fetch the IR written so far and tell whether it is a prefix
#              of the host IR (the output is written in blocks, the last one may be missing).
# Parameter:   none
# Return:      0
#-------------------------------------------------------------------------------------------------
partial_ir() {
	local n
	"$Q9_TOOLSHED" copy -r "$WORK/img.hda,/stage2.ir" "$WORK/stage2.part" >/dev/null 2>&1 || return 0
	n=$(wc -c < "$WORK/stage2.part" | tr -d ' ')
	if [ "$n" -eq 0 ]; then
		echo "  partial IR: nothing written yet"
	elif cmp -s -n "$n" "$WORK/stage2.part" "$WORK/stage1.ir"; then
		echo "  partial IR: $(wc -l < "$WORK/stage2.part" | tr -d ' ') of $(wc -l < "$WORK/stage1.ir" | tr -d ' ') lines, an identical prefix of the host IR"
	else
		echo "  partial IR: $(wc -l < "$WORK/stage2.part" | tr -d ' ') lines, DIFFERS from the host IR:"
		cmp "$WORK/stage2.part" "$WORK/stage1.ir" 2>&1 | head -1 | sed 's/^/    /'
	fi
	return 0
}

echo "== 1/6 host: the parser translates its own source =="
(cd "$REPO/Q9-QCC" && "$QCC" -E --tmpdir "$WORK/tmp" -o "$WORK/qcc_p.i" "$SRC") > "$WORK/pp.log" 2>&1 ||
	{ head -5 "$WORK/pp.log" | sed 's/^/    /'; die "qcc -E failed"; }
"$QCIR" "@$WORK/qcc_p.i" > "$WORK/stage1.ir" 2> "$WORK/stage1.err"
[ "$(tail -1 "$WORK/stage1.ir")" = OK ] || { head -5 "$WORK/stage1.err"; die "not translatable even on the host"; }
echo "  ok ($(wc -l < "$WORK/stage1.ir" | tr -d ' ') IR lines, $(wc -c < "$WORK/stage1.ir" | tr -d ' ') bytes)"

echo "== 2/6 build the parser as a target module (own tool chain, qclib only) =="
# --largedata is mandatory: the parser has far more than 32 KB of global state, and without the
# indirection table the PC-relative addressing of the 68000 does not reach. The large stack:
# the parser descends recursively; with the default stack even the smoke test ends in a stack
# overflow. The module name comes from -o; the session below calls /dd/CMDS/q9_qcc.
(cd "$REPO/Q9-QCC" && "$QCC" --largedata --stack "${STACK_KB}K" --tmpdir "$WORK/tmp" \
	-o "$WORK/q9_qcc" "$SRC") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_qcc" | tr -d ' ') bytes module)"
# Better stop here than be puzzled after the emulator run.
"$Q9_TOOLSHED" ident "$WORK/q9_qcc" 2>/dev/null | grep -q 'Stack size: *\$C00\b' &&
	die "stack size is the default -- --stack did not take effect"

echo "== 3/6 put module, probe and source into a copy of the system image =="
printf 'int main(){ putint(42); }\n' > "$WORK/probe.c"
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_qcc" /CMDS/q9_qcc || die "ToolShed copy failed"
"$Q9_TOOLSHED" copy -r "$WORK/probe.c" "$WORK/img.hda,/probe.c" >/dev/null 2>&1 || die "copy probe.c failed"
"$Q9_TOOLSHED" copy -r "$WORK/qcc_p.i" "$WORK/img.hda,/qcc_src.i" >/dev/null 2>&1 || die "copy source failed"
echo "  ok"

echo "== 4/6 in the emulator: smoke test, then the parser's own source =="
cat > "$WORK/body.exp" <<'EOF'
set timeout 600
send -s "/dd/CMDS/q9_qcc @/dd/probe.c\r"
expect {
	-re {FUNC}           { send_log "\nTEST-SMOKE-OK\n" }
	-re {Stack Overflow} { send_log "\nTEST: SMOKE STACK OVERFLOW\n"; exit 1 }
	-re {PMMU}           { send_log "\nTEST: SMOKE PMMU\n"; exit 1 }
	eof                  { send_log "\nTEST: EMULATOR GONE (smoke test)\n"; exit 1 }
	timeout              { send_log "\nTEST: SMOKE TIMEOUT\n"; exit 1 }
}
expect -re $prompt
set timeout $env(RUN_TIMEOUT)
send -s "/dd/CMDS/q9_qcc @/dd/qcc_src.i >/dd/stage2.ir\r"
expect {
	-re $prompt          { send_log "\nTEST-RUN-END\n" }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU FAULT\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n" }
}
EOF
export RUN_TIMEOUT
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" "$RUN_TIMEOUT"
[ -f "$WORK/run.log" ] || die "no emulator log"
grep -q "TEST-SMOKE-OK" "$WORK/run.log" || {
	echo "  smoke test failed:"; tr -d '\r' < "$WORK/run.log" | tail -20 | sed 's/^/    /'; exit 1; }
grep -q "TEST-RUN-END" "$WORK/run.log" && ! grep -q "TEST: " "$WORK/run.log" || {
	echo "  run did not end regularly:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	partial_ir
	echo "  (log: $WORK/run.log)"; exit 1; }
echo "  ok"

echo "== 5/6 fetch the result =="
"$Q9_TOOLSHED" copy -r "$WORK/img.hda,/stage2.ir" "$WORK/stage2.ir" >/dev/null 2>&1 ||
	die "cannot read the IR back from the image"
echo "  $(wc -c < "$WORK/stage2.ir" | tr -d ' ') bytes"

echo "== 6/6 check the fixed point =="
errs=$(tr -d '\r' < "$WORK/run.log" | grep -cE "qcc: |SEMERR" || true)
last=$(tail -1 "$WORK/stage2.ir")
printf "  error messages in the run: %s\n" "$errs"
printf "  last line:                 %s\n" "$last"
printf "  IR lines 68k / host:       %s / %s\n" \
	"$(wc -l < "$WORK/stage2.ir" | tr -d ' ')" "$(wc -l < "$WORK/stage1.ir" | tr -d ' ')"
fail=0
[ "$last" = OK ] || { echo "  -> last line is not OK"; fail=1; }
[ "$errs" -eq 0 ] || { echo "  -> there were semantic errors"; fail=1; }
if cmp -s "$WORK/stage2.ir" "$WORK/stage1.ir"; then
	echo "  -> IR byte-identical to the host run"
else
	echo "  -> IR DIFFERS:"
	cmp "$WORK/stage2.ir" "$WORK/stage1.ir" | head -3 | sed 's/^/    /'
	diff "$WORK/stage2.ir" "$WORK/stage1.ir" | head -10 | sed 's/^/    /'
	fail=1
fi
echo
if [ $fail -eq 0 ]; then
	echo "THE qcc PARSER RUNS AGAINST qclib ON THE 68030 -- the chain has no foreign parts:"
	echo "qcpp, qcc, qr68k, ql68k, qclib."
	rm -rf "$WORK"
else
	echo "FAILED (work directory: $WORK)"
fi
exit $fail
