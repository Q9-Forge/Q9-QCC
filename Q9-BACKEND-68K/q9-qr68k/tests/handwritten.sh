#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        handwritten.sh
#
# Description: Reference test on handwritten assembly: the kernel sources of Q9-OS use the full
#              language (movem register lists, bit instructions, ccr/sr, exg, movec) and go
#              through tests/insndiff.sh. Usage: Q9OS=<Q9-OS checkout> tests/handwritten.sh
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
[ -n "${Q9OS:-}" ] && [ -d "$Q9OS/src/kernel" ] || q9_skip "Q9OS not set (needs \$Q9OS/src/kernel)"

files=()
for f in "$Q9OS"/src/kernel/*.a; do
	[ -f "$f" ] || continue
	files+=("$f")
done

[ ${#files[@]} -gt 0 ] || q9_skip "no .a files in $Q9OS/src/kernel"

exec ./tests/insndiff.sh "${files[@]}"
