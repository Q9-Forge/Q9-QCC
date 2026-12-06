#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        libc68k.sh
#
# Description: Public-interface regression of qclib against the HOST libc: a test source with
#              "CASE" output lines (for example tests/memcmp.c) is built natively on the host
#              (cc -fno-builtin) and with the own tool chain against qclib, the module runs on the
#              68030 of the Q9-Flux emulator on a copy of the system image, and the "CASE" lines
#              of both runs must be identical character by character. The program must end with
#              the line "CASE done". The host oracle is produced anew every time (see
#              tests/fgets68k.sh for why the host libc is the oracle here).
#              Usage:     bash tests/libc68k.sh tests/memcmp.c [--regabi]
#              --regabi compiles the test with the register convention (qir68k -regabi), so
#              the same library is checked with programs of both conventions.
#              (a relative source path is taken from the current directory if it exists there,
#              otherwise from the q9-qclib directory)
#              Exit code: 0 identical output, 1 difference or run error, 2 setup error,
#              77 skipped.
# Owner:       afoe / cla
# Version:     0.22
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-18| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
# 26-12-03| 0.21| Start the network for tests with the marker QCLIB_NEEDS_NET              | cla
# 26-12-06| 0.22| Option --regabi: build the test with the register convention             | ada
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail
SOURCE="${1:-}"
REGABI=""
[ "${2:-}" = "--regabi" ] && REGABI="-regabi"
[ -n "$SOURCE" ] || { echo "ERROR: test source required (usage: bash tests/libc68k.sh tests/memcmp.c)"; exit 2; }
case "$SOURCE" in
/*) ;;
*)  [ -f "$SOURCE" ] && SOURCE="$PWD/$SOURCE";;
esac

cd "$(dirname "${BASH_SOURCE[0]}")/.."
LIB="$PWD"
REPO="$(cd ../.. && pwd)"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
QCPP="$REPO/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR68K="$REPO/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QR68K="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL68K="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
for t in "$QCPP" "$QCIR" "$QIR68K" "$QR68K" "$QL68K"; do
	[ -x "$t" ] || { echo "ERROR: $t missing -- run 'make' there first"; exit 2; }
done
[ -f "$LIB/build/q9_start.r" ] && [ -f "$LIB/build/qclib.l" ] ||
	{ echo "ERROR: build/q9_start.r or build/qclib.l missing -- run 'make' first"; exit 2; }
case "$SOURCE" in
/*) ;;
*)  SOURCE="$LIB/$SOURCE";;
esac
[ -f "$SOURCE" ] || { echo "ERROR: test source $SOURCE not found"; exit 2; }
command -v cc >/dev/null 2>&1 || q9_skip "no host C compiler (cc) for the oracle"
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-libc68k.XXXXXX)"
mkdir -p "$WORK/host"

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
#              chain, large data model WITHOUT -remotedata (qcc --largedata would add it), with
#              -regabi when the option --regabi is given.
# Parameter:   src                                   C source
#              obj                                   object file to write
# Return:      0 on success, 1 otherwise (first error lines are printed)
#-------------------------------------------------------------------------------------------------
build_obj() {
	"$QCPP" -I"$REPO/Q9-DEFS/include" "$1" "$WORK/t.i" > "$WORK/qcpp.log" 2>&1 ||
		{ head -5 "$WORK/qcpp.log" | sed 's/^/    /'; return 1; }
	"$QCIR" "@$WORK/t.i" > "$WORK/t.ir" 2> "$WORK/qcir.err"
	[ "$(tail -1 "$WORK/t.ir")" = OK ] || { head -5 "$WORK/qcir.err" | sed 's/^/    /'; return 1; }
	"$QIR68K" "$WORK/t.ir" "$WORK/t.s68" -native -largedata $REGABI > "$WORK/qir68k.log" 2>&1 ||
		{ head -5 "$WORK/qir68k.log" | sed 's/^/    /'; return 1; }
	"$QR68K" "$WORK/t.s68" "-o=$2" > "$WORK/qr68k.log" 2>&1 ||
		{ head -5 "$WORK/qr68k.log" | sed 's/^/    /'; return 1; }
}

echo "== 1/4 the oracle: the same source on the host =="
cp "$SOURCE" "$WORK/host/test.c"
( cd "$WORK/host" && cc -w -O1 -fno-builtin -o testh test.c ) || die "host cc failed"
( cd "$WORK/host" && ./testh ) > "$WORK/host.out" 2>&1 || die "host run failed"
sed 's/^/    /' "$WORK/host.out"

echo "== 2/4 link against qclib (own tool chain) =="
build_obj "$SOURCE" "$WORK/test.r" || die "compiling $SOURCE failed"
"$QL68K" -a "$LIB/build/q9_start.r" "$WORK/test.r" -l="$LIB/build/qclib.l" \
	-M=64K "-O=$WORK/q9_libctest" > "$WORK/link.log" 2>&1
[ -f "$WORK/q9_libctest" ] || { head -6 "$WORK/link.log" | sed 's/^/    /'; die "ql68k failed"; }
echo "  ok ($(wc -c < "$WORK/q9_libctest" | tr -d ' ') bytes)"

echo "== 3/4 run it in the emulator =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_libctest" /CMDS/q9_libctest || die "ToolShed copy failed"
# A test that uses the network (marker QCLIB_NEEDS_NET in the source) first starts the network
# stack of the image: interface database, network modules, buffers, interfaces.
: > "$WORK/body.exp"
if grep -q QCLIB_NEEDS_NET "$SOURCE"; then
	cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/SYS/loadidb; load /dd/netmods; mbinstall; ipstart; echo NET_UP\r"
expect {
	-re {[\r\n]NET_UP}         { }
	timeout                   { send_log "\nTEST: NETWORK START TIMEOUT\n" }
}
EOF
fi
# Wait for the program's own last line, not for the prompt (still in the buffer after the login).
cat >> "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_libctest\r"
expect {
	-re {CASE done}            { }
	-re {PMMU}                { send_log "\nTEST: PMMU\n" }
	-re {Stack Overflow}      { send_log "\nTEST: STACK OVERFLOW\n" }
	eof                       { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout                   { send_log "\nTEST: TIMEOUT\n" }
}
expect -re $prompt
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp"
[ -f "$WORK/run.log" ] || die "no emulator log"
if grep -q "TEST: " "$WORK/run.log" || ! tr -d '\r' < "$WORK/run.log" | grep -q '^CASE done'; then
	echo "  run did not end normally:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	tail -12 "$WORK/run.log" | sed 's/^/    /'
	echo "  (log: $WORK/run.log)"
	exit 1
fi
echo "  ok"

echo "== 4/4 compare =="
# Cut only the program's lines out of the terminal log (and no marker of the session itself:
# the comparison once got stuck on one).
tr -d '\r' < "$WORK/run.log" | grep -E '^CASE ' > "$WORK/target.out" || true
sed 's/^/    /' "$WORK/target.out"
echo
if diff -q "$WORK/host.out" "$WORK/target.out" >/dev/null; then
	echo "  *** IDENTICAL to the host run -- public interface verified ***"
	rm -rf "$WORK"
	exit 0
fi
echo "  DIFFERENCE (< host, > target):"
diff "$WORK/host.out" "$WORK/target.out" | sed 's/^/    /'
echo "  (log: $WORK/run.log)"
exit 1
