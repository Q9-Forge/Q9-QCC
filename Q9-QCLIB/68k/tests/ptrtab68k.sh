#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        ptrtab68k.sh
#
# Description: Pointer table with string literals (char *tab[] = {"a","b"}) on a real 68030.
#              That is the only check that counts: the addresses in such a table are only known
#              at LOAD time -- the target system's F$Fork relocates them to the actual load
#              address through the M$IRefs list. Whether the module is built right shows neither
#              in the IR nor in the assembler output, only in the program finding its strings.
#              The probe is generated inline, compiled with the own tool chain
#              (qcc --largedata), the IRefs of the module are checked, and it runs in the
#              Q9-Flux emulator on a copy of the system image; five expected lines must appear
#              as whole lines in the session log.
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
# 26-09-15| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
# 26-12-06| 0.21| QCC_LIBDIR = repository build (qcc linked the staged SDK library)        | ada
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$(cd ../.. && pwd)"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
QCC="$REPO/Q9-QCC/build/qcc"
# qcc links the repository build of qclib, also when Q9SDK selects an installed SDK
export QCC_LIBDIR="$PWD/build"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-ptrtab68k.XXXXXX)"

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

cat > "$WORK/ptrtab.c" <<'EOF'
/* pointer tables with string literals, a single pointer and an int table */
extern int printf(char*, ...);
char *names[3] = {"one", "two", "three"};
char *shorts[] = {"a", "bb"};
char *single = "solo";
int numbers[3] = {10, 20, 30};
int main()
{
	char *p;
	int i;
	i = 0;
	while (i < 3) {
		p = names[i];
		printf("n %d %s %d\n", i, p, numbers[i]);
		i = i + 1;
	}
	p = shorts[1];
	printf("k %s\n", p);
	p = single;
	printf("e %s\n", p);
	printf("ptrtab done\n");
	return 0;
}
EOF

# qcc gets a private intermediate directory: its default build/qcc-tmp is shared, and parallel
# test runs would overwrite each other's files there.
echo "== 1/5 compile and link (own tool chain) =="
(cd "$REPO/Q9-QCC" && "$QCC" --tmpdir "$WORK/qcc" -S --largedata -o "$WORK/ptrtab.s68" "$WORK/ptrtab.c") > "$WORK/asm.log" 2>&1 ||
	{ grep -v peephole "$WORK/asm.log" | head -5 | sed 's/^/    /'; die "qcc -S failed"; }
grep -q 'vsect' "$WORK/ptrtab.s68" || die "no vsect in the assembler output -- the table would be in the psect"
(cd "$REPO/Q9-QCC" && "$QCC" --tmpdir "$WORK/qcc" --largedata -o "$WORK/q9_ptrtab" "$WORK/ptrtab.c") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_ptrtab" | tr -d ' ') bytes)"

echo "== 2/5 check the IRefs in the module =="
python3 - "$WORK/q9_ptrtab" <<'EOF' || die "IRefs"
import sys
d = open(sys.argv[1], 'rb').read()
irefs = int.from_bytes(d[0x44:0x48], 'big')
idata = int.from_bytes(d[0x40:0x44], 'big')
if irefs == 0:
    print("  ERROR: M$IRefs is 0 -- the loader relocates nothing"); sys.exit(1)
n = int.from_bytes(d[irefs+2:irefs+4], 'big')
print("  ok (M$IData=$%x, M$IRefs=$%x, %d pointers registered)" % (idata, irefs, n))
if n < 3:
    print("  ERROR: fewer than three pointers registered"); sys.exit(1)
EOF

echo "== 3/5 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_ptrtab" /CMDS/q9_ptrtab || die "ToolShed copy failed"
echo "  ok"

echo "== 4/5 run it in the emulator =="
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_ptrtab\r"
expect {
	-re {ptrtab done}    { }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 240
[ -f "$WORK/run.log" ] || die "no emulator log"
echo "  ok"

echo "== 5/5 check the output =="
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

check_line "n 0 one 10"
check_line "n 1 two 20"
check_line "n 2 three 30"
check_line "k bb"
check_line "e solo"
if grep -q "TEST: " "$WORK/run.log"; then
	echo "  aborted in the emulator:"
	grep "TEST: " "$WORK/run.log" | sed 's/^/    /'
	bad=$((bad + 1))
fi
echo
echo "  $ok of 5 lines correct"
if [ "$bad" -eq 0 ]; then
	echo "pointer table runs on the 68030 -- the addresses are relocated correctly"
	rm -rf "$WORK"
	exit 0
fi
echo "  (log: $WORK/run.log)"
exit 1
