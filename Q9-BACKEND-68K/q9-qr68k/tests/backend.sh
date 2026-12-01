#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        backend.sh
#
# Description: Reference test on real material: the assembly sources produced by the 68k
#              backend of QCC (complete modules) go through tests/difftest.sh. Sources of 4 MB
#              or more are left out to keep the run fast.
#              Usage: QCC_BUILD=<directory with *.s68> tests/backend.sh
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
[ -n "${QCC_BUILD:-}" ] && [ -d "$QCC_BUILD" ] || q9_skip "QCC_BUILD not set (directory with backend .s68 files)"

TMP="$(mktemp -d /tmp/qr68-backend.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

files=()
for f in "$QCC_BUILD"/os9_*.s68 "$QCC_BUILD"/qcc_fullprobe.s68; do
	[ -f "$f" ] || continue
	sz=$(wc -c < "$f")
	[ "$sz" -lt 4000000 ] || continue
	base="$(basename "$f" .s68)"
	cp "$f" "$TMP/$base.a"
	files+=("$TMP/$base.a")
done

[ ${#files[@]} -gt 0 ] || q9_skip "no .s68 files in $QCC_BUILD"

exec ./tests/difftest.sh "${files[@]}"
