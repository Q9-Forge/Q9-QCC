#-------------------------------------------------------------------------------------------------
# File:        target_env.sh
#
# Description: Common environment of the target and reference tests (sourced by the test
#              scripts). Target tests run programs built with the own tool chain in the Q9-Flux
#              emulator on a system disk image; reference tests compare qr68k/ql68k
#              byte-for-byte with the native reference assembler/linker, run through Wine as a
#              black box. Nothing here is shipped with the repository: every external part is
#              configured through the variables below, either in the environment or in the
#              local file ${Q9_ENV_FILE:-$HOME/.config/q9/target_env.sh} (template:
#              tools/target_env.example.sh). A test whose parts are missing reports SKIP and
#              exits with 77.
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-30| 0.10| Initial version (replaces fixed paths in the target tests)               | cla
#---------+-----+--------------------------------------------------------------------------+------
#
# Variables
#   Q9_REF_SETUP        optional script sourced before the reference tools are used
#   Q9_REF_ROOT         root of the reference installation (Unix path: sources, DEFS, ports)
#   Q9_REF_DRIVE        Wine drive letter that maps Q9_REF_ROOT (for example M)
#   Q9_REF_BIN          Windows directory of the reference tools (default <drive>:\DOS\BIN)
#   Q9_REF_WINE         Wine binary
#   Q9_REF_WINEPREFIX   Wine prefix for the reference tools
#   Q9_REF_ARCH         command prefix for Wine (macOS on ARM: "arch -x86_64")
#   Q9_TOOLSHED         ToolShed "os9" tool (disk image access; default: os9 in PATH)
#   Q9_FLUX             Q9-Flux-68k directory (emulator build/macos/q9.exe)
#   Q9_TARGET_IMAGE     system disk image used as the base of target runs
#   Q9_ROM_IMAGE        ROM image for emulator runs that need one
#   Q9_TARGET_USER      login name on the target system
#   Q9_TARGET_PASSWORD  password of that login (local configuration only)

Q9_ENV_FILE="${Q9_ENV_FILE:-$HOME/.config/q9/target_env.sh}"
# shellcheck disable=SC1090
[ -f "$Q9_ENV_FILE" ] && . "$Q9_ENV_FILE"

: "${Q9_REF_DRIVE:=M}"
: "${Q9_REF_BIN:=${Q9_REF_DRIVE}:\\DOS\\BIN}"
: "${Q9_REF_ARCH:=}"
if [ -z "${Q9_TOOLSHED:-}" ] && command -v os9 >/dev/null 2>&1; then
	Q9_TOOLSHED="$(command -v os9)"
fi

#-------------------------------------------------------------------------------------------------
# Function:    q9_skip
# Description: Report that a test cannot run here and leave with exit code 77.
# Parameter:   text                                  reason
# Return:      does not return
#-------------------------------------------------------------------------------------------------
q9_skip() {
	echo "SKIP: $*"
	exit 77
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_need_ref
# Description: Make sure the reference tool chain is configured: run Q9_REF_SETUP, check the
#              root and Wine, export the Wine settings. Skips the test otherwise.
# Parameter:   none
# Return:      0
#-------------------------------------------------------------------------------------------------
q9_need_ref() {
	[ -n "${Q9_REF_ROOT:-}" ] && [ -d "$Q9_REF_ROOT" ] || q9_skip "reference tools not configured (Q9_REF_ROOT)"
	[ -n "${Q9_REF_WINE:-}" ] && [ -x "$Q9_REF_WINE" ] || q9_skip "Wine not configured (Q9_REF_WINE)"
	if [ -n "${Q9_REF_SETUP:-}" ]; then
		# shellcheck disable=SC1090
		. "$Q9_REF_SETUP" >/dev/null 2>&1 || q9_skip "Q9_REF_SETUP failed: $Q9_REF_SETUP"
	fi
	export WINEPREFIX="${Q9_REF_WINEPREFIX:-$HOME/.wine}" WINEDEBUG=-all
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_need_toolshed
# Description: Make sure the ToolShed os9 tool is available; skips the test otherwise.
# Parameter:   none
# Return:      0
#-------------------------------------------------------------------------------------------------
q9_need_toolshed() {
	[ -n "${Q9_TOOLSHED:-}" ] && [ -x "$Q9_TOOLSHED" ] || q9_skip "ToolShed os9 not found (Q9_TOOLSHED)"
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_need_target
# Description: Make sure emulator, system image and login are configured; skips otherwise.
# Parameter:   none
# Return:      0
#-------------------------------------------------------------------------------------------------
q9_need_target() {
	q9_need_toolshed
	[ -n "${Q9_FLUX:-}" ] && [ -x "$Q9_FLUX/build/macos/q9.exe" ] || q9_skip "emulator not found (Q9_FLUX)"
	[ -n "${Q9_TARGET_IMAGE:-}" ] && [ -f "$Q9_TARGET_IMAGE" ] || q9_skip "system image not found (Q9_TARGET_IMAGE)"
	[ -n "${Q9_TARGET_USER:-}" ] && [ -n "${Q9_TARGET_PASSWORD:-}" ] || q9_skip "target login not configured (Q9_TARGET_USER/Q9_TARGET_PASSWORD)"
	export Q9_FLUX Q9_TARGET_IMAGE Q9_TARGET_USER Q9_TARGET_PASSWORD
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_winpath
# Description: Convert a Unix path to the Wine path seen by the reference tools: below
#              Q9_REF_ROOT through the reference drive, everything else through Z:.
# Parameter:   path                                  Unix path
# Return:      prints the Windows path
#-------------------------------------------------------------------------------------------------
q9_winpath() {
	case "$1" in
	"$Q9_REF_ROOT"/*) printf '%s:%s' "$Q9_REF_DRIVE" "$(printf '%s' "${1#"$Q9_REF_ROOT"}" | sed 's#/#\\#g')";;
	*)                printf 'Z:%s' "$(printf '%s' "$1" | sed 's#/#\\#g')";;
	esac
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_ref_run
# Description: Run a reference tool (r68, l68, os9make, ...) in a directory through Wine.
#              Further variable assignments for cmd may come before the tool as NAME=value.
# Parameter:   dir                                   working directory (Unix path)
#              [NAME=value ...]                      cmd "set" commands before the call
#              tool                                  tool name without .exe
#              args                                  arguments (Windows syntax), one string
# Return:      exit code of Wine
#-------------------------------------------------------------------------------------------------
q9_ref_run() {
	local dir="$1" wd sets="" tool
	shift
	while [ $# -gt 0 ] && [[ "$1" == *=* ]] && [[ "$1" != -* ]]; do
		sets="$sets && set $1"
		shift
	done
	tool="$1"
	shift
	wd="$(q9_winpath "$dir")"
	# shellcheck disable=SC2086
	$Q9_REF_ARCH "$Q9_REF_WINE" cmd /c \
		"${wd%%:*}: && cd ${wd#*:} && set PATH=$Q9_REF_BIN;%PATH%$sets && $Q9_REF_BIN\\$tool.exe $*"
}

#-------------------------------------------------------------------------------------------------
# Function:    q9_rof_stamp
# Description: Print the six timestamp bytes of a ROF header as "a,b,c,d,e,f" (for -fdate=).
# Parameter:   file                                  ROF file
# Return:      prints the stamp
#-------------------------------------------------------------------------------------------------
q9_rof_stamp() {
	python3 -c 'import sys; d=open(sys.argv[1],"rb").read(); print(",".join(str(b) for b in d[12:18]))' "$1"
}
