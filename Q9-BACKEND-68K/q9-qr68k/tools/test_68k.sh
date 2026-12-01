#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        test_68k.sh
#
# Description: Target run: qr68k assembles on the 68030 of the Q9-Flux emulator and must produce
#              the same bytes as the host build.
#                1  tools/build_native.sh builds the module (qr68k assembles itself)
#                2  copy of the system image gets the module in /CMDS and tests/insn.a in /dd
#                3  emulator runs q9_qr68 -v /dd/insn.a /dd/insn.r (tests/run_68k.exp)
#                4  /dd/insn.r is compared with the host run of the same source
#              Exit code: 0 byte-identical, 1 difference or error, 2 setup error, 77 skipped.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-02| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck disable=SC1091
. "$REPO/../../tools/target_env.sh"
q9_need_target
[ -n "${Q9_ROM_IMAGE:-}" ] && [ -f "$Q9_ROM_IMAGE" ] || q9_skip "ROM image not found (Q9_ROM_IMAGE)"
: "${SOURCE:=$REPO/tests/insn.a}"
WORK=/tmp/qr68-target

die() { echo "ERROR: $*" >&2; exit 2; }

"$REPO/tools/build_native.sh" "$WORK" || exit 2
TS="$Q9_TOOLSHED"

# Work on a copy of the image: ToolShed writes directly into the file, even while an emulator runs.
IMAGE_NAME=q9sys.qr68-test.hda
IMAGE="$Q9_FLUX/local_images/$IMAGE_NAME"

echo
echo "== prepare image =="
mkdir -p "$Q9_FLUX/local_images"
rm -f "$IMAGE"
cp -c "$Q9_TARGET_IMAGE" "$IMAGE" 2>/dev/null || cp "$Q9_TARGET_IMAGE" "$IMAGE" || die "copy image"
"$TS" copy -r "$WORK/q9_qr68" "$IMAGE,/CMDS/q9_qr68" || die "ToolShed copy (module)"
# ToolShed does not set the e attribute; without it the module does not start (error 214).
"$TS" attr -e -w -r -pe -pr "$IMAGE,/CMDS/q9_qr68" >/dev/null || die "ToolShed attr"
"$TS" copy -l -r "$SOURCE" "$IMAGE,/insn.a" || die "ToolShed copy (source)"

echo "== host run for comparison =="
"$REPO/build/qr68k" "$SOURCE" "$WORK/host.r" || die "host run"
echo "  $(wc -c < "$WORK/host.r" | tr -d ' ') bytes"

echo "== emulator =="
QR68_IMAGE="local_images/$IMAGE_NAME" ROMIMG="$Q9_ROM_IMAGE" \
	expect -f "$REPO/tests/run_68k.exp" > "$WORK/run.log" 2>&1 || {
		echo "FAILED -- last lines:"
		tail -25 "$WORK/run.log"
		exit 1
	}
grep -E "<<<" "$WORK/run.log" | sed 's/^/  /' || true

echo "== fetch the result and compare =="
rm -f "$WORK/target.r"
"$TS" copy "$IMAGE,/insn.r" "$WORK/target.r" || die "ToolShed copy back"
if cmp -s "$WORK/host.r" "$WORK/target.r"; then
	echo "  BYTE-IDENTICAL ($(wc -c < "$WORK/target.r" | tr -d ' ') bytes)"
	echo
	echo "qr68k runs on the 68030 and produces the same output as on the host."
	exit 0
fi
echo "  DIFFERENT (host $(wc -c < "$WORK/host.r" | tr -d ' '), target $(wc -c < "$WORK/target.r" | tr -d ' ') bytes)"
cmp -l "$WORK/host.r" "$WORK/target.r" | head -10 | sed 's/^/  /'
exit 1
