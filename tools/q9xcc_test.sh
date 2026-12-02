#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        q9xcc_test.sh
#
# Description: Tests the path conversion and the command line of q9xcc without starting Wine (it
#              runs q9xcc with Q9XCC_DRYRUN=1).
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-02| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------

here=$(cd "$(dirname "$0")" && pwd)
q9xcc="$here/q9xcc"

#-------------------------------------------------------------------------------------------------
# Function:    fail
# Description: Report a failed check and stop.
# Parameter:   $1                                      message
# Return:      does not return
#-------------------------------------------------------------------------------------------------
fail() { echo "q9xcc test FAILED: $1" >&2; exit 1; }

export Q9_LOCAL_ENV=/nonexistent
export Q9XCC_DRYRUN=1 WINE=/opt/wine/bin/wine WINE_ARCH=
unset EXT_ROOT EXT_DRIVE EXT_CC WINEPREFIX

# no compiler configured: error
"$q9xcc" dir.c 2>/dev/null && fail "ran without EXT_CC"

export EXT_ROOT=/mwos EXT_DRIVE=M EXT_CC=/mwos/DOS/BIN/xcc.exe
out=$("$q9xcc" -v=/mwos/OS9/SRC/DEFS -l=/mwos/OS9/68000/LIB/unix.l -f=/tmp/out/Qdir -DX=1 -O \
      dir.c sub/x.c "with blank.c") || fail "dry run failed"

expect() {
    printf '%s\n' "$out" | grep -F -q -- "$1" || fail "missing in the command line: $1"
}
expect "/opt/wine/bin/wine"
expect "cmd"
expect "/c"
expect 'set PATH=M:\DOS\BIN;%PATH% && M:\DOS\BIN\xcc.exe'
expect '-v=M:\OS9\SRC\DEFS'
expect '-l=M:\OS9\68000\LIB\unix.l'
expect '-f=Z:\tmp\out\Qdir'
expect ' -DX=1 -O dir.c sub\x.c "with blank.c"'

# direct mode (Windows): nothing is converted
direct=$(Q9XCC_DIRECT=1 EXT_CC='C:\x\xcc.exe' "$q9xcc" -v=/a/b dir.c) || fail "direct mode failed"
printf '%s\n' "$direct" | grep -F -x -q -- 'C:\x\xcc.exe' || fail "direct: program changed"
printf '%s\n' "$direct" | grep -F -x -q -- '-v=/a/b' || fail "direct: argument converted"

echo "q9xcc test: OK"

