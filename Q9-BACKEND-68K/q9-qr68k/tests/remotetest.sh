#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        remotetest.sh
#
# Description: Reference test of "vsect remote", byte for byte. A normal vsect is addressed
#              through d16(a6) and must fit in 64 KB; remote data lies after the initialized data
#              and is not counted against that limit, which lets the zeroed globals of QCC pass
#              the linker. The last case deliberately has no remote data and must stay
#              unchanged.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-07| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

F="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck disable=SC1091
. "$F/../../tools/target_env.sh"
[ -x "$F/build/qr68k" ] || { echo "ERROR: build/qr68k missing -- run 'make' first"; exit 2; }
q9_need_ref
W="$(mktemp -d /tmp/remote-diff.XXXXXX)"
trap 'rm -rf "$W"' EXIT
cd "$W"

same=0; diff=0

# case <name>, source on stdin
case_() {
	nm=$1
	cat > "$nm.a"
	q9_ref_run "$W" "$Q9_REF_ASM" "$nm.a -o=r_$nm.r" > "r68_$nm.log" 2>&1
	if [ ! -f "r_$nm.r" ]; then
		printf '  %-12s the reference assembler fails itself: %s\n' "$nm" "$(head -2 "r68_$nm.log" | tr '\n' ' ')"
		return
	fi
	# Take over the reference timestamp so only the content is compared.
	st="$(q9_rof_stamp "r_$nm.r")"
	"$F/build/qr68k" "$nm.a" "-o=q_$nm.r" "-fdate=$st" > "qr68_$nm.log" 2>&1
	if [ ! -f "q_$nm.r" ]; then
		printf '  %-12s qr68k: %s\n' "$nm" "$(head -2 "qr68_$nm.log" | tr '\n' ' ')"
		diff=$((diff+1)); return
	fi
	if python3 "$F/tools/rofcmp.py" "$nm:r_$nm.r:q_$nm.r" >/dev/null 2>&1; then
		printf '  %-12s BYTE-IDENTICAL (%s bytes)\n' "$nm" "$(wc -c < "q_$nm.r" | tr -d ' ')"
		same=$((same+1))
	else
		printf '  %-12s DIFFERENT\n' "$nm"
		python3 "$F/tools/rofcmp.py" "$nm:r_$nm.r:q_$nm.r" 2>&1 | head -6 | sed 's/^/      /'
		python3 - "r_$nm.r" "q_$nm.r" <<'PYEOF'
import struct, sys
for f in sys.argv[1:]:
    d = open(f, "rb").read()
    u = lambda o: struct.unpack(">I", d[o:o+4])[0]
    print("      %-10s statstorage %6d  idatsiz %5d  remotestatsiz %6d" % (f, u(0x14), u(0x18), u(0x2c)))
PYEOF
		diff=$((diff+1))
	fi
}

echo "=== remote block only ==="
case_ remote_only <<'EOF'
         psect   pr1,0,0,0,0,0
f:
         moveq   #0,d0
         rts
         vsect remote
rblk:    ds.b    70000
         ends
         ends
EOF

echo "=== mixed: non-remote, initialized, remote ==="
case_ mixed <<'EOF'
         psect   pr2,0,0,0,0,0
f:
         movea.l #blk,a0
         adda.l  a6,a0
         movea.l #rblk,a1
         adda.l  a6,a1
         movea.l #iblk,a2
         adda.l  a6,a2
         moveq   #0,d0
         rts
         vsect
iblk:    dc.l    $11223344,$55667788
         ends
         vsect
blk:     ds.b    8000
         ends
         vsect remote
rblk:    ds.b    70000
         ends
         ends
EOF

echo "=== remote with align and several labels ==="
case_ several <<'EOF'
         psect   pr3,0,0,0,0,0
f:
         movea.l #r1,a0
         adda.l  a6,a0
         movea.l #r3,a1
         adda.l  a6,a1
         moveq   #0,d0
         rts
         vsect remote
r1:      ds.b    3
r2:      ds.w    1
         align   16
r3:      ds.l    100
         ends
         ends
EOF

echo "=== without remote (must NOT have changed) ==="
case_ without <<'EOF'
         psect   pr4,0,0,0,0,0
f:
         movea.l #blk,a0
         adda.l  a6,a0
         moveq   #0,d0
         rts
         vsect
blk:     ds.b    8000
         ends
         ends
EOF

echo
echo "  $same equal, $diff different"
[ "$diff" -eq 0 ]
