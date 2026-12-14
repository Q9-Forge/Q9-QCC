#!/usr/bin/env bash
#--------------------------------------------------------------------------------------------------
# File:        install_arm64_image.sh
#
# Description: Install the C compiler into the /dd tree of a Q9 ARM64 image, so that qcc runs on
#              Q9 itself. Every tool is compiled on the host with qcc --target Q9-ARM64 (the same
#              sources as the host tools), then the headers, the ARM64 C library and the driver
#              configuration are copied:
#                /dd/CMDS      qcc qcpp qcir qirarm64 qoarm64 qrarm64 qlarm64 qmake
#                /dd/DEFS/Q9   Q9-DEFS/include
#                /dd/LIBS/Q9   q9_start.r qclib.l (Q9-QCLIB/arm64/build)
#                /dd/SYS       qcc.conf (target Q9-ARM64), qmake.conf (Q9-Make/toolchains)
#                /dd/SYS/MAN   EN/<tool>.1 and DE/<tool>.1 manpages for the 8 compiler tools
#                /dd/CMDS_QCC  output directory of qmake -P MQM (created empty)
#              The driver also starts del and makdir; they come with the system tools (Q9-Tools)
#              and are only checked here.
#              Usage: tools/install_arm64_image.sh [DD directory] [CPU]
#                     default DD:  $Q9SDK/DIST/ARM64/Pi400/DD
#                     default CPU: cortex-a72
#              The DD directory must not be in use by a running emulator.
#              Exit status: 0 installed, 1 a tool did not build, 2 setup error.
# Owner:       afoe / cla
# Version:     0.13
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-04| 0.10| Initial version                                                          | ada
# 26-12-04| 0.11| qmake (Q9-Make with the ARM64 platform adapter), qmake.conf, CMDS_QCC    | ada
# 26-12-05| 0.12| qcc.conf with datamodel=LP64 (the library is built in LP64)              | cla
# 26-12-14| 0.13| Install EN and DE manpages into /dd/SYS/MAN/EN and /dd/SYS/MAN/DE        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK="${Q9SDK:-$REPO/../Q9SDK}"
DD="${1:-$SDK/DIST/ARM64/Pi400/DD}"
CPU="${2:-cortex-a72}"
STACK="64K"                       # the parser and the backend recurse deeply
QCC="$REPO/Q9-QCC/build/qcc"
LIB="$REPO/Q9-QCLIB/arm64/build"
DEFS="$REPO/Q9-DEFS/include"
INCLUDE_ROF64="$REPO/Q9-BACKEND-ARM64/include"

# tool name (= module name) and source, relative to the repository
TOOLS=(
	"qcc        Q9-QCC/src/qcc_arm64.c"
	"qcpp       Q9-FRONTEND-C/q9-qcpp/src/qcpp.c"
	"qcir       Q9-FRONTEND-C/q9-qcir/data/qcc_p.c"
	"qirarm64   Q9-BACKEND-ARM64/q9-qirarm64/src/qcc_arm64_backend_c.cpp"
	"qoarm64    Q9-BACKEND-ARM64/q9-qoarm64/src/qoarm64.c"
	"qrarm64    Q9-BACKEND-ARM64/q9-qrarm64/src/qrarm64.c"
	"qlarm64    Q9-BACKEND-ARM64/q9-qlarm64/src/qlarm64.c"
	"qmake      Q9-Make/src/qmake_arm64.c"
)

# tool name and directory containing <tool>_EN.md and <tool>_DE.md, relative to the repository
MANPAGES=(
	"qcc        Q9-QCC"
	"qcpp       Q9-FRONTEND-C/q9-qcpp"
	"qcir       Q9-FRONTEND-C/q9-qcir"
	"qirarm64   Q9-BACKEND-ARM64/q9-qirarm64"
	"qoarm64    Q9-BACKEND-ARM64/q9-qoarm64"
	"qrarm64    Q9-BACKEND-ARM64/q9-qrarm64"
	"qlarm64    Q9-BACKEND-ARM64/q9-qlarm64"
	"qmake      Q9-Make"
)

#-------------------------------------------------------------------------------------------------
# Function:    die
# Description: Report a setup error and leave with exit code 2.
# Parameter:   text                                  message
# Return:      does not return
#-------------------------------------------------------------------------------------------------
die() {
	echo "install_arm64_image: $1" >&2
	exit 2
}

[ -x "$QCC" ] || die "missing $QCC (run make in Q9-QCC first)"
for f in "$LIB/qclib.l" "$LIB/q9_start.r"; do
	[ -f "$f" ] || die "missing $f (run make in Q9-QCLIB/arm64 first)"
done
[ -d "$DD" ] || die "DD directory not found: $DD"
if command -v pgrep >/dev/null 2>&1 && pgrep -f "q9-dhf,root=$(cd "$DD" && pwd)" >/dev/null 2>&1; then
	die "an emulator is running with $DD as its /dd; stop it first"
fi

mkdir -p "$DD/CMDS" "$DD/CMDS_QCC" "$DD/DEFS/Q9" "$DD/LIBS/Q9" "$DD/SYS" "$DD/SYS/MAN/EN" "$DD/SYS/MAN/DE" || die "cannot create directories in $DD"

failed=0
cd "$REPO/Q9-QCC" || die "cannot enter $REPO/Q9-QCC"
for entry in "${TOOLS[@]}"; do
	read -r name source <<< "$entry"
	printf '  %-10s ' "$name"
	if "$QCC" --target Q9-ARM64 -mcpu="$CPU" --stack "$STACK" -I"$INCLUDE_ROF64" \
		-o "$DD/CMDS/$name" "$REPO/$source" > /dev/null 2>&1; then
		chmod 755 "$DD/CMDS/$name"
		echo "ok ($(wc -c < "$DD/CMDS/$name" | tr -d ' ') bytes)"
	else
		echo "FAILED"
		failed=1
	fi
done

cp -R "$DEFS/." "$DD/DEFS/Q9/" || die "cannot copy the headers"
cp "$LIB/q9_start.r" "$LIB/qclib.l" "$DD/LIBS/Q9/" || die "cannot copy the C library"
cp "$REPO/Q9-Make/toolchains/qmake.conf" "$DD/SYS/qmake.conf" || die "cannot copy qmake.conf"
for entry in "${MANPAGES[@]}"; do
	read -r name dir <<< "$entry"
	cp "$REPO/$dir/${name}_EN.md" "$DD/SYS/MAN/EN/$name.1" || die "cannot copy ${name}_EN.md"
	cp "$REPO/$dir/${name}_DE.md" "$DD/SYS/MAN/DE/$name.1" || die "cannot copy ${name}_DE.md"
done
cat > "$DD/SYS/qcc.conf" <<EOF || die "cannot write qcc.conf"
[global]
target=Q9-ARM64

[target.Q9-ARM64]
cpu=$CPU
backend=qirarm64
optimizer=qoarm64
assembler=qrarm64
linker=qlarm64
startup=q9_start.r
libraries=qclib.l
datamodel=LP64
EOF

for t in del makdir; do
	[ -f "$DD/CMDS/$t" ] || echo "  note: $DD/CMDS/$t is missing; the driver needs it (Q9-Tools)"
done
if [ $failed -ne 0 ]; then
	echo "install_arm64_image: some tools did not build" >&2
	exit 1
fi
echo "installed into $DD"
exit 0
