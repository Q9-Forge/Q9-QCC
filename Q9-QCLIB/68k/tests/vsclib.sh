#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        vsclib.sh
#
# Description: Reference comparison of the C library: tests/target/hello.c is linked twice, once
#              against qclib with the own linker and once against the reference C library with
#              the reference linker. Both modules run in the same emulator session, and their
#              outputs must be identical character by character. Byte identity of the modules
#              is no criterion (the reference library comes without sources, so there is no
#              common input); what counts is the BEHAVIOR on the target. The expected lines of
#              tests/hello68k.sh are taken from this comparison.
#              Exit code: 0 identical output, 1 difference or run error, 2 setup error,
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
q9_need_ref Q9_REF_CLIBS

WORK="$(mktemp -d /tmp/qclib-vs.XXXXXX)"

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

echo "== 1/4 link two modules =="
(cd "$REPO/Q9-QCC" && "$QCC" -c -o "$WORK/hello.r" "$LIB/tests/target/hello.c") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -c failed"; }
cp "$LIB/build/q9_start.r" "$LIB/build/qclib.l" "$WORK/"
# a) against qclib, with the own linker
"$QL68" -a "$WORK/q9_start.r" "$WORK/hello.r" -l="$WORK/qclib.l" \
	-M=8K "-O=$WORK/q9_hq" > "$WORK/link_q.log" 2>&1
[ -f "$WORK/q9_hq" ] || { sed 's/^/    /' "$WORK/link_q.log" | head -6; die "ql68k failed"; }
# b) against the reference C library; its archive format is read only by the reference linker.
#    Q9_REF_CLIBS lists the libraries (Windows paths) in link order.
libs=""
for l in $Q9_REF_CLIBS; do
	libs="$libs -l=$l"
done
q9_ref_run "$WORK" "$Q9_REF_LINK" "-a q9_start.r hello.r$libs -M=8K -o=q9_hc" > "$WORK/link_c.log" 2>&1
[ -f "$WORK/q9_hc" ] || { sed 's/^/    /' "$WORK/link_c.log" | head -6; die "reference link failed"; }
echo "  qclib: $(wc -c < "$WORK/q9_hq" | tr -d ' ') bytes, reference: $(wc -c < "$WORK/q9_hc" | tr -d ' ') bytes"

echo "== 2/4 put both into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
for m in q9_hq q9_hc; do
	q9_image_put "$WORK/img.hda" "$WORK/$m" "/CMDS/$m" || die "ToolShed copy $m failed"
done
echo "  ok"

echo "== 3/4 run both in the same session =="
# Wait for the program's end marker, not for the prompt (see hello68k.sh): a prompt left in the
# buffer matches at once.
cat > "$WORK/body.exp" <<'EOF'
foreach {mark module} {QMARK q9_hq CMARK q9_hc EMARK -} {
	send -s "echo $mark\r"
	if {$module ne "-"} {
		expect -re $prompt
		send -s "/dd/CMDS/$module\r"
		expect {
			-re {hello done}     { }
			-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
			-re {PMMU}           { send_log "\nTEST: PMMU\n" }
			eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
			timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
		}
	}
	expect {
		-re $prompt          { }
		-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
		-re {PMMU}           { send_log "\nTEST: PMMU\n" }
		timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
	}
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp"
[ -f "$WORK/run.log" ] || die "no emulator log"
echo "  ok"

echo "== 4/4 compare the outputs =="

#-------------------------------------------------------------------------------------------------
# Function:    cut_between
# Description: Print the session log between two marker lines, without echo lines and prompts.
# Parameter:   from                                  first marker
#              to                                    second marker
# Return:      prints the lines
#-------------------------------------------------------------------------------------------------
cut_between() {
	tr -d '\r' < "$WORK/run.log" |
		sed -n "/^$1\$/,/^$2\$/p" |
		grep -vE "^($1|$2)\$" |
		grep -vE 'MARK|^\$ ?$|q9_h[qc]' |
		sed 's/^[$#] *//'
}
cut_between QMARK CMARK > "$WORK/out_q.txt"
cut_between CMARK EMARK > "$WORK/out_c.txt"

if grep -q "TEST: " "$WORK/run.log"; then
	echo "  aborted in the emulator:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	echo "  (log: $WORK/run.log)"
	exit 1
fi
if [ ! -s "$WORK/out_q.txt" ] || [ ! -s "$WORK/out_c.txt" ]; then
	echo "  ERROR: one of the two outputs is empty -- did the module run?"
	echo "  (log: $WORK/run.log)"
	exit 1
fi
echo "  qclib:";     sed 's/^/      /' "$WORK/out_q.txt"
echo "  reference:"; sed 's/^/      /' "$WORK/out_c.txt"
echo
if diff -u "$WORK/out_c.txt" "$WORK/out_q.txt" > "$WORK/diff.txt"; then
	echo "  *** IDENTICAL -- qclib behaves like the reference C library ***"
	rm -rf "$WORK"
	exit 0
fi
echo "  DIFFERENCE (- reference, + qclib):"
sed 's/^/      /' "$WORK/diff.txt" | head -20
echo "  (log: $WORK/run.log)"
exit 1
