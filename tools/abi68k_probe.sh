#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        abi68k_probe.sh
#
# Description: Compiles the probes in Q9-BACKEND-68K/q9-qir68k/tests/abi_probes with the 68k
#              reference compiler to assembler source (after the peephole phase), so that the
#              calling convention described in docs/ABI_68K.md can be checked again. The compiler
#              is started through tools/q9xcc (EXT_CC and the Wine settings come from the
#              environment or ~/.config/q9/env.sh). Nothing is linked or run; the generated
#              files go to an output directory outside the repository. Without a configured
#              compiler the script reports SKIP and exits with 77.
# Owner:       cla / afoe
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-06| 0.10| Initial version                                                          | ada
#---------+-----+--------------------------------------------------------------------------+------
#
# Usage:   tools/abi68k_probe.sh [output directory] [extra compiler options ...]
#          default output directory: ${TMPDIR:-/tmp}/abi68k_probe
#          example: tools/abi68k_probe.sh /tmp/abi -tp=68030   (CPU variant)
#                   tools/abi68k_probe.sh /tmp/abi0 -o=0       (no optimization: plain prologues)

here=$(cd "$(dirname "$0")" && pwd)
probes="$here/../Q9-BACKEND-68K/q9-qir68k/tests/abi_probes"
out=${1:-${TMPDIR:-/tmp}/abi68k_probe}
[ $# -gt 0 ] && shift

local_env=${Q9_LOCAL_ENV:-$HOME/.config/q9/env.sh}
# shellcheck disable=SC1090
[ -f "$local_env" ] && . "$local_env"
if [ -z "${EXT_CC:-}" ] || [ ! -f "$EXT_CC" ]; then
    echo "SKIP: reference compiler not configured (EXT_CC)"
    exit 77
fi

mkdir -p "$out" || exit 1
cp "$probes"/*.c "$out"/ || exit 1
cd "$out" || exit 1

status=0
for source in *.c; do
    # -e=ao: stop after the peephole phase (assembler source <name>.a); -r: no stack check code,
    # so that the prologues show only the convention. stdin from /dev/null: the program waits
    # for input otherwise when started through Wine.
    if "$here/q9xcc" -e=ao -r "$@" "$source" < /dev/null > "${source%.c}.log" 2>&1 && [ -f "${source%.c}.a" ]; then
        echo "ok    ${source%.c}.a"
    else
        echo "FAIL  $source (see $out/${source%.c}.log)"
        status=1
    fi
done
echo "output: $out"
exit $status
