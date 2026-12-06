#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        test_regabi_chain.sh
#
# Description: Whole-chain test of the 68k register calling convention (docs/PLAN_REGISTER_ABI.md,
#              step 7, the only mode since step 8). The five tools are built on the host
#              (generation 1) and then translate on the 68030 of the Q9-Flux emulator:
#                host (generation 1)  qcpp, qcir, qir68k, qr68k and ql68k, each through
#                                     qcpp -> qcir -> qir68k -> qr68k -> ql68k against
#                                     the repository qclib, as target modules q9_qcpp, q9_qcc,
#                                     q9_qccb, q9_qr68, q9_ql68
#                host                 hello.c through the same host chain -> q9_hk
#                68030                hello.c through the five generation-1 modules -> q9_hk,
#                                     then the module is started
#                68030 (generation 2) the sources of the tools named in CHAIN_TOOLS through the
#                                     generation-1 modules -> q9_<tool>
#                check                every intermediate file (.i .ir .s68 .r) and every module
#                                     built on the 68030 BYTE-IDENTICAL to the host one; for the
#                                     tools this means generation 2 == generation 1 (fixed point)
#              Both sides run in a directory of the same layout with relative names (sources and
#              headers in ./include), because the psect name comes from the qir68k output name,
#              the module name from -O= and the line markers of qcpp from the paths.
#              Variables: CHAIN_TOOLS  tools that translate themselves on the 68030 (default
#                                      "ql68"; all: "qcpp qcc qccb qr68 ql68" -- the long ones
#                                      take a long time in the emulator)
#                         CHAIN_TIMEOUT  seconds per emulator step (default 7200)
#              The work directory (with a private copy of the system image, about 4.3 GB) lies
#              below $TMPDIR (default /tmp).
#              Usage: tools/test_regabi_chain.sh [-k]   (-k keeps the work directory)
#              Exit code: 0 everything identical, 1 difference or run error, 2 setup error,
#              77 skipped.
# Owner:       afoe / ada
# Version:     0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-06| 0.10| Initial version (PLAN_REGISTER_ABI step 7)                               | ada
# 26-12-06| 0.11| qir68k without -regabi: the register convention is the only mode        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$PWD"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
KEEP=0
[ "${1:-}" = "-k" ] && KEEP=1
: "${CHAIN_TOOLS:=ql68}"
: "${CHAIN_TIMEOUT:=7200}"
QCPP="$REPO/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR68K="$REPO/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QR68="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL68="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
LIBB="$REPO/Q9-QCLIB/68k/build"
INC="$REPO/Q9-DEFS/include"
HELLO="$REPO/Q9-QCLIB/68k/tests/target/hello.c"
for t in "$QCPP" "$QCIR" "$QIR68K" "$QR68" "$QL68" "$LIBB/q9_start.r" "$LIBB/qclib.l" "$HELLO"; do
	[ -e "$t" ] || { echo "ERROR: $t missing -- run 'make' first"; exit 2; }
done
q9_need_target
q9_need_rom

#-------------------------------------------------------------------------------------------------
# Function:    tool_info
# Description: Source file, extra source files and stack size of one tool.
# Parameter:   name                                  short name (qcpp qcc qccb qr68 ql68)
# Return:      prints "source stack [extra ...]"; exit status 1 for an unknown name
#-------------------------------------------------------------------------------------------------
tool_info() {
	case "$1" in
	qcpp) echo "$REPO/Q9-FRONTEND-C/q9-qcpp/src/qcpp.c 512K" ;;
	qcc)  echo "$REPO/Q9-FRONTEND-C/q9-qcir/data/qcc_p.c 1024K" ;;
	qccb) echo "$REPO/Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp 64K $REPO/Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_peephole.c" ;;
	qr68) echo "$REPO/Q9-BACKEND-68K/q9-qr68k/src/qr68.c 512K" ;;
	ql68) echo "$REPO/Q9-BACKEND-68K/q9-ql68k/src/ql68.c 512K" ;;
	*) return 1 ;;
	esac
}
ALL_TOOLS="qcpp qcc qccb qr68 ql68"
for t in $CHAIN_TOOLS; do
	tool_info "$t" >/dev/null || { echo "ERROR: unknown tool in CHAIN_TOOLS: $t"; exit 2; }
done

