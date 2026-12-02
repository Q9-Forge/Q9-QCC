#!/usr/bin/env bash
###############################################################################
# File:        ctime_host.sh
# Description: Compares qclib's calendar functions (../common/time.c, src/extra_ctime.c) with
#              the host C library: gmtime, mktime, asctime, strftime over
#              key dates and a 130-year sweep. Runs on the host only.
# Owner:       afoe, cla
# Version:     1.1
# Date:        2026-11-15
#
# Edition History:
#   Ed  Date        By    Comment
#   1   2026-11-15  cla   Created (plan K2).
#   2   2026-12-02  cla   Conversions from ../common/time.c.
#
# Note:    qclib casts frame cells (int) to pointers; on a 64-bit host the
#          test compiles with -Dint=long so the casts keep all bits.
# Exit:    0 identical, 1 different.
###############################################################################
set -u
cd "$(dirname "${BASH_SOURCE[0]}")/.."
W=$(mktemp -d "${TMPDIR:-/tmp}/ctime_host.XXXXXX")
trap 'rm -rf "$W"' EXIT
cc -w -Dint=long -I../../Q9-FRONTEND-C/q9-qcpp/include -Isrc -o "$W/ours" tests/ctime_ours.c || exit 1
cc -w -o "$W/ref" tests/ctime_ref.c || exit 1
"$W/ours" > "$W/ours.txt"; "$W/ref" > "$W/ref.txt"
if cmp -s "$W/ours.txt" "$W/ref.txt"; then
    echo "ctime_host: identisch ($(wc -l < "$W/ours.txt" | tr -d ' ') Zeilen)"
    exit 0
fi
diff "$W/ours.txt" "$W/ref.txt" | head -20
echo "ctime_host: VERSCHIEDEN"
exit 1
