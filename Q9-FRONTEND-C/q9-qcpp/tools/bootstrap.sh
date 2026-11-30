#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        bootstrap.sh
#
# Description: Bootstrap chain with the project's own tools only: qcpp with the headers in
#              q9-qcpp/include preprocesses the generated frontend qcc_p.c, and QCC (qcir)
#              translates the result into IR. No external compiler, no Python stage.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-02| 0.10| Initial version                                                            | afoe
# 26-11-29| 0.20| Header layout as in all files, comments in English; comparison with the  | cla
#         |     | former external bootstrap path removed                                   |
#---------+-----+--------------------------------------------------------------------------+------
#
# The own headers make the former preparation stage unnecessary: the system
# header preamble, the stderr spelling of foreign headers and host-specific
# builtins no longer occur, qcpp inserts no blanks around "." and the parser
# generator emits "(void)0", which matches QCC's voidCastStmt.
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"   # .../Q9-FRONTEND-C/q9-qcpp
QCC="$(cd "$REPO/.." && pwd)"                             # .../Q9-FRONTEND-C
cd "$QCC"

SRC="$QCC/q9-qcir/data/qcc_p.c"
OUT="$REPO/build/qcc_p.q9.c"
IR="$REPO/build/qcc_p.q9.ir"
ERR="$REPO/build/qcc_p.q9.err"

[ -x "$REPO/build/qcpp" ] || { echo "ERROR: qcpp missing (make)"; exit 2; }
[ -x q9-qcir/build/qcir ] || { echo "ERROR: q9-qcir/build/qcir missing"; exit 2; }
mkdir -p "$REPO/build"

echo "== 1/2 preprocess (qcpp + own headers) =="
"$REPO/build/qcpp" -I"$REPO/include" "$SRC" "$OUT"
echo "  $OUT ($(wc -c < "$OUT" | tr -d ' ') bytes)"

echo "== 2/2 QCC translates the result =="
if ! ./q9-qcir/build/qcir "@$OUT" > "$IR" 2> "$ERR"; then
	echo "FAILED -- diagnostics:"
	head -20 "$ERR"
	exit 1
fi
last="$(tail -1 "$IR")"
msgs="$(wc -l < "$ERR" | tr -d ' ')"
echo "  $(wc -l < "$IR" | tr -d ' ') IR lines, final word $last, $msgs diagnostics"
[ "$last" = OK ] || { echo "ERROR: final word is not OK"; exit 1; }
[ "$msgs" = 0 ] || { echo "ERROR: there were diagnostics"; head -20 "$ERR"; exit 1; }
echo "OK"
