#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        kette_68k.sh
#
# Description: Closing the circle: the whole tool chain runs on the 68030. Every tool was shown
#              on the target ONE BY ONE before (qcpp, qcc, qir68k, qr68k, ql68k, each linked
#              against qclib); this run chains them, from the C source to a runnable module,
#              without anything happening on the host in between:
#                preparation (host)  the five tools as target modules, built with the own
#                                    tool chain and linked against qclib
#                step 1 (68030)      qcpp       hello.c    -> hello.i
#                step 2 (68030)      qcc       @hello.i    -> hello.ir
#                step 3 (68030)      qir68k     hello.ir   -> hello.s68
#                step 4 (68030)      qr68k      hello.s68  -> hello.r
#                step 5 (68030)      ql68k      hello.r    -> q9_hk (module)
#                step 6 (68030)      attr q9_hk -e -pe  (the target starts it only then)
#                step 7 (68030)      run q9_hk
#                check (host)        the module built on the target BYTE-IDENTICAL to the one
#                                    built on the host, and sample output lines right
#              THE NAMES MUST BE THE SAME ON BOTH SIDES: with -native qir68k derives the psect
#              name from the output name, ql68k the module name from -O=. Different names
#              always give a difference.
#              Variables: REUSE_DIR  optional directory: tool modules found there are reused,
#                                    otherwise they are built and stored there. Only meant
#                                    for work on the emulator part -- a regular run builds
#                                    everything anew, else it checks an old chain.
#              Exit code: 0 chain ran and module identical, 1 difference or run error,
#              2 setup error, 77 skipped.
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
QR68="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL68="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
INC="$REPO/Q9-DEFS/include"
: "${REUSE_DIR:=}"
for t in "$QCC" "$QCPP" "$QCIR" "$QIR68K" "$QR68" "$QL68"; do
	[ -x "$t" ] || { echo "ERROR: $t missing -- run 'make' first"; exit 2; }
