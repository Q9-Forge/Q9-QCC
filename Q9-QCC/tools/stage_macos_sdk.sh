#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        stage_macos_sdk.sh
#
# Description: Install the driver's target headers, libraries and host profiles into $Q9SDK.
# Owner:       afoe / cla
# Version:     0.31
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-29| 0.10| Initial version: stage macOS SDK support files                             | afoe
# 26-10-03| 0.11| Stage host profiles for Linux and Windows as well                          | afoe
# 26-11-29| 0.30| Header layout as in all files, comments in English, directories of the   | cla
#         |     | external vendor toolchain removed                                        |
# 26-12-02| 0.31| Library path Q9-QCLIB/68k (moved from Q9-BACKEND-68K/q9-qclib)           | cla
#---------+-----+--------------------------------------------------------------------------+------
set -eu

repo=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
sdk=${Q9SDK:?set Q9SDK to the SDK root}
target="$sdk/Q9/68k"

mkdir -p "$sdk/macOS/ARM64/SYS" "$sdk/DEVTOOLS/MACOS_ARM64/BIN" \
	"$sdk/macOS/x86_64/SYS" "$sdk/DEVTOOLS/MACOS_X86_64/BIN" \
	"$sdk/Linux/SYS" "$sdk/DEVTOOLS/LINUX_X86_64/BIN" \
	"$sdk/Windows/SYS" "$sdk/DEVTOOLS/WINDOWS_X86_64/BIN" "$target/SYS" \
	"$target/DEFS/QCC" "$target/LIBS" "$target/CMDS" "$target/CMDS_QCC"

#--- host profiles -------------------------------------------------------------------------------
# qcc.conf and qmake.conf do not differ by host platform. They are staged
# once per host directory anyway, because that is where qcc's load_config()
# and qmake's host-profile search look: macOS/<arch>/SYS, Linux/SYS and
# Windows/SYS (only macOS has an architecture subdirectory).
for host_dir in macOS/ARM64 macOS/x86_64 Linux Windows; do
	cp "$repo/Q9-QCC/config/qcc-macos-sdk.conf" "$sdk/$host_dir/SYS/qcc.conf"
	cp "$repo/Q9-Make/toolchains/qmake.conf" "$sdk/$host_dir/SYS/qmake.conf"
done
cp "$repo/Q9-QCC/config/qcc-macos-sdk.conf" "$target/SYS/qcc.conf"

#--- target headers and libraries --------------------------------------------------------------
cp -R "$repo/Q9-DEFS/include/." "$target/DEFS/QCC/"
cp "$repo/Q9-DEFS/q9sys.d" "$target/DEFS/QCC/"
# q9-qclib builds per host configuration under build/<config>/. The 68k
# output is identical regardless of which host built it, so any one
# configuration's build directory is a valid source.
cp "$repo/Q9-QCLIB/68k/build/mac-clang/q9_start.r" \
	"$repo/Q9-QCLIB/68k/build/mac-clang/qclib.l" "$target/LIBS/"
echo "QCC SDK support files staged in $target"
