#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        copy_sdk.sh
#
# Description: Copy a host qcpp build into the macOS SDK command directory without overwriting an
#              existing one.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-10-02| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| Header layout as in all files                                            | cla
#---------+-----+--------------------------------------------------------------------------+------
set -eu

if [ "$#" -ne 1 ]; then
	echo "usage: $0 <built-command>" >&2
	exit 2
fi

sdk_root=${Q9SDK:-"$HOME/Q9SDK"}
destination="$sdk_root/DEVTOOLS/MACOS_ARM64/BIN/qcpp"

if [ -e "$destination" ]; then
	echo "qcpp: refusing to overwrite $destination" >&2
	exit 1
fi

mkdir -p "$sdk_root/DEVTOOLS/MACOS_ARM64/BIN"
cp "$1" "$destination"
echo "qcpp copied to $destination"
