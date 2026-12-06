#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        printf_float_68k.sh
#
# Description: printf("%f") on a real 68030: checks the IEEE-754-to-decimal conversion
#              (qp_double) AND the argument assignment in the CALLEXT byte offset model (first
#              variadic argument as double vs. as non-double). The
#              probe tests/target/printf_float_68k.c is built with the own tool chain
#              (qcc --largedata), run in the Q9-Flux emulator on a copy of the system image, and
#              each of its eleven lines must appear as a whole line in the session log. The
#              expected values were cross-checked with Python's %.6f.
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
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-printf-float-68k.XXXXXX)"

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
echo "== 1/4 compile, assemble, link (own tool chain) =="
(cd "$REPO/Q9-QCC" && "$QCC" --tmpdir "$WORK/qcc" --largedata -o "$WORK/q9_printf_float" "$LIB/tests/target/printf_float_68k.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -10 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_printf_float" | tr -d ' ') bytes)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_printf_float" /CMDS/q9_printf_float || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# The last line "K ..." is the end marker.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_printf_float\r"
expect {
	-re {K [^\r\n]+[\r\n]} { }
	-re {Stack Overflow}   { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}             { send_log "\nTEST: PMMU\n" }
	eof                    { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout                { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 300
[ -f "$WORK/run.log" ] || die "no emulator log"
echo "  ok"

echo "== 4/4 check the output =="
ok=0
bad=0

#-------------------------------------------------------------------------------------------------
# Function:    check_line
# Description: Look for one expected line as a WHOLE line in the session log.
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

check_line "A 3.500000"
check_line "B -3.500000"
check_line "C 0.000000"
check_line "D 7 3.500000"
check_line "E 3.500000 7"
check_line "F 3.500000 -3.500000"
check_line "G 0.333333"
check_line "H 100.000000"
check_line "I 0.001000"
check_line "J 123456.789000"
check_line "K 2.000000 7.000000 3.500000"
if grep -q "TEST: " "$WORK/run.log"; then
	echo "  aborted in the emulator:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	bad=$((bad + 1))
fi
echo
echo "  $ok of 11 lines correct"
if [ "$bad" -eq 0 ]; then
	rm -rf "$WORK"
	exit 0
fi
echo "  (log: $WORK/run.log)"
exit 1
