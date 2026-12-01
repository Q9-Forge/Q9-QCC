#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        usetest.sh
#
# Description: Reference test of "use" (include). Both sides need the same directory tree and -u=
#              options. Also checks the search rule: "use file" and "use "file"" search the
#              working directory, "use <file>" only the -u= directories.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-03| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QR68="$PWD/build/qr68k"
TOOLS="$PWD/tools"
[ -x "$QR68" ] || { echo "ERROR: build/qr68k missing -- run 'make' first"; exit 2; }
q9_need_ref

TMP="$(mktemp -d /tmp/qr68-use.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$TMP/inc"
cat > "$TMP/sameplace.a" <<'EOF'
VALUE    equ     $20
table:   dc.l    VALUE,VALUE*2
EOF
cat > "$TMP/inc/deep.a" <<'EOF'
* An included file that includes another file itself.
         use     sameplace.a
SECOND   equ     VALUE+1
EOF
cat > "$TMP/main.a" <<'EOF'
         psect   usetest,0,0,1,0,0
         use     <deep.a>
         use     "empty.a"
start:   move.l  #VALUE,d0
         move.l  #SECOND,d1
         lea     table(pc),a0
         bsr     elsewhere
         rts
         use     elsewhere.a
         ends
EOF
cat > "$TMP/empty.a" <<'EOF'
* A comment only -- an empty file must not disturb the include stack.
EOF
cat > "$TMP/elsewhere.a" <<'EOF'
elsewhere: moveq  #1,d0
         rts
EOF

q9_ref_run "$TMP" "$Q9_REF_ASM" "main.a -o=main.r -l -u=inc" > "$TMP/main.lst" 2>&1
tr -d '\r' < "$TMP/main.lst" > "$TMP/main.lst2" && mv "$TMP/main.lst2" "$TMP/main.lst"
if grep -q "^\*\*\* error" "$TMP/main.lst" || [ ! -f "$TMP/main.r" ]; then
	echo "ERROR: the reference assembler does not accept the probe:"
	sed 's/^/    /' "$TMP/main.lst" | head -12
	exit 2
fi

stamp="$(q9_rof_stamp "$TMP/main.r")"

echo "=== use: reference test ==="
if ! (cd "$TMP" && "$QR68" "-fdate=$stamp" -u=inc main.a main.q) > "$TMP/msg" 2>&1; then
	echo "  qr68k aborts:"
	sed 's/^/    /' "$TMP/msg" | head -5
	exit 1
fi
python3 "$TOOLS/rofcmp.py" "use:$TMP/main.r:$TMP/main.q"
