#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        remotetest.sh
#
# Description: Reference test of remote data ("vsect remote"), byte for byte. Non-remote data is
#              addressed through d16(a6) and limited to 64 KB (tests/datalimit.sh); remote data
#              lies after the initialized data and does not count against that limit. Checked:
#              order (non-remote uninitialized, initialized, remote), the data size includes all
#              three, "end" is the end of the whole area, the jump table stays at the end of the
#              initialized data.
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

cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$PWD"
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QR68="${QR68:-$REPO/../q9-qr68k/build/qr68k}"
QL68="${QL68:-$REPO/build/ql68k}"

die() { echo "ERROR: $*" >&2; exit 2; }
[ -x "$QR68" ] || die "qr68k missing: $QR68"
[ -x "$QL68" ] || die "ql68k missing: $QL68"
q9_need_ref

WORK="$(mktemp -d /tmp/ql68-remote.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/l" "$WORK/q"

same=0; diff=0

# case <name>, source on stdin
case_() {
	nm=$1
	cat > "$WORK/$nm.a"
	"$QR68" "$WORK/$nm.a" "-o=$WORK/$nm.r" >/dev/null 2>&1 || die "qr68k ($nm)"
	rm -f "$WORK/l/out" "$WORK/q/out"
	# Same base name in different directories: the module name comes from the output name.
	q9_ref_run "$WORK" "$Q9_REF_LINK" "$(q9_winpath "$WORK/$nm.r") -O=$(q9_winpath "$WORK/l/out")" \
		> "$WORK/l68_$nm.log" 2>&1
	"$QL68" "$WORK/$nm.r" "-O=$WORK/q/out" > "$WORK/ql68_$nm.log" 2>&1
	lhas=no; [ -f "$WORK/l/out" ] && lhas=yes
	qhas=no; [ -f "$WORK/q/out" ] && qhas=yes
	if [ "$lhas" != "$qhas" ]; then
		printf '  %-14s DIFFERENT: reference module=%s, ql68k module=%s\n' "$nm" "$lhas" "$qhas"
		sed 's/^/        /' "$WORK/l68_$nm.log" "$WORK/ql68_$nm.log" | head -4
		diff=$((diff + 1)); return
	fi
	if [ "$lhas" = no ]; then
		printf '  %-14s both abort (%s)\n' "$nm" \
			"$(sed -n 's/.*fatal - //p' "$WORK/l68_$nm.log" | head -1)"
		same=$((same + 1)); return
	fi
	if cmp -s "$WORK/l/out" "$WORK/q/out"; then
		printf '  %-14s BYTE-IDENTICAL (%s bytes, data size %s)\n' "$nm" \
			"$(wc -c < "$WORK/q/out" | tr -d ' ')" \
			"$(python3 -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(struct.unpack(">I", d[0x38:0x3c])[0])' "$WORK/q/out")"
		same=$((same + 1))
	else
		printf '  %-14s DIFFERENT module bytes\n' "$nm"
		cmp "$WORK/l/out" "$WORK/q/out" | head -1 | sed 's/^/        /'
		python3 - "$WORK/l/out" "$WORK/q/out" <<'PYEOF'
import struct, sys
for f in sys.argv[1:]:
    d = open(f, "rb").read()
    u = lambda o: struct.unpack(">I", d[o:o+4])[0]
    print("        %-22s %5d bytes  data size %7d  idata offset %6d"
          % (f, len(d), u(0x38), u(u(0x40))))
PYEOF
		diff=$((diff + 1))
	fi
}

echo "=== one remote block beyond the 64 KB limit (impossible without remote) ==="
case_ remote_only <<'EOF'
         psect   prf,(1<<8)!1,($80<<8)!1,1,256,start
start:
         movea.l #rblk,a0
         adda.l  a6,a0
         move.l  #7,(a0)
         moveq   #0,d0
         rts
         vsect remote
rblk:    ds.b    70000
         ends
         ends
EOF

echo "=== mixed: non-remote, initialized, remote ==="
case_ mixed <<'EOF'
         psect   prg,(1<<8)!1,($80<<8)!1,1,256,start
start:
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

echo "=== end/_enddata with remote data ==="
case_ with_end <<'EOF'
         psect   pre,(1<<8)!1,($80<<8)!1,1,256,start
start:
         movea.l #end,a0
         adda.l  a6,a0
         movea.l #rblk,a1
         adda.l  a6,a1
         moveq   #0,d0
         rts
         vsect
iblk:    dc.l    $11223344
         ends
         vsect remote
rblk:    ds.b    8000
         ends
         ends
EOF

echo "=== the normal case must NOT have changed ==="
case_ without_remote <<'EOF'
         psect   prn,(1<<8)!1,($80<<8)!1,1,256,start
start:
         movea.l #blk,a0
         adda.l  a6,a0
         movea.l #iblk,a1
         adda.l  a6,a1
         moveq   #0,d0
         rts
         vsect
iblk:    dc.l    $11223344
         ends
         vsect
blk:     ds.b    8000
         ends
         ends
EOF

echo
echo "  $same equal, $diff different"
[ "$diff" -eq 0 ]