done
[ -f "$LIB/build/q9_start.r" ] && [ -f "$LIB/build/qclib.l" ] ||
	{ echo "ERROR: build/q9_start.r or build/qclib.l missing -- run 'make' first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-chain.XXXXXX)"
mkdir -p "$WORK/host" "$WORK/target" "$WORK/mod"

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
# Function:    build_module
# Description: Build one tool as a target module with the own tool chain, linked against qclib.
#              The module name comes from the output name and must be the one the session
#              calls. _Q9OS is predefined by qcpp; it sets the buffer sizes of qr68k and ql68k
#              to target size, else every zeroed buffer would be a kilobyte of module.
# Parameter:   name                                  module name
#              source                                C source of the tool
#              stack                                 stack size (for example 512K)
# Return:      0; dies on errors
#-------------------------------------------------------------------------------------------------
build_module() {
	local name="$1" src="$2" stack="$3"
	(cd "$REPO/Q9-QCC" && "$QCC" --largedata --stack "$stack" --tmpdir "$WORK/tmp_$name" \
		-o "$WORK/mod/$name" "$src") > "$WORK/mod/$name.log" 2>&1 ||
		{ grep -v peephole "$WORK/mod/$name.log" | head -6 | sed 's/^/    /'; die "$name: qcc -o failed"; }
	printf '  %-8s %9s bytes\n' "$name" "$(wc -c < "$WORK/mod/$name" | tr -d ' ')"
}

MODULES="q9_qcpp q9_qcc q9_qccb q9_qr68 q9_ql68"
reuse=0
if [ -n "$REUSE_DIR" ]; then
	reuse=1
	for m in $MODULES; do [ -f "$REUSE_DIR/$m" ] || reuse=0; done
fi
if [ "$reuse" -eq 1 ]; then
	echo "== 1/6 tool modules from $REUSE_DIR (REUSE_DIR) =="
	for m in $MODULES; do
		cp "$REUSE_DIR/$m" "$WORK/mod/" || die "cannot copy $m from REUSE_DIR"
		printf '  %-8s %9s bytes\n' "$m" "$(wc -c < "$WORK/mod/$m" | tr -d ' ')"
	done
else
	echo "== 1/6 the five tools as target modules (own tool chain) =="
	build_module q9_qcpp "$REPO/Q9-FRONTEND-C/q9-qcpp/src/qcpp.c" 512K
	build_module q9_qcc "$REPO/Q9-FRONTEND-C/q9-qcir/data/qcc_p.c" 1024K
	build_module q9_qccb "$REPO/Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp" 64K
	build_module q9_qr68 "$REPO/Q9-BACKEND-68K/q9-qr68k/src/qr68.c" 512K
	build_module q9_ql68 "$REPO/Q9-BACKEND-68K/q9-ql68k/src/ql68.c" 512K
	if [ -n "$REUSE_DIR" ]; then
		mkdir -p "$REUSE_DIR" && for m in $MODULES; do cp "$WORK/mod/$m" "$REUSE_DIR/"; done
	fi
fi

echo "== 2/6 the same job on the host, for comparison =="
# THE SAME NAMES as on the target: hello.i, hello.ir, hello.s68, hello.r, q9_hk.
cp "$LIB/tests/target/hello.c" "$LIB/build/q9_start.r" "$LIB/build/qclib.l" "$WORK/host/"
(cd "$WORK/host" &&
	"$QCPP" -I"$INC" hello.c hello.i &&
	"$QCIR" "@hello.i" > hello.ir 2> hello.err &&
	[ "$(tail -1 hello.ir)" = OK ] &&
	"$QIR68K" hello.ir hello.s68 -native -largedata -remotedata >/dev/null &&
	"$QR68" hello.s68 -o=hello.r >/dev/null &&
	"$QL68" -a q9_start.r hello.r -l=qclib.l -M=8K -O=q9_hk > link.log 2>&1
) || die "host run failed"
[ -f "$WORK/host/q9_hk" ] || die "host run wrote no module"
echo "  hello.i $(wc -c < "$WORK/host/hello.i" | tr -d ' ')  hello.ir $(wc -c < "$WORK/host/hello.ir" | tr -d ' ')  hello.s68 $(wc -c < "$WORK/host/hello.s68" | tr -d ' ')  hello.r $(wc -c < "$WORK/host/hello.r" | tr -d ' ')  module $(wc -c < "$WORK/host/q9_hk" | tr -d ' ')"

echo "== 3/6 put tools and inputs into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
for m in $MODULES; do
	q9_image_put "$WORK/img.hda" "$WORK/mod/$m" "/CMDS/$m" || die "ToolShed copy of $m failed"
done
# All inputs go RAW into a directory of their own: "copy -l" writes target line ends ($0d),
# and the fgets of qclib splits at $0a (src/file.c). The headers must go into the image too:
# qcpp resolves <stdio.h> & co through -I, and the final comparison is byte by byte, so both
# sides must see THE SAME headers.
"$Q9_TOOLSHED" makdir "$WORK/img.hda,/q9chain" >/dev/null 2>&1 || die "makdir /q9chain failed"
"$Q9_TOOLSHED" makdir "$WORK/img.hda,/q9chain/include" >/dev/null 2>&1 || die "makdir include failed"
for f in hello.c q9_start.r qclib.l; do
	"$Q9_TOOLSHED" copy -r "$WORK/host/$f" "$WORK/img.hda,/q9chain/$f" >/dev/null 2>&1 || die "copy $f failed"
done
for h in "$INC"/*.h; do
	"$Q9_TOOLSHED" copy -r "$h" "$WORK/img.hda,/q9chain/include/$(basename "$h")" >/dev/null 2>&1 ||
		die "copy $(basename "$h") failed"
done
echo "  ok"

echo "== 4/6 in the emulator: five build steps, attribute, run =="
# Each step on its own, and after each one wait for the prompt. The markers are in the log so
# that an abort names the STEP and not only "something went wrong".
cat > "$WORK/body.exp" <<'EOF'
proc step {nr cmd} {
	global prompt
	send_log "\nCHAIN: STEP $nr BEGINS\n"
	send -s "$cmd\r"
	expect {
		-re {cannot execute binary file} {
			send_log "\nTEST: STEP $nr MODULE NOT STARTED (data size beyond the free RAM?)\n"; exit 1 }
		-re $prompt          { send_log "\nCHAIN: STEP $nr DONE\n" }
		-re {PMMU}           { send_log "\nTEST: STEP $nr PMMU\n"; exit 1 }
		-re {Stack Overflow} { send_log "\nTEST: STEP $nr STACK OVERFLOW\n"; exit 1 }
		eof                  { send_log "\nTEST: STEP $nr EMULATOR GONE\n"; exit 1 }
		timeout              { send_log "\nTEST: STEP $nr TIMEOUT\n"; exit 1 }
	}
}
set timeout 1800
send -s "chd /dd/q9chain\r"
expect -re $prompt
step 1 "/dd/CMDS/q9_qcpp -I/dd/q9chain/include hello.c hello.i"
step 2 "/dd/CMDS/q9_qcc @hello.i >hello.ir"
step 3 "/dd/CMDS/q9_qccb hello.ir hello.s68 -native -largedata -remotedata"
step 4 "/dd/CMDS/q9_qr68 hello.s68 -o=hello.r"
step 5 "/dd/CMDS/q9_ql68 -a q9_start.r hello.r -l=qclib.l -M=8K -O=q9_hk"
# A freshly written module has owner read/write only -- the target does not start it like
# that. "attr <file> -e -pe" sets the execute permissions (a leading n removes one).
step 6 "attr q9_hk -e -pe"
# Call it WITH A PATH: the shell looks for commands in the EXECUTION directory (/dd/CMDS), not
# in the data directory -- without a slash it says "command not found", which tells nothing
# about the module.
step 7 "/dd/q9chain/q9_hk"
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 1800
[ -f "$WORK/run.log" ] || die "no emulator log"
for n in 1 2 3 4 5 6 7; do
	grep -q "CHAIN: STEP $n DONE" "$WORK/run.log" || {
		echo "  step $n did not run through:"
		grep -E "CHAIN:|TEST: " "$WORK/run.log" | sed 's/^/    /'
		tr -d '\r' < "$WORK/run.log" | tail -14 | sed 's/^/    /'
		echo "  (log: $WORK/run.log)"
		exit 1; }
done
echo "  all seven steps ran through"

echo "== 5/6 fetch the module built on the target =="
"$Q9_TOOLSHED" copy -r "$WORK/img.hda,/q9chain/q9_hk" "$WORK/target/q9_hk" >/dev/null 2>&1 ||
	{ echo "  no module was built on the target (log: $WORK/run.log)"; exit 1; }
echo "  $(wc -c < "$WORK/target/q9_hk" | tr -d ' ') bytes"

echo "== 6/6 check =="
fail=0
if cmp -s "$WORK/host/q9_hk" "$WORK/target/q9_hk"; then
	echo "  module BYTE-IDENTICAL to the host run"
else
	echo "  module DIFFERS (host $(wc -c < "$WORK/host/q9_hk" | tr -d ' '), target $(wc -c < "$WORK/target/q9_hk" | tr -d ' ') bytes)"
	cmp "$WORK/host/q9_hk" "$WORK/target/q9_hk" | head -2 | sed 's/^/    /'
	fail=1
fi
# And the output of the program built on the target -- the expected lines are the same as in
# tests/hello68k.sh, i.e. taken from the comparison with the reference C library.
n=0
for line in "Hello world" "42 -7 0" "puts works" "read 11: Hello File!" \
	"str 11 File! 0 -1 1" "sprintf 42|xy|A|abc" "realloc 1 7" \
	"strcat abcde" "tok 2 three" "strtol 42 -7 255" "memcpy 65 66 46" \
	"fputs no newline!"; do
	if tr -d '\r' < "$WORK/run.log" | grep -qxF "$line"; then
		n=$((n + 1))
	else
		echo "  MISSING in the output: $line"
		fail=1
	fi
done
echo "  $n of 12 samples in the output"
echo
if [ $fail -eq 0 ]; then
	echo "THE CHAIN RUNS ON THE TARGET: qcpp, qcc, qir68k, qr68k and ql68k built a module from"
	echo "hello.c on the 68030 that runs there -- byte-identical to what the host builds from"
	echo "the same source."
	rm -rf "$WORK"
else
	echo "FAILED (work directory: $WORK)"
fi
exit $fail