WORK="$(mktemp -d "${TMPDIR:-/tmp}/qcc-regabi-chain.XXXXXX")"
HOST="$WORK/host"
mkdir -p "$HOST/include" "$WORK/target"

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
# Function:    host_build
# Description: Run one job through the host chain in $HOST, with the names the target uses.
# Parameter:   module                                module name (also the base of every file)
#              source                                source file name, relative to $HOST
#              stack                                 stack size (for example 512K)
# Return:      0 on success, 1 otherwise (the log is $HOST/<module>.log)
#-------------------------------------------------------------------------------------------------
host_build() {
	local m="$1" src="$2" stack="$3"
	(cd "$HOST" &&
		"$QCPP" -Iinclude "$src" "$m.i" &&
		"$QCIR" "@$m.i" > "$m.ir" 2> "$m.qcir.err" &&
		[ "$(tail -1 "$m.ir")" = OK ] &&
		"$QIR68K" "$m.ir" "$m.s68" -native -largedata -remotedata &&
		"$QR68" "$m.s68" "-o=$m.r" &&
		"$QL68" -a q9_start.r "$m.r" -l=qclib.l "-M=$stack" "-O=$m" &&
		[ -f "$m" ]) > "$HOST/$m.log" 2>&1
}

echo "== 1/6 host: the five tools (generation 1) =="
cp "$LIBB/q9_start.r" "$LIBB/qclib.l" "$HELLO" "$HOST/"
cp "$INC"/*.h "$HOST/include/"
for t in $ALL_TOOLS; do
	# shellcheck disable=SC2046
	set -- $(tool_info "$t")
	src="$1" stack="$2"; shift 2
	cp "$src" "$@" "$HOST/"
	host_build "q9_$t" "$(basename "$src")" "$stack" ||
		{ tail -5 "$HOST/q9_$t.log"; die "host build of q9_$t failed"; }
	cp "$HOST/q9_$t" "$WORK/gen1_q9_$t"
	printf '  %-8s %9s bytes\n' "q9_$t" "$(wc -c < "$HOST/q9_$t" | tr -d ' ')"
done

echo "== 2/6 host: hello.c =="
host_build q9_hk hello.c 8K || { tail -5 "$HOST/q9_hk.log"; die "host build of hello.c failed"; }
echo "  q9_hk $(wc -c < "$HOST/q9_hk" | tr -d ' ') bytes"

echo "== 3/6 copy of the system image: generation-1 modules, sources, headers =="
IMG="$WORK/img.hda"
q9_image_copy "$IMG" || die "image copy failed"
for t in $ALL_TOOLS; do
	q9_image_put "$IMG" "$WORK/gen1_q9_$t" "/CMDS/q9_$t" || die "ToolShed copy of q9_$t failed"
done
# Everything RAW ("copy -r"): "copy -l" would write target line ends, and the fgets of qclib
# splits at $0a.
"$Q9_TOOLSHED" makdir "$IMG,/rc" >/dev/null 2>&1 || die "makdir /rc failed"
"$Q9_TOOLSHED" makdir "$IMG,/rc/include" >/dev/null 2>&1 || die "makdir /rc/include failed"
inputs="hello.c q9_start.r qclib.l"
for t in $CHAIN_TOOLS; do
	# shellcheck disable=SC2046
	set -- $(tool_info "$t")
	inputs="$inputs $(basename "$1")"; shift 2
	for x in "$@"; do inputs="$inputs $(basename "$x")"; done
done
for f in $inputs; do
	"$Q9_TOOLSHED" copy -r "$HOST/$f" "$IMG,/rc/$f" >/dev/null 2>&1 || die "copy $f failed"
done
for h in "$HOST"/include/*.h; do
	"$Q9_TOOLSHED" copy -r "$h" "$IMG,/rc/include/$(basename "$h")" >/dev/null 2>&1 ||
		die "copy $(basename "$h") failed"
done
echo "  ok"

echo "== 4/6 in the emulator: hello.c, then the tools translate themselves =="
{
	cat <<'EOF'
proc step {nr cmd} {
	global prompt
	send_log "\nCHAIN: STEP $nr BEGINS [clock seconds]\n"
	send -s "$cmd\r"
	expect {
		-re {cannot execute binary file} {
			send_log "\nTEST: STEP $nr MODULE NOT STARTED\n"; exit 1 }
		-re $prompt          { send_log "\nCHAIN: STEP $nr DONE [clock seconds]\n" }
		-re {PMMU}           { send_log "\nTEST: STEP $nr PMMU\n"; exit 1 }
		-re {Stack Overflow} { send_log "\nTEST: STEP $nr STACK OVERFLOW\n"; exit 1 }
		eof                  { send_log "\nTEST: STEP $nr EMULATOR GONE\n"; exit 1 }
		timeout              { send_log "\nTEST: STEP $nr TIMEOUT\n"; exit 1 }
	}
}
send -s "chd /dd/rc\r"
expect -re $prompt
EOF
	# job <module> <source> <stack>: the same five steps as host_build
	job() {
		local m="$1" src="$2" stack="$3"
		echo "step $m.1 \"/dd/CMDS/q9_qcpp -Iinclude $src $m.i\""
		echo "step $m.2 \"/dd/CMDS/q9_qcc @$m.i >$m.ir\""
		echo "step $m.3 \"/dd/CMDS/q9_qccb $m.ir $m.s68 -native -largedata -remotedata\""
		echo "step $m.4 \"/dd/CMDS/q9_qr68 $m.s68 -o=$m.r\""
		echo "step $m.5 \"/dd/CMDS/q9_ql68 -a q9_start.r $m.r -l=qclib.l -M=$stack -O=$m\""
	}
	job q9_hk hello.c 8K
	echo 'step q9_hk.6 "attr q9_hk -e -pe"'
	echo 'step q9_hk.7 "/dd/rc/q9_hk"'
	for t in $CHAIN_TOOLS; do
		# shellcheck disable=SC2046
		set -- $(tool_info "$t")
		job "q9_$t" "$(basename "$1")" "$2"
	done
} > "$WORK/body.exp"
start=$(date +%s)
q9_target_run "$IMG" "$WORK/run.log" "$WORK/body.exp" "$CHAIN_TIMEOUT"
[ -f "$WORK/run.log" ] || die "no emulator log"
echo "  emulator session: $(( $(date +%s) - start )) s"
steps="q9_hk.1 q9_hk.2 q9_hk.3 q9_hk.4 q9_hk.5 q9_hk.6 q9_hk.7"
for t in $CHAIN_TOOLS; do steps="$steps q9_$t.1 q9_$t.2 q9_$t.3 q9_$t.4 q9_$t.5"; done
for s in $steps; do
	grep -q "CHAIN: STEP $s DONE" "$WORK/run.log" || {
		echo "  step $s did not run through:"
		grep -E "CHAIN:|TEST: " "$WORK/run.log" | tail -6 | sed 's/^/    /'
		tr -d '\r' < "$WORK/run.log" | tail -14 | sed 's/^/    /'
		echo "TEST RED (work directory: $WORK)"
		exit 1; }
done
# Duration of each tool job on the 68030 (from the timestamps in the log)
for m in q9_hk $(for t in $CHAIN_TOOLS; do echo "q9_$t"; done); do
	b=$(tr -d '\r' < "$WORK/run.log" | sed -n "s/^CHAIN: STEP $m\.1 BEGINS \([0-9]*\)$/\1/p")
	e=$(tr -d '\r' < "$WORK/run.log" | sed -n "s/^CHAIN: STEP $m\.5 DONE \([0-9]*\)$/\1/p")
	[ -n "$b" ] && [ -n "$e" ] && printf '  %-8s on the 68030: %5d s\n' "$m" $((e - b))
done

echo "== 5/6 fetch the results from the image =="
pkill -f "q9.exe.*$IMG" 2>/dev/null
sleep 2
mods="q9_hk"
for t in $CHAIN_TOOLS; do mods="$mods q9_$t"; done
for m in $mods; do
	for x in .i .ir .s68 .r ""; do
		"$Q9_TOOLSHED" copy -r "$IMG,/rc/$m$x" "$WORK/target/$m$x" >/dev/null 2>&1 ||
			echo "  missing on the target: $m$x"
	done
done
echo "  ok"

echo "== 6/6 check =="
fail=0
for m in $mods; do
	line=""
	for x in .i .ir .s68 .r ""; do
		if cmp -s "$HOST/$m$x" "$WORK/target/$m$x"; then
			line="$line ${x:-module}=same"
		else
			line="$line ${x:-module}=DIFF"
			fail=1
		fi
	done
	printf '  %-8s%s\n' "$m" "$line"
done
for t in $CHAIN_TOOLS; do
	if cmp -s "$WORK/gen1_q9_$t" "$WORK/target/q9_$t"; then
		echo "  q9_$t: generation 2 (68030) == generation 1 (host), $(wc -c < "$WORK/gen1_q9_$t" | tr -d ' ') bytes"
	else
		echo "  q9_$t: generation 2 DIFFERS from generation 1"
		fail=1
	fi
done
# The output of the program built on the target (same lines as kette_68k.sh / hello68k.sh)
n=0
for line in "Hello world" "42 -7 0" "puts works" "read 11: Hello File!" \
	"str 11 File! 0 -1 1" "sprintf 42|xy|A|abc" "realloc 1 7" \
	"strcat abcde" "tok 2 three" "strtol 42 -7 255" "memcpy 65 66 46" \
	"fputs no newline!"; do
	if tr -d '\r' < "$WORK/run.log" | grep -qxF "$line"; then
		n=$((n + 1))
	else
		echo "  MISSING in the output of q9_hk: $line"
		fail=1
	fi
done
echo "  $n of 12 samples in the output of q9_hk"
echo
if [ $fail -eq 0 ]; then
	echo "REGABI CHAIN GREEN: the tools translate on the 68030 byte-identically to the host"
	echo "(tools translated on the target: $CHAIN_TOOLS)"
	if [ $KEEP -eq 1 ]; then echo "work directory: $WORK"; else rm -rf "$WORK"; fi
	exit 0
fi
echo "REGABI CHAIN RED (work directory: $WORK)"
exit 1
