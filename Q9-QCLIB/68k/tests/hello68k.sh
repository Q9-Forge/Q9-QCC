#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        hello68k.sh
#
# Description: Target run of the library probe tests/target/hello.c: the program is built with
#              the own tool chain (qcc -o, linked only against qclib), run on the 68030 of the
#              Q9-Flux emulator on a copy of the system image, and every expected output line
#              must appear as a whole line in the session log. Byte identity is no criterion
#              here (the reference C library comes without sources, so there is no common input);
#              what counts is the BEHAVIOR, and that can only be measured on the target.
#              The expected lines are not made up: they were taken over from the line-by-line
#              comparison with the reference C library (tests/vsclib.sh). Check new cases there
#              first -- expectations written by hand can share the error of the code (a missing
#              newline after puts once slipped through this way).
#              Exit code: 0 all lines found, 1 lines missing, 2 setup error, 77 skipped.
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
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-hello68k.XXXXXX)"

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

echo "== 1/4 build the module (own tool chain, qclib only) =="
(cd "$REPO/Q9-QCC" && "$QCC" -o "$WORK/q9_hello" "$LIB/tests/target/hello.c") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_hello" | tr -d ' ') bytes)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_hello" /CMDS/q9_hello || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker, NOT for the prompt: after the login the prompt is
# still in the buffer and matches at once, and Ctrl-] then kills the module before it prints.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_hello\r"
expect {
	-re {hello done}     { }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp"
[ -f "$WORK/run.log" ] || die "no emulator log"
echo "  ok"

echo "== 4/4 check the output =="
ok=0
bad=0

#-------------------------------------------------------------------------------------------------
# Function:    check_line
# Description: Look for one expected line as a WHOLE line in the session log. A plain substring
#              search is not enough: "puts worksread 11" would contain both texts and hide a
#              missing newline.
# Parameter:   line                                  expected line
# Return:      0; counts the result in ok/bad
#-------------------------------------------------------------------------------------------------
check_line() {
	if tr -d '\r' < "$WORK/run.log" | grep -qxF "$1"; then
		echo "  ok      $1"
		ok=$((ok + 1))
	else
		echo "  MISSING $1"
		bad=$((bad + 1))
	fi
}

check_line "Hello world"
check_line "42 -7 0"
check_line "hex ff, char A, percent %"
check_line "puts works"
check_line "written 11"
check_line "read 11: Hello File!"
check_line "str 11 File! 0 -1 1"
check_line "strchr0 1"
check_line "sprintf 42|xy|A|abc"
check_line "long -123456"
check_line "realloc 1 7"
check_line "returns 1 33"
check_line "back 30: fp 7 seven 7"
check_line "fputs no newline!"
check_line "hello done"
if grep -q "TEST: " "$WORK/run.log"; then
	echo "  aborted in the emulator:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	bad=$((bad + 1))
fi
echo
echo "  $ok of 15 lines correct"
if [ "$bad" -eq 0 ]; then
	rm -rf "$WORK"
	exit 0
fi
echo "  (log: $WORK/run.log)"
exit 1
